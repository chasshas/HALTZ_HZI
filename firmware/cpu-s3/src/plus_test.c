/*
 * HALTZ CPU (ESP32-S3) - the HZI+ all-in-one wiring test (PlatformIO env "cpu_plustest",
 * -DHALTZ_PLUS_TEST). Not the real CPU firmware. Docs: docs/wiring-plus-test-ko.md.
 *
 * The S3 is the conductor. Flash the test agents on the other two boards first (Pico:
 * haltz_gpu_plustest.uf2, ESP32: env esp32dev_plustest), then this. One run checks, and one
 * report on this console lists, every part of HZI+ that has a wire:
 *
 *   1  CPU module  : STEP, power button, the two knobs (GPIO1, GPIO2), the 24-LED strip (three
 *                    595s on GPIO4-6), the "waiting for the GPU" LED (GPIO7), the RGB LED
 *   2  GPU link    : RESET, CS/FRAME, SCK/BUSY as plain pins, then SPI echo at 1, 4 and 10 MHz
 *                    (10 MHz with the LED bar fitted is wiring-plus-v1.md rule 5)
 *   3  I/O link    : EN, boot banner, framed echo
 *   4  GPU module  : knob, 16-LED strip, TFT colours and backlight, HDMI pictures
 *   5  I/O module  : stick, knobs, 16-LED strip, buzzers
 *   6  link bars   : every wire's LED blinks in turn
 *   7  live panel  : turn every knob end to end, press every button, push the stick
 *
 * What a program can read back is checked by itself (PASS / FAIL with the wire to look at).
 * What only eyes and ears can judge (LEDs, colours, sound) is shown and you answer:
 *   STEP button or key y = yes     BOOT button or key n = no     power button or key s = skip
 * No answer in 30 s counts as UNCHECKED. A part that is not fitted yet: skip it (or let it time
 * out); the rest still runs. A stage whose link is down is skipped by itself.
 * At the end BOOT (or key r) runs everything again.
 */
#ifdef HALTZ_PLUS_TEST

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/rmt_encoder.h"
#include "driver/rmt_tx.h"
#include "driver/spi_master.h"
#include "driver/uart.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "board_pins.h"
#include "con_keys.h"
#include "haltz/board_ids.h"
#include "haltz/leds_plus.h"
#include "haltz/plustest.h"

/* Same text firmware/io-esp32/main/haltz_plus_test.c sends at boot. */
#define IO_BANNER "HALTZ-IO-PLUSTEST"

#define GPU_SPI_HZ    1000000 /* commands run at 1 MHz; the echo test also runs 4 and 10 */
#define IO_UART_BAUD  115200
#define IO_UART_NUM   UART_NUM_1
#define PICO_READY_MS 3000 /* Pico boot + start of the mirror loop */
#define ESP_BOOT_MS   3000
#define ASK_TIMEOUT_MS 30000
#define LIVE_MS       90000 /* the live panel gives up after this */

/* Groups of the report. */
static const char *const G_CPU = "CPU module";
static const char *const G_GPU_LINK = "GPU link";
static const char *const G_IO_LINK = "I/O link";
static const char *const G_GPU = "GPU module";
static const char *const G_IO = "I/O module";
static const char *const G_BARS = "Link-bar LEDs";
static const char *const k_groups[] = {"CPU module", "GPU link", "I/O link",
                                       "GPU module", "I/O module", "Link-bar LEDs"};
#define N_GROUPS ((int)(sizeof(k_groups) / sizeof(k_groups[0])))

/* ======================================================================================== */
/* Helpers: time, pins, results                                                             */
/* ======================================================================================== */

typedef enum { R_PASS, R_FAIL, R_SKIP, R_UNCHECKED } res_t;

typedef struct {
    const char *group;
    res_t res;
    char name[72];
    char hint[256];
} item_t;

#define MAX_ITEMS 96
static item_t s_items[MAX_ITEMS];
static int s_nitems;

static int64_t now_ms(void) {
    return esp_timer_get_time() / 1000;
}

static void delay_ms(uint32_t ms) {
    vTaskDelay(pdMS_TO_TICKS(ms) > 0 ? pdMS_TO_TICKS(ms) : 1);
}

static void out_pin(gpio_num_t pin, int level, bool open_drain) {
    gpio_reset_pin(pin);
    gpio_set_level(pin, level);
    gpio_set_direction(pin, open_drain ? GPIO_MODE_INPUT_OUTPUT_OD : GPIO_MODE_INPUT_OUTPUT);
}

static void in_pin(gpio_num_t pin, gpio_pull_mode_t pull) {
    gpio_reset_pin(pin);
    gpio_set_direction(pin, GPIO_MODE_INPUT);
    gpio_set_pull_mode(pin, pull);
}

static bool contains(const uint8_t *buf, size_t len, const char *text) {
    size_t tl = strlen(text);
    for (size_t i = 0; i + tl <= len; i++) {
        if (memcmp(buf + i, text, tl) == 0) {
            return true;
        }
    }
    return false;
}

/* One line of the report, kept for the summary. hint may be NULL; name is printf-style. */
static void result(const char *group, res_t r, const char *hint, const char *fmt, ...) {
    char name[72];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(name, sizeof(name), fmt, ap);
    va_end(ap);
    const char *tag = r == R_PASS ? " OK " : (r == R_FAIL ? "FAIL" : (r == R_SKIP ? "SKIP" : " ?? "));
    printf("  [%s] %s\n", tag, name);
    if (r == R_FAIL && hint != NULL) {
        printf("         -> %s\n", hint);
    }
    if (s_nitems < MAX_ITEMS) {
        item_t *it = &s_items[s_nitems++];
        it->group = group;
        it->res = r;
        snprintf(it->name, sizeof(it->name), "%s", name);
        snprintf(it->hint, sizeof(it->hint), "%s", hint != NULL ? hint : "");
    }
}

static void check(const char *group, bool ok, const char *hint, const char *fmt, ...) {
    char name[72];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(name, sizeof(name), fmt, ap);
    va_end(ap);
    result(group, ok ? R_PASS : R_FAIL, hint, "%s", name);
}

static void skip_all(const char *group, const char *why, const char *what) {
    result(group, R_SKIP, NULL, "%s (%s)", what, why);
}

/* ======================================================================================== */
/* Buttons, keys and questions                                                              */
/* ======================================================================================== */

typedef enum { A_NONE, A_YES, A_NO, A_SKIP, A_REPEAT } ans_t;

static bool s_repeat_ok; /* a question whose action can be run again (the link bars) */

static bool pressed(gpio_num_t pin) {
    return gpio_get_level(pin) == 0;
}

static void drain_keys(void) {
    while (con_read_key() != EOF) {
    }
}

static void wait_released(void) {
    int64_t end = now_ms() + 2000;
    while ((pressed(PIN_PANEL_STEP) || pressed(PIN_HALT_BUTTON) || pressed(PIN_POWER_BUTTON)) &&
           now_ms() < end) {
        delay_ms(10);
    }
    delay_ms(30);
}

static ans_t poll_answer(void) {
    int c = con_read_key();
    if (c == 'y' || c == 'Y') {
        return A_YES;
    }
    if (c == 'n' || c == 'N') {
        return A_NO;
    }
    if (c == 's' || c == 'S') {
        return A_SKIP;
    }
    if (c == 'r' || c == 'R') {
        return A_REPEAT;
    }
    ans_t a = A_NONE;
    if (pressed(PIN_PANEL_STEP)) {
        a = A_YES;
    } else if (pressed(PIN_HALT_BUTTON)) {
        a = A_NO;
    } else if (pressed(PIN_POWER_BUTTON)) {
        a = A_SKIP;
    }
    if (a != A_NONE) { /* debounce: still pressed 20 ms later */
        delay_ms(20);
        bool still = (a == A_YES && pressed(PIN_PANEL_STEP)) ||
                     (a == A_NO && pressed(PIN_HALT_BUTTON)) ||
                     (a == A_SKIP && pressed(PIN_POWER_BUTTON));
        a = still ? a : A_NONE;
    }
    return a;
}

/* anim(t_ms, ctx) is called every 10 ms while waiting for the answer (t_ms < 0 once at the
 * start: reset). Answer r restarts it. */
typedef void (*anim_fn)(int64_t t_ms, void *ctx);

static ans_t ask(const char *question, anim_fn anim, void *ctx, uint32_t timeout_ms) {
    drain_keys();
    wait_released();
    printf("  ?  %s\n     [STEP or y = yes | BOOT or n = no | power or s = skip%s]\n", question,
           anim != NULL || s_repeat_ok ? " | r = again" : "");
    if (anim != NULL) {
        anim(-1, ctx);
    }
    int64_t t0 = now_ms();
    while (now_ms() - t0 < (int64_t)timeout_ms) {
        if (anim != NULL) {
            anim(now_ms() - t0, ctx);
        }
        ans_t a = poll_answer();
        if (a == A_REPEAT && anim != NULL) {
            anim(-1, ctx);
            t0 = now_ms();
            continue;
        }
        if (a == A_REPEAT && !s_repeat_ok) {
            continue; /* nothing to repeat here */
        }
        if (a != A_NONE) {
            wait_released();
            return a;
        }
        delay_ms(10);
    }
    return A_NONE;
}

