/*
 * hzsim: the HALTZ computer on the PC, for working without the boards.
 *
 *   hzsim [options] [program.hzp]
 *     -z N      window scale (1-6, default 3); the window can also be resized
 *     -m        no sound
 *     -H        headless: no window, no sound (for scripts and tests)
 *     -k TEXT   type TEXT on the keyboard ("\n" in TEXT is Enter, \033 is Esc, \016 the MENU
 *               key (Application), \017 the HALT key (Pause), \002 Ctrl+Alt+Esc (MENU),
 *               \003 Ctrl+Alt+Backspace (HALT), \034 \035 \036 \037 the arrows right, left, up,
 *               down), from 0.5 s
 *     -f N      quit after N frames (60 per second)
 *     -o FILE   save the screen as PNG when quitting
 *     -s FILE   keep the programs' save areas in FILE (SAVE_READ / SAVE_WRITE)
 *     -c N      CPU knob at start (0-255; 0-7 paused, 248-255 full speed, the default)
 *     -b N      bus knob at start (0-255; 240-255 FAST, the default; 120-239 SLOW; 0-119 VISIBLE)
 *     -a I[:R]  attract mode after I seconds without input, each demo for R seconds (default
 *               20); off without -a. \001 in -k TEXT waits a second (input in attract mode).
 *
 * It runs the CPU firmware's own VM task (vm_task.c), system calls (vm_sys.c), console
 * (con_term.c), keyboard decoding (io_keys.c) and drawing / sound calls (gpu_cmds.c,
 * io_cmds.c), the GPU firmware's picture state and renderer, and the I/O firmware's sound
 * sequencer and LED patterns. Only the links, the drivers and the hardware are replaced
 * (sim_gpu.c, sim_io.c, shim.c).
 *
 * PC keys: the keyboard is the Bluetooth keyboard (Ctrl+Option+Backspace halts, Ctrl+Option+
 * Esc or the Menu key goes back to the launcher, as on the boards). F12 (held) is the BOOT button, F11 saves a screenshot. HZI+ front panel: F5 / F6
 * turn the CPU knob down / up, F7 is the STEP button (S typed in the terminal too), F8 / F9
 * turn the bus knob down / up (sim_bus.c: frames then take their time on the wires). Mouse: drag with the left
 * button = the thumbstick (from the screen's centre), right button = the stick click, wheel =
 * the knob. Typed into the terminal (then Enter): the S3's USB console keys (h c n x d).
 *
 * With a program, it starts at once; without, the launcher (the firmware's launcher.c) lists
 * the built-in programs. hzsim is built as HZI+ (docs/hziplus-v1.md): no cartridge slot, and
 * programs keep their save areas in flash (here: memory, or the -s file).
 * Exit status (headless): 0 when the program ended, 4 when -f stopped it, 1 when the file
 * can't be loaded.
 */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define SDL_MAIN_HANDLED
#include <SDL.h>

#include "board_pins.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "gpu.h"
#include "gpu_render.h"
#include "gpu_state.h"
#include "haltz/cart.h"
#include "haltz/io_msgs.h"
#include "haltz/msgs.h"
#include "haltz/vm.h"
#include "io.h"
#include "io_keys.h"
#include "launcher.h"
#include "panel.h"
#include "plus_config.h"
#include "sim.h"
#include "status_line.h"
#include "vm_builtin.h"
#include "vm_pace.h"
#include "vm_task.h"

#define SCREEN_W    HALTZ_GPU_SCREEN_W
#define SCREEN_H    HALTZ_GPU_SCREEN_H
#define BAR_LINES   4  /* status lines under the screen (bar_draw) */
#define BAR_H       (BAR_LINES * 8)
#define KNOB_STEP   16 /* F5 / F6 */
#define FRAME_US    16667
#define AUDIO_RATE  48000
#define STICK_RANGE 80 /* screen pixels from the centre for a full stick */
#define KEY_START_FRAMES 30
#define KEY_FRAMES       3 /* -k: frames per press and per release */
#define MAX_PROGRAMS     LAUNCHER_MAX_PROGS

volatile bool sim_boot_pressed;

static launcher_prog_t s_progs[MAX_PROGRAMS];
static size_t s_nprogs;
static bool s_headless;

static const char *const k_help[] = {
    "F12 (hold)   BOOT button: halt",
    "mouse drag   thumbstick",
    "right click  stick button",
    "wheel        knob",
    "F11 shot   F5/F6 CPU speed   F7 STEP",
    "Monitor: C continue, N step, X exit",
};

static haltz_io_keys_t s_keys;
static bool s_caps;

static uint16_t s_fb[SCREEN_H * SCREEN_W];
static uint16_t s_bar_fb[BAR_H * SCREEN_W];
static gpu_state_t s_bar;

