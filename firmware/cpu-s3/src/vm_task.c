/*
 * HALTZ CPU: the VM task. See vm_task.h; design in docs/vm-v1.md sections 2 and 11.
 *
 * One task on core 1 owns the interpreter, its 64 KB of memory and the program's console.
 * Other tasks talk to it only through the command queue (and vm_key_event's key queue), so
 * nothing about the VM needs a lock. Loop while a program runs:
 *     commands -> BOOT button -> haltz_vm_run(1000) -> stop reasons -> console -> idle yield
 * While no program runs, or the monitor shows, the task sleeps on the command queue.
 */
#include "vm_task.h"

#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "board_pins.h"
#include "gpu.h"
#include "haltz/cart.h"
#include "io.h"
#include "panel.h"
#include "plus_config.h"
#include "vm_host.h"
#include "vm_pace.h"

#define VM_TASK_STACK   8192
#define VM_TASK_PRIO    2
#define VM_TASK_CORE    1
#define CON_PRESENT_MS  20  /* console output reaches the screen at least this often */
#define IDLE_YIELD_MS   100 /* busy this long: give core 1's idle task a tick (watchdog) */
#define BOOT_DEBOUNCE_MS 50
#define PACED_WAIT_MAX_MS 10 /* slowed by the CPU knob: look at commands this often */
#define PANEL_EVERY_US   20000 /* front panel update at full speed */
#define STATUS_PRESENT_US 1000000 /* status line: present it if the program hasn't for this long */

/* Monitor overlay: the bottom rows of the screen. */
#define MON_ROW  24
#define MON_ROWS (HALTZ_GPU_TEXT_ROWS - MON_ROW)
#define MON_BG   HALTZ_COLOR_DARK_BLUE

typedef enum { CMD_RUN, CMD_HALT, CMD_CONTINUE, CMD_STEP, CMD_END } cmd_type_t;

typedef struct {
    uint8_t type;
    const uint8_t *image; /* CMD_RUN */
    bool from_card;       /* CMD_RUN: the image came from this card (save area usable) */
    mifare_card_t card;
    size_t len;
} vm_cmd_t;

/* Why the monitor shows. */
typedef enum { WHY_HALT_REQ, WHY_BREAK, WHY_HALT_INSN, WHY_FAULT, WHY_STEP } why_t;

static QueueHandle_t s_cmds;
static haltz_vm_t s_vm;
static uint8_t *s_mem; /* 64 KB, internal RAM */
static vm_host_t s_host;
static volatile bool s_active;
static volatile vm_state_t s_state = VM_IDLE;
static why_t s_why;
static const char *s_halt_source = "request";
static char s_title[HALTZ_CART_TITLE_LEN + 1];
static vm_pace_t s_pace;         /* the CPU knob (HZI+): vm_pace.h */
static TickType_t s_idle_ticks;  /* slowed and nothing due: wait this long for commands */
static int64_t s_panel_us;       /* last front panel update */

/* Statistics of the current program. */
static int64_t s_run_us;         /* time spent RUNNING */
static int64_t s_resumed_us;     /* when RUNNING last began */
static int64_t s_last_present_us, s_busy_since_us;
static int s_boot_prev = 1;
static int64_t s_boot_edge_us;

/* What the monitor overlay covered. */
static uint8_t s_mon_ch[MON_ROWS * HALTZ_GPU_TEXT_COLS], s_mon_fg[sizeof s_mon_ch],
    s_mon_bg[sizeof s_mon_ch];
static uint8_t s_mon_layers;
static bool s_mon_shown;

/* HZI+ status line (vm_set_status_line): the text under s_status_lock, what it covered. */
#define STATUS_ROW (HALTZ_GPU_TEXT_ROWS - 1)
static SemaphoreHandle_t s_status_lock;
static char s_status_text[HALTZ_GPU_TEXT_COLS + 1];
static uint32_t s_status_seq, s_status_drawn;
static bool s_status_shown;
static uint8_t s_status_ch[HALTZ_GPU_TEXT_COLS], s_status_fg[HALTZ_GPU_TEXT_COLS],
    s_status_bg[HALTZ_GPU_TEXT_COLS];