/* Turns the answer into a report line. */
static void confirm(const char *group, ans_t a, const char *hint_no, const char *fmt, ...) {
    char name[72];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(name, sizeof(name), fmt, ap);
    va_end(ap);
    switch (a) {
    case A_YES: result(group, R_PASS, NULL, "%s (you confirmed)", name); break;
    case A_NO: result(group, R_FAIL, hint_no, "%s", name); break;
    case A_SKIP: result(group, R_SKIP, NULL, "%s (skipped)", name); break;
    default: result(group, R_UNCHECKED, NULL, "%s (no answer)", name); break;
    }
}

/* ======================================================================================== */
/* CPU module parts: 595 strip, GPU-wait LED, RGB LED, knobs                                */
/* ======================================================================================== */

static void strip_init(void) {
    gpio_config_t out = {.pin_bit_mask = (1ull << PIN_PANEL_SER) | (1ull << PIN_PANEL_SRCLK) |
                                         (1ull << PIN_PANEL_RCLK) | (1ull << PIN_PANEL_GPU_WAIT),
                         .mode = GPIO_MODE_OUTPUT};
    gpio_config(&out);
}

/* Same bit-banging as panel.c (no delays): what works here works in the firmware. */
static void strip_show(const uint8_t chips[HALTZ_LEDS_CPU_CHIPS]) {
    uint8_t order[HALTZ_LEDS_CPU_CHIPS];
    haltz_leds_shift_order(chips, HALTZ_LEDS_CPU_CHIPS, order);
    for (int b = 0; b < HALTZ_LEDS_CPU_CHIPS; b++) {
        for (int i = 7; i >= 0; i--) {
            gpio_set_level(PIN_PANEL_SER, (order[b] >> i) & 1u);
            gpio_set_level(PIN_PANEL_SRCLK, 1);
            gpio_set_level(PIN_PANEL_SRCLK, 0);
        }
    }
    gpio_set_level(PIN_PANEL_RCLK, 1);
    gpio_set_level(PIN_PANEL_RCLK, 0);
}

static void strip_off(void) {
    strip_show((const uint8_t[HALTZ_LEDS_CPU_CHIPS]){0});
}

/* RGB LED: the DevKit's WS2812 through RMT, as panel.c. */
#define RGB_RES_HZ 10000000
static rmt_channel_handle_t s_rgb_ch;
static rmt_encoder_handle_t s_rgb_enc;

static bool rgb_init(void) {
    if (s_rgb_ch != NULL) {
        return true;
    }
    rmt_tx_channel_config_t ch = {.gpio_num = PIN_RGB_LED,
                                  .clk_src = RMT_CLK_SRC_DEFAULT,
                                  .resolution_hz = RGB_RES_HZ,
                                  .mem_block_symbols = 48,
                                  .trans_queue_depth = 2};
    rmt_bytes_encoder_config_t enc = {
        .bit0 = {.level0 = 1, .duration0 = 3, .level1 = 0, .duration1 = 9},
        .bit1 = {.level0 = 1, .duration0 = 9, .level1 = 0, .duration1 = 3},
        .flags.msb_first = 1};
    if (rmt_new_tx_channel(&ch, &s_rgb_ch) != ESP_OK ||
        rmt_new_bytes_encoder(&enc, &s_rgb_enc) != ESP_OK || rmt_enable(s_rgb_ch) != ESP_OK) {
        s_rgb_ch = NULL;
        return false;
    }
    return true;
}

static void rgb_set(uint8_t r, uint8_t g, uint8_t b) {
    if (s_rgb_ch == NULL) {
        return;
    }
    const uint8_t grb[3] = {g, r, b};
    rmt_transmit_config_t tx = {.loop_count = 0};
    rmt_transmit(s_rgb_ch, s_rgb_enc, grb, 3, &tx);
}

/* The two knobs of the CPU module, ADC1. */
static adc_oneshot_unit_handle_t s_adc;
static adc_channel_t s_adc_ch[2];
static bool s_adc_ok;

static void local_adc_init(void) {
    adc_oneshot_unit_init_cfg_t ucfg = {.unit_id = ADC_UNIT_1};
    if (adc_oneshot_new_unit(&ucfg, &s_adc) != ESP_OK) {
        return;
    }
    const int pins[2] = {PIN_PANEL_CPU_KNOB, PIN_PANEL_BUS_KNOB};
    adc_oneshot_chan_cfg_t ccfg = {.atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12};
    for (int i = 0; i < 2; i++) {
        adc_unit_t unit;
        if (adc_oneshot_io_to_channel(pins[i], &unit, &s_adc_ch[i]) != ESP_OK ||
            adc_oneshot_config_channel(s_adc, s_adc_ch[i], &ccfg) != ESP_OK) {
            return;
        }
    }
    s_adc_ok = true;
}

static void local_analog(int i, uint16_t *raw, uint16_t *spread) {
    int sum = 0, lo = 4095, hi = 0;
    for (int n = 0; n < 16; n++) {
        int v = 0;
        adc_oneshot_read(s_adc, s_adc_ch[i], &v);
        sum += v;
        lo = v < lo ? v : lo;
        hi = v > hi ? v : hi;
    }
    *raw = (uint16_t)(sum / 16);
    *spread = (uint16_t)(hi - lo);
}

/* ======================================================================================== */
/* GPU link: plain pins, then SPI blocks                                                    */
/* ======================================================================================== */

static spi_device_handle_t s_gpu_dev;
static bool s_gpu_spi;
static bool s_gpu_up;       /* the Pico agent answered INFO */
static uint8_t s_gpu_flags; /* its HALTZ_PT_FLAG_* */

static void gpu_pins_as_gpio(void) {
    out_pin(PIN_GPU_SCK, 1, false); /* mode 3 idles high */
    out_pin(PIN_GPU_MOSI, 0, false);
    out_pin(PIN_GPU_CS, 1, false);
    in_pin(PIN_GPU_MISO, GPIO_PULLDOWN_ONLY);
    in_pin(PIN_GPU_BUSY, GPIO_PULLDOWN_ONLY);
    in_pin(PIN_GPU_FRAME, GPIO_PULLDOWN_ONLY);
    out_pin(PIN_GPU_PICO_RUN, 1, true); /* released */
}

static void gpu_spi_close(void) {
    if (s_gpu_spi) {
        spi_bus_remove_device(s_gpu_dev);
        spi_bus_free(SPI2_HOST);
        s_gpu_spi = false;
    }
}

static bool gpu_spi_open(int hz) {
    gpu_spi_close();
    spi_bus_config_t bus = {.mosi_io_num = PIN_GPU_MOSI,
                            .miso_io_num = PIN_GPU_MISO,
                            .sclk_io_num = PIN_GPU_SCK,
                            .quadwp_io_num = -1,
                            .quadhd_io_num = -1};
    spi_device_interface_config_t dev = {.clock_speed_hz = hz,
                                         .mode = 3,
                                         .spics_io_num = PIN_GPU_CS,
                                         .queue_size = 1};
    if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_DISABLED) != ESP_OK) {
        return false;
    }
    if (spi_bus_add_device(SPI2_HOST, &dev, &s_gpu_dev) != ESP_OK) {
        spi_bus_free(SPI2_HOST);
        return false;
    }
    gpio_pulldown_en(PIN_GPU_MISO); /* open MISO reads 0x00 */
    s_gpu_spi = true;
    return true;
}

static void gpu_xfer(const uint8_t tx[HALTZ_PT_BLOCK], uint8_t rx[HALTZ_PT_BLOCK]) {
    spi_transaction_t t = {.length = 64, .tx_buffer = tx, .rx_buffer = rx};
    spi_device_polling_transmit(s_gpu_dev, &t);
}

/* One request: send it, wait for the Pico to work, then a NOP block clocks the answer out. */
static bool gpu_cmd(uint8_t cmd, const uint8_t *args, size_t n, uint8_t rep[HALTZ_PT_BLOCK],
                    uint32_t wait_ms) {
    if (!s_gpu_spi) {
        return false;
    }
    uint8_t req[HALTZ_PT_BLOCK], nop[HALTZ_PT_BLOCK], junk[HALTZ_PT_BLOCK];
    haltz_pt_block_make(req, cmd, args, n);
    haltz_pt_block_make(nop, HALTZ_PT_NOP, NULL, 0);
    for (int attempt = 0; attempt < 3; attempt++) {
        gpu_xfer(req, junk);
        delay_ms(wait_ms);
        gpu_xfer(nop, rep);
        if (haltz_pt_block_is_reply(rep, cmd)) {
            return true;
        }
        /* A stale answer from before (or junk from wiggled pins): flush and try again. */
        for (int i = 0; i < 2; i++) {
            delay_ms(3);
            gpu_xfer(nop, junk);
        }
    }
    return false;
}

static bool gpu_leds(uint8_t c0, uint8_t c1) {
    uint8_t rep[HALTZ_PT_BLOCK];
    return gpu_cmd(HALTZ_PT_LEDS, (const uint8_t[]){c0, c1}, 2, rep, 3);
}

static bool gpu_screen(uint8_t which, uint8_t pic) {
    uint8_t rep[HALTZ_PT_BLOCK];
    /* the Pico draws on core 1 (a TFT frame takes ~30 ms): the answer is quick, the picture
     * follows */
    return gpu_cmd(HALTZ_PT_SCREEN, (const uint8_t[]){which, pic}, 2, rep, 3);
}

static bool gpu_analog(uint16_t *raw, uint16_t *spread) {
    uint8_t rep[HALTZ_PT_BLOCK];
    if (!gpu_cmd(HALTZ_PT_ANALOG, (const uint8_t[]){HALTZ_PT_GPU_AN_KNOB}, 1, rep, 3) ||
        rep[1] != HALTZ_PT_GPU_AN_KNOB) {
        return false;
    }
    *raw = (uint16_t)(rep[2] | (rep[3] << 8));
    *spread = (uint16_t)(rep[4] | (rep[5] << 8));
    return true;
}