/* ---- the BOOT button --------------------------------------------------------------------- */

int gpio_get_level(gpio_num_t pin) {
    return pin == PIN_HALT_BUTTON && sim_boot_pressed ? 0 : 1;
}

/* ---- programs ---------------------------------------------------------------------------- */

static int load_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        fprintf(stderr, "hzsim: can't open %s: %s\n", path, strerror(errno));
        return -1;
    }
    /* The whole file: a program may carry attached data (DATA_READ) of any size. */
    size_t cap = 1 << 16, n = 0, got;
    uint8_t *buf = malloc(cap);
    while (buf != NULL && (got = fread(buf + n, 1, cap - n, f)) > 0) {
        n += got;
        if (n == cap) {
            cap *= 2;
            uint8_t *nb = realloc(buf, cap);
            if (nb == NULL) {
                free(buf);
            }
            buf = nb;
        }
    }
    fclose(f);
    if (buf == NULL) {
        fprintf(stderr, "hzsim: %s: out of memory\n", path);
        return -1;
    }
    haltz_cart_header_t h;
    haltz_err_t err = n < HALTZ_CART_HEADER_LEN
                          ? HALTZ_ERR_BAD_LEN
                          : haltz_cart_check(buf, buf + HALTZ_CART_HEADER_LEN,
                                             n - HALTZ_CART_HEADER_LEN, &h);
    if (err != HALTZ_OK) {
        fprintf(stderr, "hzsim: %s is not a program image (error %d)\n", path, (int)err);
        return -1;
    }
    static char title[HALTZ_CART_TITLE_LEN + 1];
    memcpy(title, h.title, sizeof title);
    s_progs[s_nprogs] = (launcher_prog_t){title, "(file)", buf, n};
    return (int)s_nprogs++;
}

/* ---- keyboard ---------------------------------------------------------------------------- */

static void key_event(const io_key_event_t *ev, void *ctx) {
    (void)ctx;
    if (ev->down && launcher_input()) {
        return; /* it ended attract mode */
    }
    if (launcher_menu_key(ev)) {
        return; /* MENU (the PC's Menu / Application key): back to the list */
    }
    if (vm_active()) {
        vm_key_event(ev); /* the program's keyboard, and the monitor's keys */
    } else {
        launcher_key(ev);
    }
}

/* A new keyboard state, as IO_KEYS would bring it: input state first, then the events. */
static void keys_set(const haltz_io_keys_t *next) {
    sim_io_set_keys(next);
    io_keys_diff(&s_keys, next, &s_caps, key_event, NULL);
    s_keys = *next;
}

/* The bus knob: a keyboard state reaches the I/O board over Bluetooth (no wire, no delay)
 * and the S3 after the I/O link (IO_KEYS). In order, each when it has arrived. */
#define KEY_QUEUE 64
static struct {
    haltz_io_keys_t k;
    uint32_t due;
} s_kq[KEY_QUEUE];
static unsigned s_kq_head, s_kq_tail;

static void keys_send(const haltz_io_keys_t *next) {
    if (sim_bus_rate().mode == HALTZ_LINK_FAST && s_kq_head == s_kq_tail) {
        keys_set(next);
        return;
    }
    if (s_kq_head - s_kq_tail >= KEY_QUEUE) {
        return; /* the wires are that far behind: drop it, like a full UART buffer */
    }
    uint8_t p[HALTZ_MSG_IO_KEYS_LEN];
    size_t n = 0;
    haltz_io_keys_pack(next, p, sizeof p, &n);
    uint32_t t = sim_bus_send(SIM_BUS_IO_S3, HALTZ_MSG_IO_KEYS, p, n, 0);
    s_kq[s_kq_head % KEY_QUEUE].k = *next;
    s_kq[s_kq_head % KEY_QUEUE].due = t;
    s_kq_head++;
}

static void keys_poll(void) {
    while (s_kq_tail != s_kq_head && (int32_t)(sim_ms() - s_kq[s_kq_tail % KEY_QUEUE].due) >= 0) {
        keys_set(&s_kq[s_kq_tail % KEY_QUEUE].k);
        s_kq_tail++;
    }
}

static void keys_from_sdl(void) {
    const Uint8 *ks = SDL_GetKeyboardState(NULL);
    haltz_io_keys_t next = {0};
    for (int sc = HALTZ_IO_USAGE_FIRST; sc <= HALTZ_IO_USAGE_LAST; sc++) {
        if (!ks[sc] || sc == SDL_SCANCODE_F11 || sc == SDL_SCANCODE_F12 ||
            (sc >= SDL_SCANCODE_F5 && sc <= SDL_SCANCODE_F9) ||
            sc == SDL_SCANCODE_CAPSLOCK) {
            continue;
        }
        if (next.count < HALTZ_IO_KEYS_MAX) {
            next.usages[next.count++] = (uint8_t)sc; /* SDL scancodes are HID usages */
        }
    }
    for (int b = 0; b < 8; b++) {
        if (ks[SDL_SCANCODE_LCTRL + b]) {
            next.modifiers |= (uint8_t)(1u << b);
        }
    }
    /* Caps Lock: the PC keeps the toggle (macOS reports the lock, not the key). */
    s_caps = (SDL_GetModState() & KMOD_CAPS) != 0;
    keys_send(&next);
}