static uint8_t s_status_layers;
static uint32_t s_status_frames;     /* s_host.frames when the line was last presented */
static int64_t s_status_present_us;

static int64_t now_us(void) {
    return esp_timer_get_time();
}

bool vm_host_interrupted(void) {
    /* A waiting command, or BOOT held down (the loop sees the press as a halt). */
    return uxQueueMessagesWaiting(s_cmds) > 0 || gpio_get_level(PIN_HALT_BUTTON) == 0;
}

/* ---- monitor ----------------------------------------------------------------------------- */

static void mon_row(int row, uint8_t fg, uint8_t bg, const char *fmt, ...)
    __attribute__((format(printf, 4, 5)));
static void mon_row(int row, uint8_t fg, uint8_t bg, const char *fmt, ...) {
    char buf[HALTZ_GPU_TEXT_COLS + 1];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    size_t n = strlen(buf);
    while (n < HALTZ_GPU_TEXT_COLS) {
        buf[n++] = ' ';
    }
    gpu_text_put(0, (uint8_t)row, fg, bg, (const uint8_t *)buf, HALTZ_GPU_TEXT_COLS);
}

static const char *why_text(void) {
    static char buf[32];
    switch (s_why) {
    case WHY_HALT_REQ: snprintf(buf, sizeof buf, "HALTED by %s", s_halt_source); return buf;
    case WHY_BREAK: return "BRK";
    case WHY_HALT_INSN: return "PROGRAM HALTED";
    case WHY_FAULT:
        snprintf(buf, sizeof buf, "FAULT %s", haltz_vm_fault_name(s_vm.fault));
        return buf;
    default: return "STEP";
    }
}

static void flags_text(char out[5]) {
    out[0] = (s_vm.flags & HALTZ_VM_FLAG_N) ? 'N' : '-';
    out[1] = (s_vm.flags & HALTZ_VM_FLAG_Z) ? 'Z' : '-';
    out[2] = (s_vm.flags & HALTZ_VM_FLAG_C) ? 'C' : '-';
    out[3] = (s_vm.flags & HALTZ_VM_FLAG_V) ? 'V' : '-';
    out[4] = '\0';
}

static uint32_t kips(void) {
    return s_run_us > 0 ? (uint32_t)((uint64_t)s_vm.steps * 1000u / (uint64_t)s_run_us) : 0;
}

/* Registers and the next instructions on the serial console (and, later, the log). */
static void mon_dump(void) {
    char f[5], line[48];
    flags_text(f);
    printf("vm: %s: %s\n", s_title, why_text());
    for (int i = 0; i < 8; i += 4) {
        printf(" r%d %04X r%d %04X r%d %04X r%d %04X\n", i, s_vm.r[i], i + 1, s_vm.r[i + 1],
               i + 2, s_vm.r[i + 2], i + 3, s_vm.r[i + 3]);
    }
    printf(" pc %04X sp %04X %s\n", s_vm.pc, s_vm.sp, f);
    uint16_t a = s_vm.pc;
    for (int i = 0; i < 4; i++) {
        unsigned n = haltz_vm_disasm(s_mem, a, line, sizeof line);
        printf(" %s%04X %s\n", i == 0 ? ">" : " ", a, line);
        a = (uint16_t)(a + n);
    }
    printf(" %" PRIu32 " instructions, %" PRIu32 " k/s\n", s_vm.steps, kips());
}