/* With CS=1 and SCK=1 a running Pico drives FRAME=1 and BUSY=1. */
static bool pico_mirroring(uint32_t timeout_ms) {
    gpio_set_level(PIN_GPU_CS, 1);
    gpio_set_level(PIN_GPU_SCK, 1);
    int64_t end = now_ms() + timeout_ms;
    do {
        if (gpio_get_level(PIN_GPU_FRAME) && gpio_get_level(PIN_GPU_BUSY)) {
            return true;
        }
        delay_ms(2);
    } while (now_ms() < end);
    return false;
}

/* Pull RUN low for hold_ms (the RESET LED, circuit B, lights), check the Pico stops, release,
 * return the boot time in ms (or -1). */
static int pico_reset(bool *stopped, uint32_t hold_ms) {
    gpio_set_level(PIN_GPU_PICO_RUN, 0);
    delay_ms(20);
    *stopped = !gpio_get_level(PIN_GPU_FRAME) && !gpio_get_level(PIN_GPU_BUSY);
    if (hold_ms > 20) {
        delay_ms(hold_ms - 20);
    }
    gpio_set_level(PIN_GPU_PICO_RUN, 1);
    int64_t t0 = now_ms();
    if (!pico_mirroring(PICO_READY_MS)) {
        return -1;
    }
    return (int)(now_ms() - t0);
}

typedef struct {
    int good, bad;
    uint8_t all_or, all_and, diff_or;
    bool plain; /* got the bytes back NOT inverted: MOSI tied to MISO? */
} echo_stat_t;

#define ECHO_BLOCKS 20

/* ECHO blocks at hz: the Pico sends block k-1 inverted while it receives block k. Leaves the
 * SPI open at hz. False if the SPI cannot start. */
static bool gpu_echo_run(int hz, echo_stat_t *st) {
    static const uint8_t pat[8][7] = {
        {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF},
        {0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55}, {0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA},
        {0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40}, {0xFE, 0xFD, 0xFB, 0xF7, 0xEF, 0xDF, 0xBF},
        {0x48, 0x41, 0x4C, 0x54, 0x5A, 0x21, 0x0F}, {0x13, 0x37, 0xC0, 0xDE, 0x9A, 0x6B, 0x2E}};
    uint8_t blocks[ECHO_BLOCKS][HALTZ_PT_BLOCK];
    uint32_t rnd = 0x1234ABCDu;
    for (int k = 0; k < ECHO_BLOCKS; k++) {
        blocks[k][0] = HALTZ_PT_ECHO;
        for (int i = 0; i < 7; i++) {
            if (k < 8) {
                blocks[k][1 + i] = pat[k][i];
            } else {
                rnd ^= rnd << 13;
                rnd ^= rnd >> 17;
                rnd ^= rnd << 5;
                blocks[k][1 + i] = (uint8_t)rnd;
            }
        }
    }
    if (!gpu_spi_open(hz)) {
        return false;
    }
    memset(st, 0, sizeof(*st));
    st->all_and = 0xFF;
    st->plain = true;
    uint8_t nop[HALTZ_PT_BLOCK];
    haltz_pt_block_make(nop, HALTZ_PT_NOP, NULL, 0);
    for (int k = 0; k <= ECHO_BLOCKS; k++) {
        uint8_t rx[HALTZ_PT_BLOCK] = {0};
        gpu_xfer(k < ECHO_BLOCKS ? blocks[k] : nop, rx);
        if (k > 0) {
            bool ok = true;
            for (int i = 0; i < HALTZ_PT_BLOCK; i++) {
                uint8_t want = (uint8_t)~blocks[k - 1][i];
                st->all_or |= rx[i];
                st->all_and &= rx[i];
                st->diff_or |= (uint8_t)(rx[i] ^ want);
                ok &= (rx[i] == want);
                st->plain &= (rx[i] == blocks[k - 1][i]);
            }
            if (ok) {
                st->good++;
            } else {
                st->bad++;
                if (st->bad <= 2 && hz == GPU_SPI_HZ) {
                    printf("         block %d: want", k);
                    for (int i = 0; i < HALTZ_PT_BLOCK; i++) {
                        printf(" %02X", (uint8_t)~blocks[k - 1][i]);
                    }
                    printf(", got");
                    for (int i = 0; i < HALTZ_PT_BLOCK; i++) {
                        printf(" %02X", rx[i]);
                    }
                    printf("\n");
                }
            }
        }
        delay_ms(3); /* room for the Pico to queue its answer */
    }
    return true;
}

static const char *echo_hint(const echo_stat_t *st, int hz) {
    if (st->all_or == 0x00) {
        return "MISO always 0: MISO (Pico GP7 -> S3 GPIO13) open";
    }
    if (st->all_and == 0xFF) {
        return "MISO always 1: MISO shorted to 3V3, or the Pico got only 0x00 (MOSI open)";
    }
    if (st->plain) {
        return "the S3 reads its own data: MOSI and MISO are joined somewhere";
    }
    if (st->diff_or != 0xFF) {
        return hz > GPU_SPI_HZ ? "only some bits wrong at this speed: the LED bar (try 2.2 k "
                                 "resistors), long wires, no GND next to the signals"
                               : "only some bits wrong: noise. Shorter wires, GND beside them";
    }
    return "MOSI (S3 GPIO11 -> Pico GP4) or MISO (Pico GP7 -> S3 GPIO13) open or swapped";
}

static bool stage_gpu_link(void) {
    printf("\n--- GPU link to Pico #1 (needs haltz_gpu_plustest.uf2 on the Pico) ---\n");
    const char *g = G_GPU_LINK;
    gpu_spi_close();
    gpu_pins_as_gpio();
    s_gpu_up = false;

    if (!pico_mirroring(PICO_READY_MS)) {
        int frame = gpio_get_level(PIN_GPU_FRAME);
        int busy = gpio_get_level(PIN_GPU_BUSY);
        printf("  Pico not answering (FRAME=%d, BUSY=%d with CS=1, SCK=1).\n", frame, busy);
        if (frame || busy) {
            check(g, false,
                  frame ? "SCK (S3 GPIO12 -> Pico GP6) or BUSY (Pico GP20 -> S3 GPIO9) open"
                        : "CS (S3 GPIO10 -> Pico GP5) or FRAME (Pico GP21 -> S3 GPIO14) open",
                  "Pico answers on CS/SCK");
            return false;
        }
        printf("  Trying a reset in case the Pico is stuck...\n");
        bool stopped;
        if (pico_reset(&stopped, 20) < 0) {
            check(g, false,
                  "Is Pico #1 powered and running haltz_gpu_plustest.uf2? Is GND joined? If it "
                  "is: FRAME and BUSY are both open, or CS and SCK are",
                  "Pico answers on CS/SCK");
            return false;
        }
    }

    /* RESET line, held long enough to see its LED (circuit B: lit while the line is low) */
    printf("  RESET is held low for 1.5 s: its LED on the GPU bar should light now.\n");
    bool stopped = false;
    int boot_ms = pico_reset(&stopped, 1500);
    check(g, stopped, "Pico kept running: RESET (S3 GPIO21 -> Pico RUN, pin 30) is open",
          "RESET holds the Pico in reset (FRAME/BUSY go low)");
    check(g, boot_ms >= 0, "RUN shorted to GND?", "Pico runs again after RESET is released (%d ms)",
          boot_ms);
    if (boot_ms < 0) {
        return false;
    }

    /* CS -> FRAME and SCK -> BUSY as plain pins, every combination. */
    static const int combos[][2] = {{1, 1}, {0, 1}, {1, 0}, {0, 0}, {1, 1}, {0, 0}, {1, 1}};
    bool cs_ok = true, sck_ok = true, swapped = true;
    for (size_t i = 0; i < sizeof(combos) / sizeof(combos[0]); i++) {
        int cs = combos[i][0], sck = combos[i][1];
        gpio_set_level(PIN_GPU_CS, cs);
        gpio_set_level(PIN_GPU_SCK, sck);
        int64_t end = now_ms() + 50; /* the Pico copies in microseconds, but may pause a bit */
        int frame, busy;
        do {
            delay_ms(1);
            frame = gpio_get_level(PIN_GPU_FRAME);
            busy = gpio_get_level(PIN_GPU_BUSY);
        } while ((frame != cs || busy != sck) && now_ms() < end);
        cs_ok &= (frame == cs);
        sck_ok &= (busy == sck);
        swapped &= (frame == sck && busy == cs);
    }
    if (swapped && !(cs_ok && sck_ok)) {
        printf("         FRAME follows SCK and BUSY follows CS: two of these wires are swapped\n");
    }
    check(g, cs_ok, "one of the two is open or on the wrong pin",
          "CS (S3 GPIO10 -> Pico GP5) and FRAME (Pico GP21 -> S3 GPIO14)");
    check(g, sck_ok, "one of the two is open or on the wrong pin",
          "SCK (S3 GPIO12 -> Pico GP6) and BUSY (Pico GP20 -> S3 GPIO9)");
    gpio_set_level(PIN_GPU_CS, 1);
    gpio_set_level(PIN_GPU_SCK, 1);
    if (!(cs_ok && sck_ok)) {
        skip_all(g, "CS and SCK must work first", "SPI echo and agent commands");
        return false;
    }

    /* Clean SPI state on the Pico (the pin wiggling clocked junk into it), then wait out its
     * banner. */
    if (pico_reset(&stopped, 20) < 0) {
        check(g, false, NULL, "Pico back after the second reset");
        return false;
    }
    delay_ms(500);

    /* SPI echo, three speeds. 1 MHz decides if the agent can be talked to; 4 and 10 MHz show
     * how much margin the wires and the LED bar leave (the real firmware runs at 10 MHz). */
    static const int speeds[] = {1000000, 4000000, 10000000};
    bool base_ok = false;
    for (size_t s = 0; s < sizeof(speeds) / sizeof(speeds[0]); s++) {
        echo_stat_t st;
        if (!gpu_echo_run(speeds[s], &st)) {
            check(g, false, NULL, "cannot start SPI host A");
            return false;
        }
        bool ok = st.bad == 0 && st.good > 0;
        check(g, ok, ok ? NULL : echo_hint(&st, speeds[s]), "SPI echo at %d MHz: %d/%d blocks right",
              speeds[s] / 1000000, st.good, st.good + st.bad);
        if (s == 0) {
            base_ok = ok;
            if (!ok) {
                break; /* nothing faster can work */
            }
        }
    }
    if (!base_ok) {
        skip_all(g, "the 1 MHz echo failed", "agent commands");
        gpu_spi_close();
        gpu_pins_as_gpio();
        return false;
    }

    /* The agent itself. */
    if (!gpu_spi_open(GPU_SPI_HZ)) {
        check(g, false, NULL, "cannot start SPI host A");
        return false;
    }
    uint8_t rep[HALTZ_PT_BLOCK];
    bool info = gpu_cmd(HALTZ_PT_INFO, NULL, 0, rep, 3);
    bool right = info && rep[1] == HALTZ_BOARD_GPU && rep[2] == HALTZ_PT_VERSION;
    check(g, right,
          info ? "the Pico runs another firmware or another test version: flash "
                 "haltz_gpu_plustest.uf2 again"
               : "echo works but the agent does not answer INFO: is this haltz_gpu_plustest.uf2?",
          "Pico test agent answers (version %d)", info ? rep[2] : 0);
    if (right) {
        s_gpu_up = true;
        s_gpu_flags = rep[5];
        printf("         agent: %d LED chips, %d analog input, HDMI %s\n", rep[3], rep[4],
               (rep[5] & HALTZ_PT_FLAG_HDMI) ? "built in" : "not in this build");
    }
    return s_gpu_up;
}