/* -k: the key and Shift for a character (US layout). False if there's none. */
static bool usage_for(char c, uint8_t *usage, bool *shift) {
    static const char plain[] = "-=[]\\;'`,./";
    static const char shifted[] = "_+{}|:\"~<>?";
    static const uint8_t punct[] = {0x2D, 0x2E, 0x2F, 0x30, 0x31, 0x33,
                                    0x34, 0x35, 0x36, 0x37, 0x38};
    static const char digit_shift[] = ")!@#$%^&*(";
    *shift = false;
    if (c >= 'a' && c <= 'z') {
        *usage = (uint8_t)(HALTZ_KEY_A + (c - 'a'));
    } else if (c >= 'A' && c <= 'Z') {
        *usage = (uint8_t)(HALTZ_KEY_A + (c - 'A'));
        *shift = true;
    } else if (c >= '1' && c <= '9') {
        *usage = (uint8_t)(HALTZ_KEY_1 + (c - '1'));
    } else if (c == '0') {
        *usage = HALTZ_KEY_0;
    } else if (c == '\n') {
        *usage = HALTZ_KEY_ENTER;
    } else if (c == 27) {
        *usage = HALTZ_KEY_ESCAPE;
    } else if (c == '\b') {
        *usage = HALTZ_KEY_BACKSPACE;
    } else if (c == '\t') {
        *usage = HALTZ_KEY_TAB;
    } else if (c == ' ') {
        *usage = HALTZ_KEY_SPACE;
    } else if (c == 0x0E) {
        *usage = HALTZ_KEY_MENU; /* MENU (Application) */
    } else if (c == 0x0F) {
        *usage = HALTZ_KEY_PAUSE; /* HALT (Pause) */
    } else if (c >= 0x1C && c <= 0x1F) { /* \034 right, \035 left, \036 up, \037 down */
        static const uint8_t arrows[] = {HALTZ_KEY_RIGHT, HALTZ_KEY_LEFT, HALTZ_KEY_UP,
                                         HALTZ_KEY_DOWN};
        *usage = arrows[c - 0x1C];
    } else if (c != 0 && strchr(digit_shift, c) != NULL) {
        int d = (int)(strchr(digit_shift, c) - digit_shift);
        *usage = d == 0 ? HALTZ_KEY_0 : (uint8_t)(HALTZ_KEY_1 + d - 1);
        *shift = true;
    } else if (c != 0 && strchr(plain, c) != NULL) {
        *usage = punct[strchr(plain, c) - plain];
    } else if (c != 0 && strchr(shifted, c) != NULL) {
        *usage = punct[strchr(shifted, c) - shifted];
        *shift = true;
    } else {
        return false;
    }
    return true;
}

/* -k: one step per frame; a character is pressed for KEY_FRAMES, then released. */
static void typed_keys_tick(const char *text, unsigned frame) {
    static size_t pos;
    static unsigned next_frame = KEY_START_FRAMES;
    static bool down;
    if (text == NULL || frame < next_frame) {
        return;
    }
    if (down) {
        haltz_io_keys_t none = {0};
        keys_send(&none);
        down = false;
        next_frame = frame + KEY_FRAMES;
        return;
    }
    while (text[pos] != '\0') {
        if (text[pos] == 0x01) { /* wait a second */
            pos++;
            next_frame = frame + 60;
            return;
        }
        uint8_t usage, mods = 0;
        bool shift = false;
        if (text[pos] == 0x02 || text[pos] == 0x03) { /* Ctrl+Alt+Esc (MENU), +Backspace (HALT) */
            usage = text[pos++] == 0x02 ? HALTZ_KEY_ESCAPE : HALTZ_KEY_BACKSPACE;
            mods = HALTZ_IO_MOD_LCTRL | HALTZ_IO_MOD_LALT;
        } else if (!usage_for(text[pos++], &usage, &shift)) {
            continue;
        }
        haltz_io_keys_t k = {.modifiers = (uint8_t)(mods | (shift ? HALTZ_IO_MOD_LSHIFT : 0)),
                             .count = 1};
        k.usages[0] = usage;
        keys_send(&k);
        down = true;
        next_frame = frame + KEY_FRAMES;
        return;
    }
}

/* ---- the USB console: the terminal's stdin --------------------------------------------- */