static void mon_draw(void) {
    char f[5], line[48];
    flags_text(f);
    haltz_vm_disasm(s_mem, s_vm.pc, line, sizeof line);
    uint8_t head_bg = s_why == WHY_STEP ? MON_BG : HALTZ_COLOR_RED;
    mon_row(MON_ROW, HALTZ_COLOR_WHITE, head_bg, " %-24s %s", why_text(), s_title);
    mon_row(MON_ROW + 1, HALTZ_COLOR_YELLOW, MON_BG, " %04X  %s", s_vm.pc, line);
    for (int i = 0; i < 8; i += 4) {
        mon_row(MON_ROW + 2 + i / 4, HALTZ_COLOR_WHITE, MON_BG,
                " r%d %04X  r%d %04X  r%d %04X  r%d %04X", i, s_vm.r[i], i + 1, s_vm.r[i + 1],
                i + 2, s_vm.r[i + 2], i + 3, s_vm.r[i + 3]);
    }
    mon_row(MON_ROW + 4, HALTZ_COLOR_WHITE, MON_BG, " sp %04X  %s  %" PRIu32 " steps", s_vm.sp, f,
            s_vm.steps);
    mon_row(MON_ROW + 5, HALTZ_COLOR_LIGHT_GREY, MON_BG, " C continue  N step  X exit");
}

static void mon_show(void) {
    con_term_flush(&s_host.con);
    if (!s_mon_shown) {
        gpu_read_text(MON_ROW, MON_ROWS, s_mon_ch, s_mon_fg, s_mon_bg);
        s_mon_layers = gpu_read_layers();
        gpu_layers(s_mon_layers | HALTZ_GPU_LAYER_TEXT); /* even if the program hid it */
        s_mon_shown = true;
    }
    mon_draw();
    gpu_present();
}

/* Put back the cells the overlay covered, in runs of one colour pair. */
static void mon_hide(void) {
    if (!s_mon_shown) {
        return;
    }
    for (int r = 0; r < MON_ROWS; r++) {
        const int base = r * HALTZ_GPU_TEXT_COLS;
        int start = 0;
        for (int c = 1; c <= HALTZ_GPU_TEXT_COLS; c++) {
            if (c == HALTZ_GPU_TEXT_COLS || s_mon_fg[base + c] != s_mon_fg[base + start] ||
                s_mon_bg[base + c] != s_mon_bg[base + start]) {
                gpu_text_put((uint8_t)start, (uint8_t)(MON_ROW + r), s_mon_fg[base + start],
                             s_mon_bg[base + start], &s_mon_ch[base + start],
                             (size_t)(c - start));
                start = c;
            }
        }
    }
    gpu_layers(s_mon_layers);
    s_mon_shown = false;
    gpu_present();
}

/* ---- HZI+ status line -------------------------------------------------------------------- */

/* Put back row cells in runs of one colour pair. */
static void put_back_row(uint8_t row, const uint8_t *ch, const uint8_t *fg, const uint8_t *bg) {
    int start = 0;
    for (int c = 1; c <= HALTZ_GPU_TEXT_COLS; c++) {
        if (c == HALTZ_GPU_TEXT_COLS || fg[c] != fg[start] || bg[c] != bg[start]) {
            gpu_text_put((uint8_t)start, row, fg[start], bg[start], &ch[start],
                         (size_t)(c - start));
            start = c;
        }
    }
}