/* ======================================================================================== */
/* I/O link: UART frames                                                                    */
/* ======================================================================================== */

static bool s_uart_ready;
static bool s_io_up;
static uint8_t s_io_flags;

static bool io_uart_start(void) {
    if (s_uart_ready) {
        return true;
    }
    uart_config_t cfg = {.baud_rate = IO_UART_BAUD,
                         .data_bits = UART_DATA_8_BITS,
                         .parity = UART_PARITY_DISABLE,
                         .stop_bits = UART_STOP_BITS_1,
                         .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
                         .source_clk = UART_SCLK_DEFAULT};
    if (uart_driver_install(IO_UART_NUM, 1024, 0, 0, NULL, 0) != ESP_OK ||
        uart_param_config(IO_UART_NUM, &cfg) != ESP_OK ||
        uart_set_pin(IO_UART_NUM, PIN_IO_UART_TX, PIN_IO_UART_RX, UART_PIN_NO_CHANGE,
                     UART_PIN_NO_CHANGE) != ESP_OK) {
        return false;
    }
    gpio_pullup_en(PIN_IO_UART_RX); /* open RX idles high instead of picking up noise */
    s_uart_ready = true;
    return true;
}

/* One request/answer. rep gets the answer's payload (HALTZ_PT_MAX_PAYLOAD bytes room). If
 * loopback is not NULL it says whether the request came straight back (TX joined to RX). */
static bool io_cmd(uint8_t cmd, const uint8_t *payload, size_t n, uint8_t *rep, size_t *rep_n,
                   uint32_t timeout_ms, bool *loopback) {
    uint8_t out[HALTZ_PT_MAX_PAYLOAD + 4];
    size_t len = haltz_pt_frame_encode(HALTZ_PT_SOF_REQ, cmd, payload, n, out);
    if (len == 0) {
        return false;
    }
    static haltz_pt_parser_t parser;
    static uint8_t raw[HALTZ_PT_MAX_PAYLOAD + 8];
    size_t got = 0;
    haltz_pt_parser_init(&parser, HALTZ_PT_SOF_REP);
    uart_flush_input(IO_UART_NUM);
    uart_write_bytes(IO_UART_NUM, out, len);
    int64_t end = now_ms() + timeout_ms;
    while (now_ms() < end) {
        uint8_t b[32];
        int r = uart_read_bytes(IO_UART_NUM, b, sizeof(b), pdMS_TO_TICKS(5));
        for (int i = 0; i < r; i++) {
            if (got < sizeof(raw)) {
                raw[got++] = b[i];
            }
            if (haltz_pt_parser_feed(&parser, b[i]) && parser.cmd == cmd) {
                if (rep != NULL) {
                    memcpy(rep, parser.payload, parser.len);
                }
                if (rep_n != NULL) {
                    *rep_n = parser.len;
                }
                return true;
            }
        }
    }
    if (loopback != NULL) {
        *loopback = got >= len && memcmp(raw, out, len) == 0;
    }
    return false;
}

static bool io_leds(uint8_t c0, uint8_t c1) {
    uint8_t rep[HALTZ_PT_MAX_PAYLOAD];
    return io_cmd(HALTZ_PT_LEDS, (const uint8_t[]){c0, c1}, 2, rep, NULL, 100, NULL);
}

static bool io_analog(int ch, uint16_t *raw, uint16_t *spread) {
    uint8_t rep[HALTZ_PT_MAX_PAYLOAD];
    size_t n = 0;
    if (!io_cmd(HALTZ_PT_ANALOG, (const uint8_t[]){(uint8_t)ch}, 1, rep, &n, 100, NULL) || n < 5 ||
        rep[0] != ch) {
        return false;
    }
    *raw = (uint16_t)(rep[1] | (rep[2] << 8));
    *spread = (uint16_t)(rep[3] | (rep[4] << 8));
    return true;
}

static bool io_inputs(uint8_t *bits) {
    uint8_t rep[HALTZ_PT_MAX_PAYLOAD];
    size_t n = 0;
    if (!io_cmd(HALTZ_PT_INPUTS, NULL, 0, rep, &n, 100, NULL) || n < 1) {
        return false;
    }
    *bits = rep[0];
    return true;
}

static bool io_beep(int voice, int hz) {
    uint8_t rep[HALTZ_PT_MAX_PAYLOAD];
    return io_cmd(HALTZ_PT_BEEP, (const uint8_t[]){(uint8_t)voice, (uint8_t)hz, (uint8_t)(hz >> 8)},
                  3, rep, NULL, 100, NULL);
}