static pthread_mutex_t s_stdin_lock = PTHREAD_MUTEX_INITIALIZER;
static char s_stdin_buf[64];
static size_t s_stdin_n;

static void *stdin_thread(void *arg) {
    (void)arg;
    int c;
    while ((c = getchar()) != EOF) {
        pthread_mutex_lock(&s_stdin_lock);
        if (s_stdin_n < sizeof s_stdin_buf) {
            s_stdin_buf[s_stdin_n++] = (char)c;
        }
        pthread_mutex_unlock(&s_stdin_lock);
    }
    return NULL;
}

static void stdin_poll(void) {
    char buf[sizeof s_stdin_buf];
    pthread_mutex_lock(&s_stdin_lock);
    size_t n = s_stdin_n;
    memcpy(buf, s_stdin_buf, n);
    s_stdin_n = 0;
    pthread_mutex_unlock(&s_stdin_lock);
    for (size_t i = 0; i < n; i++) {
        if (buf[i] == 'S') {
            sim_panel_step(); /* the STEP button */
        } else if (launcher_input()) {
            continue; /* it ended attract mode */
        } else if (vm_active()) {
            vm_console_key(buf[i]); /* h c n x d */
        } else {
            launcher_char(buf[i]);
        }
    }
}

/* ---- status line ------------------------------------------------------------------------- */

static uint8_t s_cpu_knob = 255;

static void bar_draw(int16_t sx, int16_t sy, uint8_t sbtn, uint8_t knob) {
    uint16_t hz[2];
    sim_io_voices(hz);
    char line[64], a[8], b[8];
    snprintf(a, sizeof a, hz[0] ? "%5u" : "    -", hz[0]);
    snprintf(b, sizeof b, hz[1] ? "%5u" : "    -", hz[1]);
    /* 38 columns: "   A  440 B    -  K128  X+1000 Y-1000*" (* = stick button) */
    snprintf(line, sizeof line, "   A%s B%s  K%3u  X%+5d Y%+5d%s", a, b, knob, sx, sy,
             sbtn ? "*" : "");
    /* Second line: the CPU and bus knobs. */
    char line2[64], rate[16];
    uint32_t ips = vm_pace_ips(s_cpu_knob);
    if (ips == 0) {
        snprintf(rate, sizeof rate, "paused");
    } else if (ips == VM_PACE_FULL) {
        snprintf(rate, sizeof rate, "full");
    } else {
        snprintf(rate, sizeof rate, "%u/s", (unsigned)ips);
    }
    haltz_bus_rate_t br = sim_bus_rate();
    char bus[16];
    if (br.mode == HALTZ_LINK_FAST) {
        snprintf(bus, sizeof bus, "fast");
    } else {
        snprintf(bus, sizeof bus, "%u%s", (unsigned)(br.uart_baud >= 1000 ? br.uart_baud / 1000
                                                                            : br.uart_baud),
                 br.uart_baud >= 1000 ? "k" : "b/s");
    }
    /* the wires' bits: GPU MOSI, S3->I/O, I/O->S3 (* = high, as the LEDs) */
    uint32_t t = sim_ms();
    char w[SIM_BUS_WIRES + 1];
    for (int i = 0; i < SIM_BUS_WIRES; i++) {
        w[i] = sim_bus_level(i, t) ? '*' : '.';
    }
    w[SIM_BUS_WIRES] = '\0';
    snprintf(line2, sizeof line2, "CPU %3u %-7s BUS %3u %-6s G%c O%c I%c", s_cpu_knob, rate,
             sim_bus_knob(), bus, w[0], w[1], w[2]);
    /* Third and fourth: the module LEDs (haltz/leds_plus.h). PC and opcode are numbers, bit 15
     * / 7 on the left; the GPU and I/O flags are in strip order, the first LED (QA) on the left. */
    uint16_t pc;
    uint8_t op, g[HALTZ_LEDS_GPU_CHIPS], io[HALTZ_LEDS_IO_CHIPS];
    sim_panel_leds(&pc, &op);
    sim_gpu_leds(g);
    sim_io_leds(io);
    char line3[64], line4[64];
    int n = snprintf(line3, sizeof line3, "PC  ");
    for (int i = 15; i >= 0; i--) {
        line3[n++] = (pc >> i) & 1u ? '*' : '.';
    }
    n += snprintf(line3 + n, sizeof line3 - (size_t)n, " OP ");
    for (int i = 7; i >= 0; i--) {
        line3[n++] = (op >> i) & 1u ? '*' : '.';
    }
    line3[n] = '\0';
    n = snprintf(line4, sizeof line4, "GPU ");
    for (int c = 0; c < HALTZ_LEDS_GPU_CHIPS; c++) {
        for (int i = 0; i < 8; i++) {
            line4[n++] = (g[c] >> i) & 1u ? '*' : '.';
        }
    }
    n += snprintf(line4 + n, sizeof line4 - (size_t)n, " IO ");
    for (int c = 0; c < HALTZ_LEDS_IO_CHIPS; c++) {
        for (int i = 0; i < 8; i++) {
            line4[n++] = (io[c] >> i) & 1u ? '*' : '.';
        }
    }
    line4[n] = '\0';
    const char *lines[BAR_LINES] = {line, line2, line3, line4};
    static const uint8_t colours[BAR_LINES] = {HALTZ_COLOR_LIGHT_GREY, HALTZ_COLOR_YELLOW,
                                               HALTZ_COLOR_ORANGE, HALTZ_COLOR_GREEN};
    for (int r = 0; r < BAR_LINES; r++) {
        for (int c = 0; c < HALTZ_GPU_TEXT_COLS; c++) {
            s_bar.text_ch[r][c] = c < (int)strlen(lines[r]) ? (uint8_t)lines[r][c] : ' ';
            s_bar.text_fg[r][c] = colours[r];
            s_bar.text_bg[r][c] = HALTZ_COLOR_BLACK;
        }
    }
    gpu_render_rect(&s_bar, 0, 0, SCREEN_W, BAR_H, false, s_bar_fb);
}