/* Between slices while RUNNING: draw a new text, or give the row back. */
static void status_tick(void) {
    if (s_status_lock == NULL) {
        return;
    }
    char text[HALTZ_GPU_TEXT_COLS + 1];
    xSemaphoreTake(s_status_lock, portMAX_DELAY);
    uint32_t seq = s_status_seq;
    memcpy(text, s_status_text, sizeof text);
    xSemaphoreGive(s_status_lock);
    int64_t t = now_us();
    bool changed = seq != s_status_drawn;
    s_status_drawn = seq;
    if (changed) {
        if (text[0] != '\0') {
            if (!s_status_shown) {
                gpu_read_text(STATUS_ROW, 1, s_status_ch, s_status_fg, s_status_bg);
                s_status_layers = gpu_read_layers();
                gpu_layers(s_status_layers | HALTZ_GPU_LAYER_TEXT);
                s_status_shown = true;
            }
            mon_row(STATUS_ROW, HALTZ_COLOR_BLACK, HALTZ_COLOR_LIGHT_GREY, "%s", text);
        } else if (s_status_shown) {
            put_back_row(STATUS_ROW, s_status_ch, s_status_fg, s_status_bg);
            gpu_layers(s_status_layers);
            s_status_shown = false;
        } else {
            return;
        }
    }
    /* The program shows the row with its next frame; a slowed or paused one may not have one
     * for a long time. */
    if ((changed || s_status_shown) && s_host.frames == s_status_frames &&
        t - s_status_present_us >= STATUS_PRESENT_US) {
        con_term_flush(&s_host.con);
        gpu_present();
        s_status_present_us = t;
    }
    if (s_host.frames != s_status_frames) {
        s_status_frames = s_host.frames;
        s_status_present_us = t;
    }
}

void vm_set_status_line(const char *text) {
    if (s_status_lock == NULL) {
        return;
    }
    if (text == NULL) {
        text = "";
    }
    xSemaphoreTake(s_status_lock, portMAX_DELAY);
    if (strncmp(text, s_status_text, HALTZ_GPU_TEXT_COLS) != 0) {
        snprintf(s_status_text, sizeof s_status_text, "%s", text);
        s_status_seq++;
    }
    xSemaphoreGive(s_status_lock);
}

/* ---- program life ------------------------------------------------------------------------ */

static void enter_running(void) {
    panel_run_led(PANEL_RUN_RUNNING);
    vm_pace_reset(&s_pace);
    s_state = VM_RUNNING;
    s_resumed_us = s_busy_since_us = now_us();
}

static void leave_running(void) {
    if (s_state == VM_RUNNING) {
        s_run_us += now_us() - s_resumed_us;
    }
}

static void begin(const uint8_t *image, size_t len, const mifare_card_t *card) {
    haltz_cart_header_t h;
    if (haltz_cart_check(image, image + HALTZ_CART_HEADER_LEN, len - HALTZ_CART_HEADER_LEN,
                         &h) != HALTZ_OK) {
        s_active = false; /* vm_run_image checked it already; can't happen */
        return;
    }
    memcpy(s_title, h.title, sizeof s_title);
    haltz_vm_load(&s_vm, image + HALTZ_CART_HEADER_LEN, h.length);
    xQueueReset(s_host.keys);
    s_host.start_us = now_us();
    s_host.frames = 0;
    s_host.cart_type = h.type;
    s_host.save_size = 0; /* built-in program: no card */
    s_host.save_flash = false;
    memcpy(s_host.title, h.title, sizeof s_host.title);
    if (haltz_cart_attached(image, len, &h, &s_host.data, &s_host.data_len) != HALTZ_OK) {
        s_host.data = NULL; /* vm_run_image checked it already */
        s_host.data_len = 0;
    }
    memset(&s_host.card, 0, sizeof s_host.card);
    if (card != NULL) { /* from a card: its save area belongs to the program */
        s_host.save_size = HALTZ_CART_SAVE_LEN;
        s_host.card = *card;
    } else if (HALTZ_FLASH_SAVES) { /* HZI+: a save area in flash, found by the title */
        s_host.save_size = HALTZ_CART_SAVE_LEN;
        s_host.save_flash = true;
    }
    s_run_us = 0;
    s_mon_shown = false;
    s_status_shown = false;
    s_status_drawn = s_status_seq - 1; /* draw it again on the new picture */
    s_status_frames = 0;
    s_status_present_us = now_us();
    gpu_init_picture(); /* the program starts on a clean screen */
    vm_host_console_init(&s_host);
    gpu_present();
    s_last_present_us = now_us();
    printf("vm: %s started (%u bytes)\n", s_title, h.length);
    enter_running();
}