static bool stage_io_link(void) {
    printf("\n--- I/O link to the ESP32 (needs the esp32dev_plustest build on it) ---\n");
    const char *g = G_IO_LINK;
    s_io_up = false;
    out_pin(PIN_IO_EN, 1, true); /* released */
    if (!io_uart_start()) {
        check(g, false, NULL, "cannot start UART1");
        return false;
    }

    /* 1. Hold the ESP32 in reset (1.5 s: the EN LED, circuit B, lights): nothing may answer. */
    printf("  EN is held low for 1.5 s: its LED on the I/O bar should light now.\n");
    gpio_set_level(PIN_IO_EN, 0);
    delay_ms(50);
    size_t n_held = 0;
    bool answered_in_reset = io_cmd(HALTZ_PT_INFO, NULL, 0, NULL, &n_held, 100, NULL);
    delay_ms(1350);

    /* 2. Release: the ESP32 boots and sends its banner. */
    uart_flush_input(IO_UART_NUM);
    gpio_set_level(PIN_IO_EN, 1);
    int64_t t0 = now_ms();
    static uint8_t buf[256];
    size_t got = 0;
    bool banner = false;
    while (!banner && now_ms() - t0 < ESP_BOOT_MS && got < sizeof(buf) - 1) {
        int n = uart_read_bytes(IO_UART_NUM, buf + got, sizeof(buf) - 1 - got, pdMS_TO_TICKS(50));
        if (n > 0) {
            got += (size_t)n;
            buf[got] = 0;
            banner = contains(buf, got, IO_BANNER);
        }
    }
    int boot_ms = (int)(now_ms() - t0);
    delay_ms(100); /* rest of the banner line */

    const char *hint;
    if (got == 0) {
        hint = "nothing arrived: ESP32 TX2 (GPIO17) -> S3 GPIO18 open, ESP32 not running the "
               "esp32dev_plustest build, or EN (S3 GPIO8 -> ESP32 EN) not releasing";
    } else {
        hint = "bytes arrived but no banner: wrong baud, or TX2/RX2 on the wrong ESP32 pins, or "
               "another firmware (the old esp32dev_wiring build says HALTZ-IO-WIRING)";
        printf("         received %u bytes, first:", (unsigned)got);
        for (size_t i = 0; i < got && i < 16; i++) {
            printf(" %02X", buf[i]);
        }
        printf("\n");
    }
    check(g, banner, hint, "ESP32 boot banner received (%d ms after EN released)", boot_ms);

    /* 3. Framed echo: patterns, every bit both ways. The ESP32 sends the data back inverted. */
    uint8_t tx[HALTZ_PT_MAX_PAYLOAD], rx[HALTZ_PT_MAX_PAYLOAD];
    int rounds = 0, right = 0, silent = 0;
    bool loop_seen = false, loop = false;
    uint32_t rnd = 0xC0FFEEu;
    for (int r = 0; r < 8; r++) {
        size_t len = r < 4 ? 16 : 64;
        for (size_t i = 0; i < len; i++) {
            static const uint8_t fixed[4] = {0x00, 0xFF, 0x55, 0xAA};
            if (r < 4) {
                tx[i] = fixed[r];
            } else {
                rnd ^= rnd << 13;
                rnd ^= rnd >> 17;
                rnd ^= rnd << 5;
                tx[i] = (uint8_t)rnd;
            }
        }
        size_t rn = 0;
        bool lb = false;
        rounds++;
        if (io_cmd(HALTZ_PT_ECHO, tx, len, rx, &rn, 300, &lb)) {
            bool ok = rn == len;
            for (size_t i = 0; ok && i < len; i++) {
                ok = rx[i] == (uint8_t)~tx[i];
            }
            right += ok;
        } else {
            silent++;
            loop_seen |= lb;
        }
    }
    loop = loop_seen;
    if (right == rounds) {
        hint = NULL;
    } else if (loop) {
        hint = "the S3 reads back its own bytes: S3 GPIO17 and GPIO18 are joined (TX not crossed "
               "to RX?)";
    } else if (silent == rounds) {
        hint = banner ? "no answer: S3 GPIO17 (TX) -> ESP32 RX2 (GPIO16) open"
                      : "no answer: the link does not work in either direction";
    } else {
        hint = "some answers wrong or missing: loose wire, noise, or a missing GND wire";
    }
    check(g, right == rounds, hint, "echo S3 -> ESP32 -> S3: %d/%d frames right", right, rounds);

    const char *en_hint = answered_in_reset
        ? "the ESP32 answered while EN was held low: EN (S3 GPIO8 -> ESP32 EN) open"
        : (right == rounds
               ? "no boot banner after EN went high although the link works: EN (S3 GPIO8 -> "
                 "ESP32 EN) does not restart the ESP32"
               : "can't tell while the link fails");
    check(g, !answered_in_reset && banner, en_hint, "EN holds the ESP32 in reset and restarts it");

    if (right != rounds) {
        skip_all(g, "the echo failed", "agent commands");
        return false;
    }
    uint8_t rep[HALTZ_PT_MAX_PAYLOAD];
    size_t rn = 0;
    bool info = io_cmd(HALTZ_PT_INFO, NULL, 0, rep, &rn, 200, NULL) && rn >= HALTZ_PT_INFO_LEN;
    bool ok = info && rep[0] == HALTZ_BOARD_IO && rep[1] == HALTZ_PT_VERSION;
    check(g, ok, "the ESP32 runs another firmware or another test version: flash "
                 "esp32dev_plustest again", "ESP32 test agent answers (version %d)", info ? rep[1] : 0);
    if (ok) {
        s_io_up = true;
        s_io_flags = rep[4];
        printf("         agent: %d LED chips, %d analog inputs\n", rep[2], rep[3]);
    }
    return s_io_up;
}

/* ======================================================================================== */
/* Readings at rest                                                                         */
/* ======================================================================================== */

static int s_stick_cx = 2048, s_stick_cy = 2048; /* the stick's resting position */

static void rest_report(const char *group, const char *name, uint16_t raw, uint16_t spread,
                        bool expect_middle, const char *wires) {
    haltz_pt_an_verdict_t v = haltz_pt_analog_verdict(raw, spread);
    const char *hint = NULL;
    switch (v) {
    case HALTZ_PT_AN_NOISY: hint = "readings jump about: the wiper wire is open (floating)"; break;
    case HALTZ_PT_AN_ZERO: hint = "stuck at 0: wiper shorted to GND, or the knob's 3V3 end missing"; break;
    case HALTZ_PT_AN_FULL: hint = "stuck at full scale: wiper shorted to 3V3, or the GND end missing"; break;
    default: break;
    }
    if (v == HALTZ_PT_AN_OK && expect_middle && (raw < 900 || raw > 3200)) {
        hint = "far from the middle at rest: is the stick released? (or its GND/3V3 missing)";
        v = HALTZ_PT_AN_NOISY;
    }
    if (v != HALTZ_PT_AN_OK && hint != NULL && !expect_middle) {
        /* a knob turned to an end stop reads like a short: tell */
        printf("         (a knob at its end stop reads like this too: turn it to the middle "
               "and run again)\n");
    }
    check(group, v == HALTZ_PT_AN_OK, hint, "%s %s: raw %d (noise %d)", name, wires, raw, spread);
}

static void stage_rest(void) {
    printf("\n--- Readings at rest (leave knobs and stick alone) ---\n");
    printf("  STEP (GPIO41) reads %s, power button (GPIO16) reads %s\n",
           pressed(PIN_PANEL_STEP) ? "PRESSED" : "released",
           pressed(PIN_POWER_BUTTON) ? "PRESSED" : "released");
    check(G_CPU, !pressed(PIN_PANEL_STEP),
          "STEP reads pressed at rest: its wire is shorted to GND, or the button is stuck",
          "STEP button idles high (GPIO41)");
    check(G_CPU, !pressed(PIN_POWER_BUTTON),
          "the power button reads pressed at rest: wire shorted to GND, or the button is stuck",
          "power button idles high (GPIO16)");
    if (s_adc_ok) {
        uint16_t raw, spread;
        local_analog(0, &raw, &spread);
        rest_report(G_CPU, "CPU knob", raw, spread, false, "(GPIO1)");
        local_analog(1, &raw, &spread);
        rest_report(G_CPU, "bus knob", raw, spread, false, "(GPIO2)");
    } else {
        check(G_CPU, false, "ADC1 did not start", "CPU and bus knob inputs");
    }
    if (s_gpu_up) {
        uint16_t raw, spread;
        if (gpu_analog(&raw, &spread)) {
            rest_report(G_GPU, "GPU knob", raw, spread, false, "(GP28)");
        } else {
            check(G_GPU, false, "the agent did not answer ANALOG", "GPU knob reading");
        }
    }
    if (s_io_up) {
        static const char *const names[HALTZ_PT_IO_AN_COUNT] = {"stick X", "stick Y", "I/O knob",
                                                                 "I/O speed knob"};
        static const char *const wires[HALTZ_PT_IO_AN_COUNT] = {"(GPIO34)", "(GPIO35)", "(GPIO36)",
                                                                "(GPIO39)"};
        uint16_t raws[HALTZ_PT_IO_AN_COUNT];
        for (int ch = 0; ch < HALTZ_PT_IO_AN_COUNT; ch++) {
            uint16_t raw, spread;
            if (io_analog(ch, &raw, &spread)) {
                raws[ch] = raw;
                rest_report(G_IO, names[ch], raw, spread, ch < 2, wires[ch]);
            } else {
                raws[ch] = 2048;
                check(G_IO, false, "the agent did not answer ANALOG", "%s reading", names[ch]);
            }
        }
        s_stick_cx = raws[0];
        s_stick_cy = raws[1];
        uint8_t bits = 0;
        if (io_inputs(&bits)) {
            check(G_IO, !(bits & HALTZ_PT_IN_STICK_BTN),
                  "reads pressed at rest: GPIO32 shorted to GND, or the stick's button is stuck",
                  "stick button idles high (GPIO32)");
        }
    }
}

/* ======================================================================================== */
/* Things to look at: the animations and the questions                                      */
/* ======================================================================================== */

/* ---- CPU: 24-LED strip ---- */
static void anim_cpu_strip(int64_t t, void *ctx) {
    (void)ctx;
    static int last = -1;
    if (t < 0) {
        last = -1;
        return;
    }
    int step = (int)((t / 120) % 32); /* 0-23 walk, 24-27 all on, 28-31 off */
    if (step == last) {
        return;
    }
    last = step;
    uint8_t chips[HALTZ_LEDS_CPU_CHIPS];
    if (step < 24) {
        haltz_pt_walk(chips, HALTZ_LEDS_CPU_CHIPS, (unsigned)step);
    } else {
        memset(chips, step < 28 ? 0xFF : 0x00, sizeof(chips));
    }
    strip_show(chips);
}

static void anim_gpu_wait_led(int64_t t, void *ctx) {
    (void)ctx;
    if (t >= 0) {
        gpio_set_level(PIN_PANEL_GPU_WAIT, (t / 250) & 1);
    }
}

static void anim_rgb(int64_t t, void *ctx) {
    (void)ctx;
    static int last = -1;
    if (t < 0) {
        last = -1;
        return;
    }
    int step = (int)((t / 700) % 5);
    if (step == last) {
        return;
    }
    last = step;
    static const uint8_t col[5][3] = {{40, 0, 0}, {0, 40, 0}, {0, 0, 40}, {30, 30, 30}, {0, 0, 0}};
    static const char *const nm[5] = {"red", "green", "blue", "white", "off"};
    if (t < 5 * 700) {
        printf("     RGB LED: %s\n", nm[step]);
    }
    rgb_set(col[step][0], col[step][1], col[step][2]);
}