/* ---- PNG (stored deflate blocks, no zlib) ------------------------------------------------ */

static uint32_t crc32_update(uint32_t c, const uint8_t *p, size_t n) {
    static uint32_t table[256];
    if (table[1] == 0) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t v = i;
            for (int k = 0; k < 8; k++) {
                v = (v & 1) ? 0xEDB88320u ^ (v >> 1) : v >> 1;
            }
            table[i] = v;
        }
    }
    c = ~c;
    for (size_t i = 0; i < n; i++) {
        c = table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    }
    return ~c;
}

static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static void png_chunk(FILE *f, const char *type, const uint8_t *data, uint32_t len) {
    uint8_t b[8];
    put32(b, len);
    memcpy(b + 4, type, 4);
    fwrite(b, 1, 8, f);
    fwrite(data, 1, len, f);
    put32(b, crc32_update(crc32_update(0, (const uint8_t *)type, 4), data, len));
    fwrite(b, 1, 4, f);
}

/* The screen as it is on the panel (backlight not applied), 320 x 240 RGB. */
static bool png_write(const char *path, const uint16_t *fb) {
    enum { ROW = 1 + SCREEN_W * 3, RAW = ROW * SCREEN_H };
    static uint8_t raw[RAW], z[RAW + RAW / 65535 * 5 + 64];
    for (int y = 0; y < SCREEN_H; y++) {
        uint8_t *r = &raw[y * ROW];
        r[0] = 0; /* filter: none */
        for (int x = 0; x < SCREEN_W; x++) {
            uint16_t c = fb[y * SCREEN_W + x];
            r[1 + x * 3] = (uint8_t)(((c >> 11) & 31) * 255 / 31);
            r[2 + x * 3] = (uint8_t)(((c >> 5) & 63) * 255 / 63);
            r[3 + x * 3] = (uint8_t)((c & 31) * 255 / 31);
        }
    }
    size_t zn = 0;
    z[zn++] = 0x78;
    z[zn++] = 0x01;
    uint32_t s1 = 1, s2 = 0;
    for (size_t off = 0; off < RAW;) {
        size_t k = RAW - off < 65535 ? RAW - off : 65535;
        z[zn++] = off + k == RAW ? 1 : 0;
        z[zn++] = (uint8_t)k;
        z[zn++] = (uint8_t)(k >> 8);
        z[zn++] = (uint8_t)~k;
        z[zn++] = (uint8_t)(~k >> 8);
        memcpy(&z[zn], &raw[off], k);
        for (size_t i = 0; i < k; i++) {
            s1 = (s1 + raw[off + i]) % 65521;
            s2 = (s2 + s1) % 65521;
        }
        zn += k;
        off += k;
    }
    put32(&z[zn], (s2 << 16) | s1);
    zn += 4;
    FILE *f = fopen(path, "wb");
    if (f == NULL) {
        fprintf(stderr, "hzsim: can't write %s: %s\n", path, strerror(errno));
        return false;
    }
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    fwrite(sig, 1, 8, f);
    uint8_t ihdr[13];
    put32(ihdr, SCREEN_W);
    put32(ihdr + 4, SCREEN_H);
    ihdr[8] = 8;  /* bit depth */
    ihdr[9] = 2;  /* RGB */
    ihdr[10] = ihdr[11] = ihdr[12] = 0;
    png_chunk(f, "IHDR", ihdr, sizeof ihdr);
    png_chunk(f, "IDAT", z, (uint32_t)zn);
    png_chunk(f, "IEND", NULL, 0);
    fclose(f);
    return true;
}