static void stop(why_t why) {
    leave_running();
    panel_run_led(PANEL_RUN_HALTED);
    s_state = VM_STOPPED;
    s_why = why;
    if (why != WHY_STEP) {
        io_stop(HALTZ_IO_VOICES_ALL);
        io_led(HALTZ_IO_LED_SOLID, 255, 0, 0, 0, 0); /* red: halted (architecture-v1) */
        io_sfx(HALTZ_IO_SFX_HALT, HALTZ_IO_VOICE_A);
        mon_dump();
    }
    mon_show();
}

static void finish(const char *how) {
    leave_running();
    con_term_flush(&s_host.con); /* the program's last output reaches the panel */
    gpu_present();
    printf("vm: %s ended (%s), %" PRIu32 " instructions in %" PRIu32 " ms, %" PRIu32 " k/s\n",
           s_title, how, s_vm.steps, (uint32_t)(s_run_us / 1000), kips());
    io_stop(HALTZ_IO_VOICES_ALL);
    io_volume(HALTZ_IO_VOICES_ALL, 255); /* the kernel's volumes back (vm-v1 section 6) */
    s_mon_shown = false;
    s_status_shown = false; /* the picture goes back to the launcher */
    panel_run_led(PANEL_RUN_IDLE);
    s_state = VM_IDLE;
    s_active = false; /* the caller takes the screen back now */
}

/* After an instruction stopped the run (or a single step). */
static void handle_stop(haltz_vm_stop_t st, bool stepping) {
    char how[24];
    switch (st) {
    case HALTZ_VM_BREAK: stop(WHY_BREAK); break;
    case HALTZ_VM_HALTED: stop(WHY_HALT_INSN); break;
    case HALTZ_VM_FAULT: stop(WHY_FAULT); break;
    case HALTZ_VM_EXITED:
        snprintf(how, sizeof how, "EXIT %u", s_vm.r[0]);
        finish(how);
        break;
    default: /* BUDGET, YIELD */
        if (stepping) {
            stop(WHY_STEP);
        }
        break;
    }
}

static void handle_cmd(const vm_cmd_t *c) {
    switch (c->type) {
    case CMD_RUN:
        if (s_state == VM_IDLE) {
            begin(c->image, c->len, c->from_card ? &c->card : NULL);
        }
        break;
    case CMD_HALT:
        if (s_state == VM_RUNNING) {
            stop(WHY_HALT_REQ);
        }
        break;
    case CMD_CONTINUE:
        if (s_state == VM_STOPPED) {
            mon_hide();
            io_led(HALTZ_IO_LED_SOLID, 0, 160, 0, 0, 0); /* green: running */
            enter_running();
        }
        break;
    case CMD_STEP:
        if (s_state == VM_STOPPED) {
            int64_t t0 = now_us();
            haltz_vm_stop_t st = haltz_vm_run(&s_vm, 1);
            s_run_us += now_us() - t0;
            handle_stop(st, true);
        }
        break;
    case CMD_END:
        if (s_state != VM_IDLE) {
            finish("ended by request");
        }
        break;
    default:
        break;
    }
}

/* ---- the loop ---------------------------------------------------------------------------- */

static void poll_boot_button(void) {
    int level = gpio_get_level(PIN_HALT_BUTTON);
    int64_t t = now_us();
    if (level != s_boot_prev && t - s_boot_edge_us > BOOT_DEBOUNCE_MS * 1000) {
        s_boot_prev = level;
        s_boot_edge_us = t;
        if (level == 0 && s_state == VM_RUNNING) {
            s_halt_source = "BOOT";
            stop(WHY_HALT_REQ);
        }
    }
}