static void stage_cpu_visual(void) {
    printf("\n--- CPU module: what you can see ---\n");
    printf("  595 strip: one LED walks (bit 0 first, chip by chip), then all light, then none.\n");
    ans_t a = ask("CPU strip: 24 LEDs, one at a time from the first to the last, then all, then "
                  "none?",
                  anim_cpu_strip, NULL, ASK_TIMEOUT_MS);
    strip_off();
    confirm(G_CPU, a,
            "none: 595 power (3V3, GND), OE to GND, MR to 3V3. All flicker: SRCLK (GPIO5) or RCLK "
            "(GPIO6) open. Wrong order: SER (GPIO4) chain, QH' of one chip to SER of the next. "
            "Only 8 or 16 light: the next chip's SER/clock",
            "CPU strip walks through all 24 LEDs");

    printf("  GPIO7 LED blinks twice a second.\n");
    a = ask("The \"waiting for the GPU\" LED (GPIO7) blinks?", anim_gpu_wait_led, NULL,
            ASK_TIMEOUT_MS);
    gpio_set_level(PIN_PANEL_GPU_WAIT, 0);
    confirm(G_CPU, a, "GPIO7 -> 1 k -> LED -> GND: LED turned round, or the resistor missing",
            "\"waiting for the GPU\" LED (GPIO7)");

    if (rgb_init()) {
        a = ask("The on-board RGB LED shows red, green, blue, white, then dark?", anim_rgb, NULL,
                ASK_TIMEOUT_MS);
        rgb_set(0, 0, 0);
        confirm(G_CPU, a,
                "nothing: this DevKitC-1 is revision 1.1 (RGB LED on GPIO38): build with "
                "-DPIN_RGB_LED=38. Wrong colours: nothing to fix, the LED is on the board",
                "S3 RGB LED (GPIO%d)", PIN_RGB_LED);
    } else {
        check(G_CPU, false, "the RMT channel did not start", "S3 RGB LED (GPIO%d)", PIN_RGB_LED);
    }

    a = ask("Are the three 3V3 power LEDs (one per module) lit?", NULL, NULL, ASK_TIMEOUT_MS);
    confirm(G_CPU, a, "3V3 -> 1 k -> LED -> GND on a module: LED turned round, or resistor missing",
            "3V3 power LEDs");
}

/* ---- GPU module ---- */
static void anim_gpu_strip(int64_t t, void *ctx) {
    (void)ctx;
    static int last = -1;
    if (t < 0) {
        last = -1;
        return;
    }
    int step = (int)((t / 120) % 24); /* 0-15 walk, 16-19 all on, 20-23 off */
    if (step == last) {
        return;
    }
    last = step;
    uint8_t chips[HALTZ_LEDS_GPU_CHIPS];
    if (step < 16) {
        haltz_pt_walk(chips, HALTZ_LEDS_GPU_CHIPS, (unsigned)step);
    } else {
        memset(chips, step < 20 ? 0xFF : 0x00, sizeof(chips));
    }
    gpu_leds(chips[0], chips[1]);
}

static void anim_tft(int64_t t, void *ctx) {
    (void)ctx;
    static int last = -1;
    if (t < 0) {
        last = -1;
        return;
    }
    int step = (int)((t / 1300) % 8);
    if (step == last) {
        return;
    }
    last = step;
    static const char *const nm[8] = {"red", "green", "blue", "white", "black",
                                      "colour bars",  "backlight dim", "backlight full"};
    static const uint8_t pic[8] = {HALTZ_PT_TFT_RED,   HALTZ_PT_TFT_GREEN, HALTZ_PT_TFT_BLUE,
                                   HALTZ_PT_TFT_WHITE, HALTZ_PT_TFT_BLACK, HALTZ_PT_TFT_BARS,
                                   HALTZ_PT_TFT_BL_DIM, HALTZ_PT_TFT_BL_FULL};
    if (t < 8 * 1300) {
        printf("     TFT: %s\n", nm[step]);
    }
    gpu_screen(HALTZ_PT_SCR_TFT, pic[step]);
}

static void anim_hdmi(int64_t t, void *ctx) {
    (void)ctx;
    static int last = -1;
    if (t < 0) {
        last = -1;
        return;
    }
    int step = (int)((t / 1500) % 6);
    if (step == last) {
        return;
    }
    last = step;
    static const char *const nm[6] = {"colour bars", "red", "green", "blue", "white",
                                      "fine checks"};
    if (t < 6 * 1500) {
        printf("     HDMI: %s\n", nm[step]);
    }
    gpu_screen(HALTZ_PT_SCR_HDMI, (uint8_t)step);
}

static void stage_gpu_visual(void) {
    printf("\n--- GPU module: what you can see ---\n");
    if (!s_gpu_up) {
        skip_all(G_GPU, "GPU link is down", "595 strip, TFT, HDMI");
        return;
    }
    if (!gpu_spi_open(GPU_SPI_HZ)) {
        check(G_GPU, false, NULL, "cannot start SPI host A");
        return;
    }
    ans_t a = ask("GPU strip: 16 LEDs, one at a time from the first to the last, then all, then "
                  "none?",
                  anim_gpu_strip, NULL, ASK_TIMEOUT_MS);
    gpu_leds(0, 0);
    confirm(G_GPU, a,
            "none: 595 power, OE/MR, or SER (GP2). All flicker: SRCLK (GP3) or RCLK (GP27) open. "
            "Only 8 light: the second chip's SER (QH' of the first) or its clocks",
            "GPU strip walks through all 16 LEDs");

    a = ask("TFT shows red, green, blue, white, black, colour bars (white frame, red square top "
            "left, green top right, blue bottom left), then the backlight dims and returns?",
            anim_tft, NULL, ASK_TIMEOUT_MS);
    gpu_screen(HALTZ_PT_SCR_TFT, HALTZ_PT_TFT_BL_FULL);
    confirm(G_GPU, a,
            "dark: backlight (BL, GP22) or 3V3. White: SCK/MOSI/CS (GP10, GP11, GP9). Wrong "
            "colours or turned: not wiring, TFT_INVERT / TFT_BGR / TFT_MADCTL in tft.h. Backlight "
            "does not dim: BL wire",
            "TFT colours, picture and backlight");

    if (s_gpu_flags & HALTZ_PT_FLAG_HDMI) {
        a = ask("The monitor on HDMI shows colour bars, red, green, blue, white, fine checks?",
                anim_hdmi, NULL, ASK_TIMEOUT_MS);
        gpu_screen(HALTZ_PT_SCR_HDMI, HALTZ_PT_HDMI_BARS);
        confirm(G_GPU, a,
                "black screen: +5 V on HDMI pin 18, the clock pair (GP14/15), grounds. Wrong "
                "colours: a data pair swapped (PIN_HDMI_* in board_pins.h). Sparkles: wire "
                "length, resistors",
                "HDMI pictures");
    } else {
        skip_all(G_GPU, "this agent build has no HDMI (wiring 1 or 150 MHz)", "HDMI pictures");
    }
    gpu_spi_close();
}

/* ---- I/O module ---- */
static void anim_io_strip(int64_t t, void *ctx) {
    (void)ctx;
    static int last = -1;
    if (t < 0) {
        last = -1;
        return;
    }
    int step = (int)((t / 120) % 24);
    if (step == last) {
        return;
    }
    last = step;
    uint8_t chips[HALTZ_LEDS_IO_CHIPS];
    if (step < 16) {
        haltz_pt_walk(chips, HALTZ_LEDS_IO_CHIPS, (unsigned)step);
    } else {
        memset(chips, step < 20 ? 0xFF : 0x00, sizeof(chips));
    }
    io_leds(chips[0], chips[1]);
}

static void anim_buzzers(int64_t t, void *ctx) {
    (void)ctx;
    static int last = -1;
    if (t < 0) {
        last = -1;
        return;
    }
    int ms = (int)(t % 4200);
    int seg = ms < 600 ? 0 : ms < 1000 ? 1 : ms < 1600 ? 2 : ms < 2000 ? 3 : ms < 2800 ? 4 : 5;
    if (seg == last) {
        return;
    }
    last = seg;
    static const char *const nm[6] = {"voice A (GPIO25)", "quiet", "voice B (GPIO26)", "quiet",
                                      "both voices", "quiet"};
    if (t < 4200) {
        printf("     buzzers: %s\n", nm[seg]);
    }
    io_beep(0, seg == 0 ? 2000 : (seg == 4 ? 1000 : 0));
    io_beep(1, seg == 2 ? 2000 : (seg == 4 ? 1500 : 0));
}

static void stage_io_visual(void) {
    printf("\n--- I/O module: what you can see and hear ---\n");
    if (!s_io_up) {
        skip_all(G_IO, "I/O link is down", "595 strip, buzzers");
        return;
    }
    ans_t a = ask("I/O strip: 16 LEDs, one at a time from the first to the last, then all, then "
                  "none?",
                  anim_io_strip, NULL, ASK_TIMEOUT_MS);
    io_leds(0, 0);
    confirm(G_IO, a,
            "none: 595 power, OE/MR, or SER (GPIO14). All flicker: SRCLK (GPIO22) or RCLK "
            "(GPIO23) open. Only 8 light: the second chip's SER or clocks",
            "I/O strip walks through all 16 LEDs");

    a = ask("Buzzers: a clear beep from A, then B, then both together (A lower)? The buzzer-wire "
            "LEDs glow while they sound.",
            anim_buzzers, NULL, ASK_TIMEOUT_MS);
    io_beep(0, 0);
    io_beep(1, 0);
    confirm(G_IO, a,
            "silent or weak: buzzer VCC to 3V3, GND, SIG on GPIO25/26; a barely audible beep means "
            "no transistor on the module (wiring-v1.md stage 5). Only one sounds: the other one's "
            "SIG wire",
            "buzzers A and B");
}

/* ---- Link bars ---- */