/* ---- main -------------------------------------------------------------------------------- */

static void audio_cb(void *user, Uint8 *stream, int len) {
    (void)user;
    sim_io_audio((int16_t *)stream, len / 2, AUDIO_RATE);
}

static void usage(void) {
    fprintf(stderr,
            "usage: hzsim [-z scale] [-m] [-H] [-k text] [-f frames] [-o shot.png] [-s saves] [-c knob] "
            "[-b knob] [-a idle[:run]] [program.hzp]\n");
    exit(1);
}

int main(int argc, char **argv) {
    int scale = 3;
    bool mute = false;
    const char *keys = NULL, *shot = NULL, *file = NULL;
    long max_frames = 0;
    int attract_idle = 0, attract_run = 20;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-m") == 0) {
            mute = true;
        } else if (strcmp(a, "-H") == 0) {
            s_headless = true;
        } else if (strcmp(a, "-z") == 0 && i + 1 < argc) {
            scale = atoi(argv[++i]);
            if (scale < 1 || scale > 6) {
                usage();
            }
        } else if (strcmp(a, "-k") == 0 && i + 1 < argc) {
            keys = argv[++i];
        } else if (strcmp(a, "-f") == 0 && i + 1 < argc) {
            max_frames = atol(argv[++i]);
        } else if (strcmp(a, "-o") == 0 && i + 1 < argc) {
            shot = argv[++i];
        } else if (strcmp(a, "-c") == 0 && i + 1 < argc) {
            int k = atoi(argv[++i]);
            if (k < 0 || k > 255) {
                usage();
            }
            s_cpu_knob = (uint8_t)k;
            sim_panel_set_cpu_knob(s_cpu_knob);
        } else if (strcmp(a, "-b") == 0 && i + 1 < argc) {
            int k = atoi(argv[++i]);
            if (k < 0 || k > 255) {
                usage();
            }
            sim_bus_set_knob((uint8_t)k);
        } else if (strcmp(a, "-a") == 0 && i + 1 < argc) {
            if (sscanf(argv[++i], "%d:%d", &attract_idle, &attract_run) < 1 || attract_idle < 1 ||
                attract_run < 1) {
                usage();
            }
        } else if (strcmp(a, "-s") == 0 && i + 1 < argc) {
            sim_save_open(argv[++i]);
        } else if (a[0] == '-' || file != NULL) {
            usage();
        } else {
            file = a;
        }
    }
    setvbuf(stdout, NULL, _IOLBF, 0);

    sim_clock_init();
    sim_gpu_init();
    sim_io_init();
    gpu_state_init(&s_bar);
    if (vm_start() != ESP_OK) {
        fprintf(stderr, "hzsim: vm_start failed\n");
        return 1;
    }
    for (size_t i = 0; i < vm_builtin_count && s_nprogs < MAX_PROGRAMS - 1; i++) {
        s_progs[s_nprogs++] = (launcher_prog_t){vm_builtins[i].title, vm_builtins[i].desc,
                                                vm_builtins[i].image, vm_builtins[i].len};
    }
    int file_prog = -1;
    if (file != NULL && (file_prog = load_file(file)) < 0) {
        return 1;
    }

    SDL_Window *win = NULL;
    SDL_Renderer *ren = NULL;
    SDL_Texture *tex = NULL, *bar_tex = NULL;
    SDL_AudioDeviceID audio = 0;
    if (!s_headless) {
        if (SDL_Init(SDL_INIT_VIDEO | (mute ? 0 : SDL_INIT_AUDIO)) != 0) {
            fprintf(stderr, "hzsim: SDL_Init: %s\n", SDL_GetError());
            return 1;
        }
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
        win = SDL_CreateWindow("HALTZ sim", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                               SCREEN_W * scale, (SCREEN_H + BAR_H) * scale,
                               SDL_WINDOW_RESIZABLE);
        ren = win ? SDL_CreateRenderer(win, -1, 0) : NULL;
        if (ren == NULL) {
            fprintf(stderr, "hzsim: window: %s\n", SDL_GetError());
            return 1;
        }
        SDL_RenderSetLogicalSize(ren, SCREEN_W, SCREEN_H + BAR_H);
        SDL_RenderSetIntegerScale(ren, SDL_TRUE);
        tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING,
                                SCREEN_W, SCREEN_H);
        bar_tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING,
                                    SCREEN_W, BAR_H);
        if (!mute) {
            SDL_AudioSpec want = {.freq = AUDIO_RATE,
                                  .format = AUDIO_S16SYS,
                                  .channels = 1,
                                  .samples = 512,
                                  .callback = audio_cb};
            audio = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
            if (audio == 0) {
                fprintf(stderr, "hzsim: no sound: %s\n", SDL_GetError());
            } else {
                SDL_PauseAudioDevice(audio, 0);
            }
        }
    }
    pthread_t th;
    pthread_create(&th, NULL, stdin_thread, NULL);
    pthread_detach(th);

    launcher_init(HALTZ_PLUS ? "HZI+ SIMULATOR" : "HALTZ SIMULATOR", s_progs, s_nprogs, k_help,
                  sizeof k_help / sizeof k_help[0]);
    static const char *const attract[] = {"RACER",  "BLOCKS",   "BUNKER", "SNAKE",
                                          "VOXEL",  "MAZE3D",   "PLASMA", "SORT",
                                          "SHADOW", "METEOR",   "FIRE",   "STARS",
                                          "BRICKS", "PIANO",    "MAZEGEN", "MANDEL",
                                          "MATRIX", "LIFE",     "CAVE",   "BANNER",
                                          "FIREWORK", "CUBE3D", "BUSDEMO"};
    launcher_set_attract(attract, sizeof attract / sizeof attract[0],
                         (uint32_t)attract_idle * 1000u, (uint32_t)attract_run * 1000u);
    launcher_tick(sim_ms());
    launcher_show();
    if (file_prog >= 0) {
        launcher_start((size_t)file_prog);
    }

    int16_t stick_x = 0, stick_y = 0;
    uint8_t stick_btn = 0, knob = 128;
    bool dragging = false;
    int shots = 0, status = 0;
    char title[96] = "";
    int64_t next_us = 0;
    for (unsigned frame = 0;; frame++) {
        bool quit = false;
        if (!s_headless) {
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                switch (e.type) {
                case SDL_QUIT: quit = true; break;
                case SDL_KEYDOWN:
                case SDL_KEYUP:
                    if (e.key.keysym.scancode == SDL_SCANCODE_F12) {
                        sim_boot_pressed = e.type == SDL_KEYDOWN;
                    } else if ((e.key.keysym.scancode == SDL_SCANCODE_F5 ||
                                e.key.keysym.scancode == SDL_SCANCODE_F6) &&
                               e.type == SDL_KEYDOWN) {
                        int k = s_cpu_knob + (e.key.keysym.scancode == SDL_SCANCODE_F6 ? KNOB_STEP
                                                                                    : -KNOB_STEP);
                        s_cpu_knob = (uint8_t)(k < 0 ? 0 : (k > 255 ? 255 : k));
                        sim_panel_set_cpu_knob(s_cpu_knob);
                    } else if ((e.key.keysym.scancode == SDL_SCANCODE_F8 ||
                                e.key.keysym.scancode == SDL_SCANCODE_F9) &&
                               e.type == SDL_KEYDOWN) {
                        int k = sim_bus_knob() +
                                (e.key.keysym.scancode == SDL_SCANCODE_F9 ? 8 : -8);
                        sim_bus_set_knob((uint8_t)(k < 0 ? 0 : (k > 255 ? 255 : k)));
                    } else if (e.key.keysym.scancode == SDL_SCANCODE_F7 &&
                               e.type == SDL_KEYDOWN && !e.key.repeat) {
                        sim_panel_step();
                    } else if (e.key.keysym.scancode == SDL_SCANCODE_F11 &&
                               e.type == SDL_KEYDOWN && !e.key.repeat) {
                        char path[32];
                        snprintf(path, sizeof path, "hzsim-%03d.png", ++shots);
                        if (png_write(path, s_fb)) {
                            printf("hzsim: screenshot %s\n", path);
                        }
                    }
                    if (!e.key.repeat) {
                        keys_from_sdl();
                    }
                    break;
                case SDL_MOUSEBUTTONDOWN:
                case SDL_MOUSEBUTTONUP:
                    if (e.button.button == SDL_BUTTON_LEFT) {
                        dragging = e.type == SDL_MOUSEBUTTONDOWN;
                        SDL_CaptureMouse(dragging ? SDL_TRUE : SDL_FALSE);
                    } else if (e.button.button == SDL_BUTTON_RIGHT) {
                        stick_btn = e.type == SDL_MOUSEBUTTONDOWN ? HALTZ_IO_BTN_STICK : 0;
                    }
                    /* fall through: the position */
                case SDL_MOUSEMOTION: {
                    int mx = e.type == SDL_MOUSEMOTION ? e.motion.x : e.button.x;
                    int my = e.type == SDL_MOUSEMOTION ? e.motion.y : e.button.y;
                    if (dragging) {
                        long x = (long)(mx - SCREEN_W / 2) * HALTZ_IO_AXIS_MAX / STICK_RANGE;
                        long y = (long)(SCREEN_H / 2 - my) * HALTZ_IO_AXIS_MAX / STICK_RANGE;
                        stick_x = (int16_t)(x > 1000 ? 1000 : x < -1000 ? -1000 : x);
                        stick_y = (int16_t)(y > 1000 ? 1000 : y < -1000 ? -1000 : y);
                    } else {
                        stick_x = stick_y = 0;
                    }
                    break;
                }
                case SDL_MOUSEWHEEL: {
                    int k = knob + e.wheel.y * 8;
                    knob = (uint8_t)(k < 0 ? 0 : k > 255 ? 255 : k);
                    sim_io_set_knob(knob);
                    break;
                }
                case SDL_WINDOWEVENT:
                    if (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                        sim_boot_pressed = false;
                    }
                    break;
                default: break;
                }
            }
            sim_io_set_stick(stick_x, stick_y, stick_btn);
        }
        typed_keys_tick(keys, frame);
        keys_poll();
        stdin_poll();
        launcher_tick(sim_ms());

        if (launcher_poll()) { /* the program ended */
            if (s_headless) {
                uint8_t bl;
                sim_gpu_frame(s_fb, &bl); /* its last picture, for -o */
                break;
            }
            launcher_show_ended();
        }
        if (audio == 0) {
            sim_io_tick();
        }
        status_line_tick(sim_ms());

        uint8_t backlight;
        bool changed = sim_gpu_frame(s_fb, &backlight);
        if (!s_headless) {
            if (changed) {
                SDL_UpdateTexture(tex, NULL, s_fb, SCREEN_W * 2);
            }
            bar_draw(stick_x, stick_y, stick_btn, knob);
            SDL_UpdateTexture(bar_tex, NULL, s_bar_fb, SCREEN_W * 2);
            SDL_SetTextureColorMod(tex, backlight, backlight, backlight);
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
            SDL_RenderClear(ren);
            SDL_RenderCopy(ren, tex, NULL, &(SDL_Rect){0, 0, SCREEN_W, SCREEN_H});
            SDL_RenderCopy(ren, bar_tex, NULL, &(SDL_Rect){0, SCREEN_H, SCREEN_W, BAR_H});
            uint8_t rgb[3];
            sim_io_led(rgb);
            SDL_SetRenderDrawColor(ren, rgb[0], rgb[1], rgb[2], 255);
            SDL_RenderFillRect(ren, &(SDL_Rect){4, SCREEN_H + 1, 12, 6}); /* first line */
            /* the S3's RUN/HALT LED (panel_run_led), at the end of the PC line */
            static const uint8_t run_rgb[4][3] = {{0, 0, 120}, {0, 200, 0}, {220, 0, 0}, {0, 0, 0}};
            const uint8_t *rc = run_rgb[sim_panel_run() & 3];
            SDL_SetRenderDrawColor(ren, rc[0], rc[1], rc[2], 255);
            SDL_RenderFillRect(ren, &(SDL_Rect){SCREEN_W - 16, SCREEN_H + 17, 12, 6});
            /* left of it, the "waiting for the GPU" LED (GPIO7, amber): its glow is the share
             * of the time the VM waited for the GPU since the last window frame */
            unsigned glow = sim_panel_gpu_wait_glow();
            SDL_SetRenderDrawColor(ren, (uint8_t)(30 + glow * 225 / 255),
                                   (uint8_t)(10 + glow * 130 / 255), 0, 255);
            SDL_RenderFillRect(ren, &(SDL_Rect){SCREEN_W - 32, SCREEN_H + 17, 12, 6});
            SDL_RenderPresent(ren);

            char t[96];
            vm_state_t st = vm_get_state();
            snprintf(t, sizeof t, "HALTZ sim - %s", !vm_active() ? "launcher" : "");
            if (vm_active()) {
                snprintf(t, sizeof t, "HALTZ sim - %s %s", launcher_running_title(),
                         st == VM_STOPPED ? "(halted: C N X)" : "");
            }
            if (strcmp(t, title) != 0) {
                memcpy(title, t, sizeof title);
                SDL_SetWindowTitle(win, title);
            }
        }

        if (quit || (max_frames > 0 && (long)frame + 1 >= max_frames)) {
            if (s_headless && vm_active()) {
                status = 4;
            }
            break;
        }
        int64_t now = esp_timer_get_time();
        if (next_us == 0 || now - next_us > 100000) {
            next_us = now; /* first frame, or far behind (window dragged): start again */
        }
        next_us += FRAME_US;
        sim_sleep_us(next_us - esp_timer_get_time());
    }

    if (shot != NULL && png_write(shot, s_fb)) {
        printf("hzsim: screen saved to %s\n", shot);
    }
    if (!s_headless) {
        if (audio != 0) {
            SDL_CloseAudioDevice(audio);
        }
        SDL_Quit();
    }
    fflush(stdout);
    _exit(status); /* the VM task may still be running */
}