static void console_tick(void) {
    int64_t t = now_us();
    if (s_host.con_dirty && t - s_last_present_us >= CON_PRESENT_MS * 1000) {
        con_term_flush(&s_host.con);
        s_host.con_dirty = false;
        gpu_present();
        s_last_present_us = t;
    }
}

static void vm_task(void *arg) {
    (void)arg;
    for (;;) {
        vm_cmd_t c;
        TickType_t wait = s_state == VM_RUNNING ? s_idle_ticks : portMAX_DELAY;
        s_idle_ticks = 0;
        while (xQueueReceive(s_cmds, &c, wait) == pdTRUE) {
            handle_cmd(&c);
            wait = 0;
        }
        if (s_state != VM_RUNNING) {
            continue;
        }
        poll_boot_button();
        if (s_state != VM_RUNNING) {
            continue;
        }
        /* The CPU knob: how many instructions now (all of a slice at full speed). Paused: the
         * STEP button runs one. */
        uint32_t ips = vm_pace_ips(panel_cpu_knob());
        uint32_t wait_us = 0;
        uint32_t n = vm_pace_take(&s_pace, ips, now_us(), HALTZ_VM_SLICE, &wait_us);
        bool step = panel_step_take(); /* presses while not paused are dropped */
        if (n == 0 && ips == 0 && step) {
            n = 1;
        }
        if (n == 0) {
            console_tick();
            status_tick();
            TickType_t t = pdMS_TO_TICKS(wait_us / 1000u);
            TickType_t most = pdMS_TO_TICKS(PACED_WAIT_MAX_MS);
            s_idle_ticks = t < 1 ? 1 : (t > most ? most : t);
            s_busy_since_us = now_us();
            continue;
        }
        haltz_vm_stop_t st = haltz_vm_run(&s_vm, n);
        int64_t t = now_us();
        if (ips != VM_PACE_FULL || t - s_panel_us >= PANEL_EVERY_US) {
            panel_show(s_vm.pc, s_mem[s_vm.pc]); /* the front panel: PC and the next opcode */
            s_panel_us = t;
        }
        handle_stop(st, false);
        if (s_state != VM_RUNNING) {
            continue;
        }
        console_tick();
        status_tick();
        if (st == HALTZ_VM_YIELD) {
            s_busy_since_us = now_us(); /* the system call waited: idle got its time */
        } else if (now_us() - s_busy_since_us > IDLE_YIELD_MS * 1000) {
            vTaskDelay(1);
            s_busy_since_us = now_us();
        }
    }
}

/* ---- API --------------------------------------------------------------------------------- */

static void send_cmd(uint8_t type) {
    if (s_cmds == NULL) {
        return;
    }
    vm_cmd_t c = {.type = type};
    xQueueSend(s_cmds, &c, pdMS_TO_TICKS(100));
}