static void s3_blink(gpio_num_t pin, int idle, int count, uint32_t half_ms) {
    out_pin(pin, idle, false);
    for (int i = 0; i < count; i++) {
        gpio_set_level(pin, !idle);
        delay_ms(half_ms);
        gpio_set_level(pin, idle);
        delay_ms(half_ms);
    }
}

static void bar_gpu_sequence(void) {
    printf("  GPU bar, in this order (each blinks 3 times, lit = high except CS and RESET):\n");
    uint8_t rep[HALTZ_PT_BLOCK];
    if (s_gpu_up && gpu_spi_open(GPU_SPI_HZ)) {
        static const struct {
            uint8_t wire;
            const char *name;
        } w[] = {{HALTZ_PT_GPU_WIRE_MISO, "MISO (Pico GP7)"},
                 {HALTZ_PT_GPU_WIRE_BUSY, "BUSY (Pico GP20)"},
                 {HALTZ_PT_GPU_WIRE_FRAME, "FRAME (Pico GP21)"}};
        for (size_t i = 0; i < sizeof(w) / sizeof(w[0]); i++) {
            printf("     now: %s\n", w[i].name);
            gpu_cmd(HALTZ_PT_WIRE, (const uint8_t[]){w[i].wire, 3, 25}, 3, rep, 3 * 2 * 250 + 100);
        }
        gpu_spi_close();
    } else {
        printf("     (MISO, BUSY, FRAME skipped: GPU link is down)\n");
    }
    gpu_pins_as_gpio();
    printf("     now: SCK (S3 GPIO12; idles high, so it goes dark in the blinks)\n");
    s3_blink(PIN_GPU_SCK, 1, 3, 250);
    printf("     now: MOSI (S3 GPIO11)\n");
    s3_blink(PIN_GPU_MOSI, 0, 3, 250);
    printf("     now: CS (S3 GPIO10; lit while low)\n");
    s3_blink(PIN_GPU_CS, 1, 3, 250);
    printf("     RESET: lit while the Pico is held (shown in the GPU link test above)\n");
    gpio_set_level(PIN_GPU_CS, 1);
    gpio_set_level(PIN_GPU_SCK, 1);
    delay_ms(300);
}

static void bar_io_sequence(void) {
    printf("  I/O bar, in this order (each blinks 3 times):\n");
    if (s_io_up) {
        printf("     now: ESP32 TX2 (GPIO17 -> S3 GPIO18)\n");
        uint8_t rep[HALTZ_PT_MAX_PAYLOAD];
        io_cmd(HALTZ_PT_WIRE, (const uint8_t[]){HALTZ_PT_IO_WIRE_TX2, 3, 25}, 3, rep, NULL,
               3 * 2 * 250 + 300, NULL);
    } else {
        printf("     (ESP32 TX2 skipped: I/O link is down)\n");
    }
    printf("     now: S3 TX (GPIO17 -> ESP32 GPIO16)\n");
    uart_wait_tx_done(IO_UART_NUM, pdMS_TO_TICKS(100));
    s3_blink(PIN_IO_UART_TX, 1, 3, 250);
    uart_set_pin(IO_UART_NUM, PIN_IO_UART_TX, PIN_IO_UART_RX, UART_PIN_NO_CHANGE,
                 UART_PIN_NO_CHANGE);
    printf("     EN: lit while the ESP32 is held (shown in the I/O link test above)\n");
    delay_ms(300);
    uart_flush_input(IO_UART_NUM);
}

static void stage_bars(void) {
    printf("\n--- Link-bar LEDs: each wire's LED blinks in turn ---\n");
    const char *hint_gpu =
        "note which wire's LED stayed dark: LED turned round, 1 k resistor missing, wrong circuit "
        "(A lit = high, B lit = low), or the LED is on the wrong wire. All dark: the LED GND";
    ans_t a;
    s_repeat_ok = true;
    do {
        bar_gpu_sequence();
        a = ask("Did the GPU bar's LEDs blink one after another as listed?", NULL, NULL,
                ASK_TIMEOUT_MS);
    } while (a == A_REPEAT);
    confirm(G_BARS, a, hint_gpu, "GPU link bar (SCK MOSI MISO CS BUSY FRAME RESET)");
    do {
        bar_io_sequence();
        a = ask("Did the I/O bar's LEDs blink one after another as listed?", NULL, NULL,
                ASK_TIMEOUT_MS);
    } while (a == A_REPEAT);
    s_repeat_ok = false;
    confirm(G_BARS, a, hint_gpu, "I/O link bar (S3 TX, ESP32 TX, EN)");
}

/* ======================================================================================== */
/* Live panel: turn every knob, press every button, push the stick                          */
/* ======================================================================================== */

typedef struct {
    const char *name;
    const char *wires;
    haltz_pt_span_t span;
    bool active; /* its link is up */
    bool done;
} knob_t;

enum { K_CPU, K_BUS, K_GPU, K_IO, K_SPEED, K_COUNT };

static bool knob_read(int k, uint16_t *raw) {
    uint16_t spread;
    switch (k) {
    case K_CPU: local_analog(0, raw, &spread); return true;
    case K_BUS: local_analog(1, raw, &spread); return true;
    case K_GPU: return gpu_analog(raw, &spread);
    case K_IO: return io_analog(HALTZ_PT_IO_AN_KNOB, raw, &spread);
    default: return io_analog(HALTZ_PT_IO_AN_SPEED, raw, &spread);
    }
}

static const char *knob_hint(const haltz_pt_span_t *s) {
    bool low = s->n > 0 && s->min <= HALTZ_PT_KNOB_LO;
    bool high = s->n > 0 && s->max >= HALTZ_PT_KNOB_HI;
    if (s->n == 0) {
        return "no reading at all";
    }
    if (s->max - s->min < 200) {
        return "the value never moved: wiper wire open, or the knob not turned";
    }
    if (low && !high) {
        return "never reached the top: the knob's 3V3 end is open (or you did not turn it fully)";
    }
    if (high && !low) {
        return "never reached the bottom: the knob's GND end is open (or you did not turn it fully)";
    }
    return "moved, but not end to end: turn it fully both ways";
}

static void stage_live(void) {
    printf("\n--- Live panel: turn every knob end to end, press every button ---\n");
    printf("  Knobs: CPU, bus, GPU, I/O program, I/O speed. Buttons: STEP, power, stick.\n");
    printf("  The LED strips follow: knobs as bars, the CPU strip's last chip counts what is done.\n");
    printf("  %d s at most; BOOT (or key n) ends it early.\n", LIVE_MS / 1000);
    knob_t kn[K_COUNT] = {
        {"CPU knob", "(GPIO1)", {0}, s_adc_ok, false},
        {"bus knob", "(GPIO2)", {0}, s_adc_ok, false},
        {"GPU knob", "(GP28)", {0}, s_gpu_up, false},
        {"I/O knob", "(GPIO36)", {0}, s_io_up, false},
        {"I/O speed knob", "(GPIO39)", {0}, s_io_up, false},
    };
    for (int k = 0; k < K_COUNT; k++) {
        haltz_pt_span_init(&kn[k].span);
    }
    bool step_done = false, pwr_done = false, stick_done = false;
    bool gpu_open = s_gpu_up && gpu_spi_open(GPU_SPI_HZ);
    if (s_gpu_up && !gpu_open) {
        kn[K_GPU].active = false;
    }
    drain_keys();
    wait_released();

    int64_t t0 = now_ms(), last_print = 0;
    uint16_t last_raw[K_COUNT] = {0};
    int done_count = 0;
    while (now_ms() - t0 < LIVE_MS) {
        bool all = true;
        for (int k = 0; k < K_COUNT; k++) {
            if (!kn[k].active) {
                continue;
            }
            uint16_t raw;
            if (knob_read(k, &raw)) {
                last_raw[k] = raw;
                haltz_pt_span_add(&kn[k].span, raw);
                if (!kn[k].done && haltz_pt_span_full(&kn[k].span, HALTZ_PT_KNOB_LO,
                                                       HALTZ_PT_KNOB_HI)) {
                    kn[k].done = true;
                    printf("  >> %s %s: seen from %d to %d\n", kn[k].name, kn[k].wires,
                           kn[k].span.min, kn[k].span.max);
                    done_count++;
                }
            }
            all &= kn[k].done;
        }
        if (!step_done && pressed(PIN_PANEL_STEP)) {
            step_done = true;
            printf("  >> STEP button (GPIO41) pressed\n");
            done_count++;
        }
        if (!pwr_done && pressed(PIN_POWER_BUTTON)) {
            pwr_done = true;
            printf("  >> power button (GPIO16) pressed\n");
            done_count++;
        }
        uint8_t bits = 0;
        if (s_io_up && io_inputs(&bits) && !stick_done && (bits & HALTZ_PT_IN_STICK_BTN)) {
            stick_done = true;
            printf("  >> stick button (GPIO32) pressed\n");
            done_count++;
        }
        all &= step_done && pwr_done && (stick_done || !s_io_up);

        /* the strips follow */
        uint8_t cpu[HALTZ_LEDS_CPU_CHIPS] = {
            haltz_leds_bar(last_raw[K_CPU], 4095), haltz_leds_bar(last_raw[K_BUS], 4095),
            (uint8_t)((1u << (done_count > 8 ? 8 : done_count)) - 1u)};
        strip_show(cpu);
        if (gpu_open) {
            gpu_leds(haltz_leds_bar(last_raw[K_GPU], 4095), 0);
        }
        if (s_io_up) {
            io_leds((uint8_t)(haltz_leds_bar(last_raw[K_IO], 4095) |
                              ((bits & HALTZ_PT_IN_STICK_BTN) ? HALTZ_LEDS_IO_BUTTON : 0)),
                    haltz_leds_bar(last_raw[K_SPEED], 4095));
        }

        if (now_ms() - last_print > 1000) {
            last_print = now_ms();
            printf("  knobs %%: cpu %3d bus %3d gpu %3d io %3d speed %3d | STEP %c power %c stick-btn %c\n",
                   last_raw[K_CPU] * 100 / 4095, last_raw[K_BUS] * 100 / 4095,
                   last_raw[K_GPU] * 100 / 4095, last_raw[K_IO] * 100 / 4095,
                   last_raw[K_SPEED] * 100 / 4095, pressed(PIN_PANEL_STEP) ? '#' : '.',
                   pressed(PIN_POWER_BUTTON) ? '#' : '.', (bits & HALTZ_PT_IN_STICK_BTN) ? '#' : '.');
        }
        if (all) {
            break;
        }
        ans_t a = poll_answer();
        if (a == A_NO) {
            printf("  (ended early)\n");
            break;
        }
        delay_ms(5);
    }

    for (int k = 0; k < K_COUNT; k++) {
        const char *g = k == K_CPU || k == K_BUS ? G_CPU : (k == K_GPU ? G_GPU : G_IO);
        if (!kn[k].active) {
            skip_all(g, "link is down", kn[k].name);
        } else {
            check(g, kn[k].done, knob_hint(&kn[k].span), "%s %s turned end to end (%d..%d)",
                  kn[k].name, kn[k].wires, kn[k].span.n ? kn[k].span.min : 0, kn[k].span.max);
        }
    }
    check(G_CPU, step_done, "STEP (GPIO41 to GND) never read pressed: wire or button",
          "STEP button pressed");
    check(G_CPU, pwr_done, "the power button (GPIO16 to GND) never read pressed: wire or button",
          "power button pressed");
    if (s_io_up) {
        check(G_IO, stick_done, "GPIO32 to GND never read pressed: wire or the stick's button",
              "stick button pressed");
    }
    strip_off();
    if (gpu_open) {
        gpu_leds(0, 0);
        gpu_spi_close();
    }
    if (s_io_up) {
        io_leds(0, 0);
    }
}

/* The stick: push each way, in the order asked. Wrong axis or sign points at STICK_* flags. */
static void stage_stick(void) {
    if (!s_io_up) {
        skip_all(G_IO, "I/O link is down", "stick directions");
        return;
    }
    printf("\n--- Stick: push it all the way when asked, then let go ---\n");
    static const struct {
        const char *word;
        int axis; /* 0 X, 1 Y */
        int sign;
    } dir[4] = {{"RIGHT", 0, +1}, {"LEFT", 0, -1}, {"UP", 1, +1}, {"DOWN", 1, -1}};
    for (int d = 0; d < 4; d++) {
        printf("  push the stick %s (10 s)...\n", dir[d].word);
        int64_t t0 = now_ms();
        int ox = 0, oy = 0;
        bool got = false;
        while (now_ms() - t0 < 10000 && !got) {
            uint16_t rx, ry, sp;
            if (io_analog(HALTZ_PT_IO_AN_STICK_X, &rx, &sp) &&
                io_analog(HALTZ_PT_IO_AN_STICK_Y, &ry, &sp)) {
                int x = rx - s_stick_cx, y = ry - s_stick_cy;
                if (s_io_flags & HALTZ_PT_FLAG_STICK_SWAP) {
                    int t = x;
                    x = y;
                    y = t;
                }
                if (s_io_flags & HALTZ_PT_FLAG_STICK_INV_X) {
                    x = -x;
                }
                if (s_io_flags & HALTZ_PT_FLAG_STICK_INV_Y) {
                    y = -y;
                }
                ox = x;
                oy = y;
                got = abs(x) > 700 || abs(y) > 700;
            }
            if (poll_answer() == A_NO) {
                break;
            }
            delay_ms(20);
        }
        const char *hint = NULL;
        bool ok = false;
        if (!got) {
            hint = "the stick did not move far enough, or X/Y wires (GPIO34, GPIO35) are open";
        } else {
            int main_v = dir[d].axis == 0 ? ox : oy;
            int cross = dir[d].axis == 0 ? oy : ox;
            if (abs(cross) > abs(main_v)) {
                hint = "the other axis moved: X and Y are exchanged. Set STICK_SWAP_XY in "
                       "io-esp32 board_pins.h (or the X/Y wires are swapped)";
            } else if (main_v * dir[d].sign < 0) {
                hint = dir[d].axis == 0 ? "X has the wrong sign: flip STICK_INVERT_X in io-esp32 "
                                          "board_pins.h"
                                        : "Y has the wrong sign: flip STICK_INVERT_Y in io-esp32 "
                                          "board_pins.h";
            } else {
                ok = true;
            }
        }
        check(G_IO, ok, hint, "stick %s (x %+d, y %+d)", dir[d].word, ox, oy);
        if (got) {
            printf("  let go...\n");
            delay_ms(700);
        }
    }
}

/* ======================================================================================== */
/* Report                                                                                   */
/* ======================================================================================== */

static void summary(void) {
    printf("\n==========================================\n");
    printf(" HZI+ WIRING TEST - REPORT\n");
    printf("==========================================\n");
    int total_fail = 0, total_unchecked = 0, total_skip = 0;
    for (int g = 0; g < N_GROUPS; g++) {
        int c[4] = {0, 0, 0, 0};
        for (int i = 0; i < s_nitems; i++) {
            if (strcmp(s_items[i].group, k_groups[g]) == 0) {
                c[s_items[i].res]++;
            }
        }
        if (c[0] + c[1] + c[2] + c[3] == 0) {
            continue;
        }
        printf(" %-14s %2d ok, %2d FAIL, %2d skipped, %2d unchecked\n", k_groups[g], c[R_PASS],
               c[R_FAIL], c[R_SKIP], c[R_UNCHECKED]);
        total_fail += c[R_FAIL];
        total_skip += c[R_SKIP];
        total_unchecked += c[R_UNCHECKED];
    }
    if (total_fail > 0) {
        printf("\n Look at these (the wire to check is printed under each):\n");
        for (int i = 0; i < s_nitems; i++) {
            if (s_items[i].res == R_FAIL) {
                printf("  FAIL  [%s] %s\n", s_items[i].group, s_items[i].name);
                if (s_items[i].hint[0] != '\0') {
                    printf("          -> %s\n", s_items[i].hint);
                }
            }
        }
    }
    if (total_unchecked + total_skip > 0) {
        printf("\n Not checked:\n");
        for (int i = 0; i < s_nitems; i++) {
            if (s_items[i].res == R_SKIP || s_items[i].res == R_UNCHECKED) {
                printf("  %s  [%s] %s\n", s_items[i].res == R_SKIP ? "skip " : "no ans", s_items[i].group,
                       s_items[i].name);
            }
        }
    }
    printf("\n");
    if (total_fail == 0 && total_unchecked + total_skip == 0) {
        printf(" ALL PASS. HZI+ is wired as the docs say.\n");
    } else if (total_fail == 0) {
        printf(" No failures; %d item(s) were not checked (see above).\n",
               total_unchecked + total_skip);
    } else {
        printf(" %d FAIL. Fix the wires above, then press BOOT to run everything again.\n",
               total_fail);
    }
    printf("==========================================\n");
    printf("BOOT (or key r) runs the whole test again.\n");
}

static void test_task(void *arg) {
    (void)arg;
    con_keys_init();
    in_pin(PIN_PANEL_STEP, GPIO_PULLUP_ONLY);
    in_pin(PIN_POWER_BUTTON, GPIO_PULLUP_ONLY);
    in_pin(PIN_HALT_BUTTON, GPIO_PULLUP_ONLY);
    strip_init();
    strip_off();
    local_adc_init();

    printf("\n==========================================\n");
    printf(" HALTZ CPU - HZI+ ALL-IN-ONE WIRING TEST (v%d)\n", HALTZ_PT_VERSION);
    printf(" docs/wiring-plus-test-ko.md; S3 console at 115200\n");
    printf("==========================================\n");
    printf("Needs haltz_gpu_plustest.uf2 on the Pico and esp32dev_plustest on the ESP32.\n");
    printf("Answers: STEP or y = yes | BOOT or n = no | power or s = skip (no answer: 30 s).\n");
    delay_ms(1500);

    while (true) {
        s_nitems = 0;
        s_gpu_up = s_io_up = false;
        s_gpu_flags = s_io_flags = 0;

        stage_gpu_link();
        stage_io_link();
        stage_rest();
        stage_cpu_visual();
        stage_gpu_visual();
        stage_io_visual();
        stage_bars();
        stage_live();
        stage_stick();
        gpu_spi_close();
        gpu_pins_as_gpio();
        summary();

        drain_keys();
        wait_released();
        while (true) { /* BOOT or r: again */
            int c = con_read_key();
            if (c == 'r' || c == 'R' || pressed(PIN_HALT_BUTTON)) {
                break;
            }
            delay_ms(20);
        }
        wait_released();
        printf("\n\n##########  running again  ##########\n");
    }
}

void haltz_plus_test(void) {
    /* Its own task: app_main's stack is too small for this. */
    xTaskCreatePinnedToCore(test_task, "plustest", 10240, NULL, 5, NULL, 0);
    vTaskDelete(NULL); /* the rest of app_main must not start */
}

#endif /* HALTZ_PLUS_TEST */