esp_err_t vm_start(void) {
    if (s_cmds != NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    s_mem = heap_caps_malloc(HALTZ_VM_MEM_SIZE, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    s_cmds = xQueueCreate(8, sizeof(vm_cmd_t));
    s_host.keys = xQueueCreate(VM_KEY_QUEUE, sizeof(io_key_event_t));
    s_status_lock = xSemaphoreCreateMutex();
    if (s_mem == NULL || s_cmds == NULL || s_host.keys == NULL || s_status_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }
    haltz_vm_init(&s_vm, s_mem, vm_sys_call, &s_host);

    /* BOOT button: a strapping pin, read as a normal input after boot. The board has a
     * pull-up; the internal one is on too. */
    gpio_config_t io = {.pin_bit_mask = 1ull << PIN_HALT_BUTTON,
                        .mode = GPIO_MODE_INPUT,
                        .pull_up_en = GPIO_PULLUP_ENABLE};
    gpio_config(&io);

    if (xTaskCreatePinnedToCore(vm_task, "vm", VM_TASK_STACK, NULL, VM_TASK_PRIO, NULL,
                                VM_TASK_CORE) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    printf("vm: ready, 64 KB VM memory in internal RAM, task on core %d\n", VM_TASK_CORE);
    return ESP_OK;
}

static haltz_err_t run(const uint8_t *image, size_t len, const mifare_card_t *card) {
    if (s_cmds == NULL || image == NULL) {
        return HALTZ_ERR_ARG;
    }
    if (len < HALTZ_CART_HEADER_LEN) {
        return HALTZ_ERR_BAD_LEN;
    }
    haltz_cart_header_t h;
    haltz_err_t err =
        haltz_cart_check(image, image + HALTZ_CART_HEADER_LEN, len - HALTZ_CART_HEADER_LEN, &h);
    if (err != HALTZ_OK) {
        return err;
    }
    if (h.type != HALTZ_CART_CODE) {
        return HALTZ_ERR_BAD_VALUE; /* KEY programs need the flash store (not yet) */
    }
    const uint8_t *data;
    uint32_t data_len;
    err = haltz_cart_attached(image, len, &h, &data, &data_len);
    if (err != HALTZ_OK) {
        return err;
    }
    if (s_active) {
        return HALTZ_ERR_BUSY;
    }
    s_active = true;
    s_halt_source = "request";
    vm_cmd_t c = {.type = CMD_RUN, .image = image, .len = len, .from_card = card != NULL};
    if (card != NULL) {
        c.card = *card;
    }
    if (xQueueSend(s_cmds, &c, pdMS_TO_TICKS(100)) != pdTRUE) {
        s_active = false;
        return HALTZ_ERR_BUSY;
    }
    return HALTZ_OK;
}

haltz_err_t vm_run_image(const uint8_t *image, size_t len) {
    return run(image, len, NULL);
}

haltz_err_t vm_run_card(const uint8_t *image, size_t len, const mifare_card_t *card) {
    return card == NULL ? HALTZ_ERR_ARG : run(image, len, card);
}

bool vm_active(void) {
    return s_active;
}

vm_state_t vm_get_state(void) {
    return s_state;
}

void vm_halt(void) {
    send_cmd(CMD_HALT);
}

void vm_continue(void) {
    send_cmd(CMD_CONTINUE);
}

void vm_step(void) {
    send_cmd(CMD_STEP);
}

void vm_end(void) {
    send_cmd(CMD_END);
}

static bool monitor_key(char ch) {
    switch (ch) {
    case 'c':
    case 'C': vm_continue(); return true;
    case 'n':
    case 'N': vm_step(); return true;
    case 'x':
    case 'X': vm_end(); return true;
    default: return false;
    }
}

void vm_key_event(const io_key_event_t *key) {
    if (!key->down || !s_active) {
        return;
    }
    if (s_state == VM_RUNNING) {
        /* Ctrl+Alt+Backspace, or Pause (the HALT key of the optional HZI+ keyboard module) */
        if ((key->usage == HALTZ_KEY_BACKSPACE && (key->modifiers & HALTZ_IO_MOD_CTRL) &&
             (key->modifiers & HALTZ_IO_MOD_ALT)) ||
            key->usage == HALTZ_KEY_PAUSE) {
            s_halt_source = "keyboard";
            vm_halt();
            return;
        }
        xQueueSend(s_host.keys, key, 0); /* full: the press is dropped */
    } else if (s_state == VM_STOPPED) {
        monitor_key(key->ch);
    }
}

void vm_console_key(int c) {
    if (c == '\r' || c == '\n') {
        return;
    }
    if (c == 'h' && s_state == VM_RUNNING) {
        s_halt_source = "console";
        vm_halt();
    } else if (c == 'd') {
        if (s_state == VM_STOPPED) {
            mon_dump(); /* the VM task is waiting: its state is still */
        } else {
            printf("vm: d works while the program is stopped\n");
        }
    } else if (!monitor_key((char)c)) {
        printf("vm keys: h halt, c continue, n step,\n         x end, d dump\n");
    }
}
