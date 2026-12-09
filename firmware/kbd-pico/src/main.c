/*
 * HALTZ keyboard (HZI+, Pico 2 W #2): docs/hziplus-v1.md section 4, haltz/kbd.h.
 *
 * Core 0 only:
 *   - Scan: one column step at a time. The column driven LOW stays driven for the whole step,
 *     so its LED on the column stays lit (at the slowest knob setting a visitor watches the
 *     scan walk across the pads). At the end of a step the rows are read; after C11 the loose
 *     keys too, and kbd_scan() turns the whole scan into a report. A changed report goes out
 *     at once as KB_KEYS.
 *   - The knob (GP26) sets column steps per second: 2 .. 2000 on haltz_knob_curve(), 2000
 *     (a whole scan every 6 ms) at 248-255. SPEED tells the I/O board.
 *   - Link (UART0): HELLO at boot and as the answer to the I/O board's; every 250 ms SPEED,
 *     KB_STATUS and KB_KEYS again (less often while the bus knob slows the link).
 *   - Bus knob (LINK_RATE from the I/O board): ACK at the old rate, then switch. FAST and SLOW
 *     on the UART, VISIBLE (2-50 bit/s) as a software UART from a repeating timer
 *     (haltz/softlink.h). Nothing good heard for the fallback time: back to FAST.
 * USB console: s statistics, k the key state, v version.
 */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hardware/adc.h"
#include "hardware/gpio.h"
#include "hardware/sync.h"
#include "hardware/uart.h"
#include "pico/stdlib.h"

#include "board_pins.h"
#include "haltz/board_ids.h"
#include "haltz/io_msgs.h"
#include "haltz/kbd.h"
#include "haltz/linkrate.h"
#include "haltz/msgs.h"
#include "haltz/softlink.h"
#include "haltz/packet.h"
#include "haltz/proto.h"
#include "haltz/speed.h"
#include "kbd_keys.h"

#if defined(__has_include)
#if __has_include("haltz_git_hash.h")
#include "haltz_git_hash.h"
#endif
#endif
#ifndef HALTZ_GIT_HASH
#define HALTZ_GIT_HASH "00000000"
#endif

#define LINK_UART      uart0
#define STEPS_MIN      2u    /* column steps per second at the bottom of the knob */
#define STEPS_FULL     2000u /* at full speed: a whole scan every 6 ms */
#define KNOB_EVERY_MS  20
#define KNOB_SAMPLES   8
#define KNOB_LO        40
#define KNOB_HI        4050
#define KNOB_HYST      2

static const uint8_t k_loose_pins[KBD_LOOSE_COUNT] = PIN_LOOSE;

static kbd_t g_kbd;
static kbd_raw_t g_raw;      /* the scan being collected */
static int g_col;            /* the column driven now */
static uint32_t g_step_us = 1000000u / STEPS_FULL;
static absolute_time_t g_next_step;
static uint32_t g_scans, g_scans_per_s, g_scans_at_second;
static absolute_time_t g_next_second;

static int g_knob = -1;
static int g_knob_filt16;
static uint32_t g_steps_per_s = STEPS_FULL;
static absolute_time_t g_next_knob;

static haltz_decoder_t g_dec;
static absolute_time_t g_last_rx;
static bool g_rx_partial;
static bool g_io_seen;
static uint8_t g_sticky_sent; /* sticky flags in the last KB_STATUS sent for a change */
static uint16_t g_crc_errors;
static absolute_time_t g_next_status;

static haltz_lr_t g_lr;              /* the link's rate (bus knob) */
static haltz_suart_t g_soft;         /* VISIBLE: the software UART, ticked by g_soft_timer */
static repeating_timer_t g_soft_timer;
static volatile bool g_soft_on;

static uint32_t now_ms(void) {
    return to_ms_since_boot(get_absolute_time());
}

/* ---- link -------------------------------------------------------------------------------- */

static bool soft_tick(repeating_timer_t *t) {
    (void)t;
    gpio_put(PIN_LINK_TX, haltz_suart_tick(&g_soft, gpio_get(PIN_LINK_RX)) != 0);
    return true;
}

/* Switch the link to a rate (what was sent at the old one is out). */
static void link_apply(const haltz_link_rate_t *r) {
    if (g_soft_on) {
        cancel_repeating_timer(&g_soft_timer);
        g_soft_on = false;
    }
    if (r->mode != HALTZ_LINK_VISIBLE) {
        uart_set_baudrate(LINK_UART, r->bits_per_s);
        gpio_set_function(PIN_LINK_TX, GPIO_FUNC_UART);
        gpio_set_function(PIN_LINK_RX, GPIO_FUNC_UART);
        while (uart_is_readable(LINK_UART)) {
            (void)uart_getc(LINK_UART); /* bytes at the old rate */
        }
    } else {
        gpio_init(PIN_LINK_TX);
        gpio_put(PIN_LINK_TX, 1);
        gpio_set_dir(PIN_LINK_TX, GPIO_OUT);
        gpio_init(PIN_LINK_RX);
        gpio_set_dir(PIN_LINK_RX, GPIO_IN);
        gpio_pull_up(PIN_LINK_RX);
        haltz_suart_init(&g_soft);
        int64_t period = -(int64_t)(1000000u / (r->bits_per_s * HALTZ_SUART_OVERSAMPLE));
        g_soft_on = add_repeating_timer_us(period, soft_tick, NULL, &g_soft_timer);
    }
    printf("link: rate %s, %lu bit/s\n",
           r->mode == HALTZ_LINK_FAST ? "FAST" : r->mode == HALTZ_LINK_SLOW ? "SLOW" : "VISIBLE",
           (unsigned long)r->bits_per_s);
}

static void soft_write(const uint8_t *p, size_t n) {
    for (;;) { /* a whole frame: wait for room (at VISIBLE speed this is the point) */
        uint32_t irq = save_and_disable_interrupts();
        bool room = haltz_suart_tx_free(&g_soft) >= n;
        if (room) {
            haltz_suart_write(&g_soft, p, n);
        }
        restore_interrupts(irq);
        if (room || !g_soft_on) {
            return;
        }
        sleep_ms(5);
    }
}

static bool link_tx_idle(void) {
    if (!g_soft_on) {
        return (uart_get_hw(LINK_UART)->fr & UART_UARTFR_BUSY_BITS) == 0;
    }
    uint32_t irq = save_and_disable_interrupts();
    bool idle = haltz_suart_tx_idle(&g_soft);
    restore_interrupts(irq);
    return idle;
}

static void link_tx_wait(void) {
    if (!g_soft_on) {
        uart_tx_wait_blocking(LINK_UART);
        return;
    }
    while (!link_tx_idle()) {
        sleep_ms(5);
    }
}

static void send_frame(uint8_t type, const uint8_t *payload, size_t len) {
    uint8_t frame[HALTZ_MAX_FRAME];
    size_t n = 0;
    if (haltz_frame_encode(type, payload, len, frame, sizeof frame, &n) == HALTZ_OK) {
        if (g_soft_on) {
            soft_write(frame, n);
        } else {
            uart_write_blocking(LINK_UART, frame, n);
        }
    }
}

static void send_hello(void) {
    haltz_hello_t h = {.board_id = HALTZ_BOARD_KBD, .proto_version = HALTZ_PROTO_VERSION};
    haltz_git_hash_parse(HALTZ_GIT_HASH, h.git_hash);
    uint8_t p[HALTZ_MSG_HELLO_LEN];
    haltz_hello_pack(&h, p, sizeof p);
    send_frame(HALTZ_MSG_HELLO, p, sizeof p);
}

static void send_keys(void) {
    uint8_t p[HALTZ_MSG_KB_KEYS_LEN];
    size_t n = 0;
    if (haltz_io_keys_pack(&g_kbd.report, p, sizeof p, &n) == HALTZ_OK) {
        send_frame(HALTZ_MSG_KB_KEYS, p, n);
    }
}

static uint16_t speed_interval_ms(void) {
    return g_steps_per_s >= STEPS_FULL ? 0 : haltz_speed_interval_ms(g_steps_per_s * 10u);
}

static void send_speed(void) {
    haltz_speed_t sp = {.knob = (uint8_t)(g_knob < 0 ? 255 : g_knob),
                        .flags = 0,
                        .interval_ms = speed_interval_ms()};
    uint8_t p[HALTZ_MSG_SPEED_LEN];
    haltz_speed_pack(&sp, p, sizeof p);
    send_frame(HALTZ_MSG_SPEED, p, sizeof p);
}

static void send_status(void) {
    haltz_kb_status_t st = {
        .uptime_ms = now_ms(),
        .scans_per_s = (uint16_t)(g_scans_per_s > 0xFFFF ? 0xFFFF : g_scans_per_s),
        .ghosts = (uint16_t)g_kbd.ghosts,
        .crc_errors = g_crc_errors,
        .flags = (uint8_t)((g_io_seen ? HALTZ_KBD_STATUS_IO_SEEN : 0) | kbd_sticky_flags(&g_kbd)),
    };
    uint8_t p[HALTZ_MSG_KB_STATUS_LEN];
    haltz_kb_status_pack(&st, p, sizeof p);
    send_speed();
    send_frame(HALTZ_MSG_KB_STATUS, p, sizeof p);
    send_keys();
}

/* LINK_RATE: ACK at the old rate, then switch. The same rate again is a keepalive. */
static void handle_link_rate(const haltz_frame_t *f) {
    haltz_link_rate_t r;
    if (haltz_link_rate_unpack(&r, f->payload, f->len) != HALTZ_OK) {
        return;
    }
    haltz_ack_t a = {.type = HALTZ_MSG_LINK_RATE};
    uint8_t p[HALTZ_MSG_ACK_LEN];
    haltz_ack_pack(&a, p, sizeof p);
    send_frame(HALTZ_MSG_ACK, p, sizeof p);
    if (r.mode == g_lr.now.mode && r.bits_per_s == g_lr.now.bits_per_s) {
        return;
    }
    link_tx_wait();
    link_apply(&r);
    haltz_lr_peer_set(&g_lr, &r, now_ms());
}

/* The time between SPEED / KB_STATUS / KB_KEYS repeats: 250 ms, longer on a slowed link. */
static uint32_t status_every_ms(void) {
    if (g_lr.now.mode == HALTZ_LINK_FAST) {
        return HALTZ_KBD_STATUS_EVERY_MS;
    }
    uint32_t t = haltz_link_fallback_ms(g_lr.now.mode, g_lr.now.bits_per_s,
                                        HALTZ_LINK_LONGEST_UART, false) /
                 HALTZ_LINK_KEEPALIVE_DIV;
    return t > HALTZ_KBD_STATUS_EVERY_MS ? t : HALTZ_KBD_STATUS_EVERY_MS;
}

static void handle_frame(const haltz_frame_t *f) {
    haltz_lr_good_frame(&g_lr, now_ms());
    if (f->type == HALTZ_MSG_LINK_RATE) {
        handle_link_rate(f);
        return;
    }
    haltz_hello_t h;
    if (f->type == HALTZ_MSG_HELLO && haltz_hello_unpack(&h, f->payload, f->len) == HALTZ_OK) {
        if (!g_io_seen) {
            char git[9];
            haltz_git_hash_format(h.git_hash, git);
            printf("link: HELLO from board %u, protocol v%u, git %s%s\n", h.board_id,
                   h.proto_version, git,
                   h.proto_version != HALTZ_PROTO_VERSION ? "  (PROTOCOL VERSION DIFFERS!)" : "");
        }
        g_io_seen = true;
        send_hello();
        send_status(); /* the whole state at once */
    }
}

/* One received byte, from the UART or the software UART. */
static bool link_getc(uint8_t *b) {
    if (g_soft_on) {
        uint32_t irq = save_and_disable_interrupts();
        size_t n = haltz_suart_read(&g_soft, b, 1);
        restore_interrupts(irq);
        return n == 1;
    }
    if (!uart_is_readable(LINK_UART)) {
        return false;
    }
    *b = (uint8_t)uart_getc(LINK_UART);
    return true;
}

static void link_poll(void) {
    uint8_t b;
    while (link_getc(&b)) {
        g_last_rx = get_absolute_time();
        g_rx_partial = true;
        for (haltz_dec_result_t r = haltz_decoder_feed(&g_dec, b); r != HALTZ_DEC_NEED_MORE;
             r = haltz_decoder_poll(&g_dec)) {
            if (r == HALTZ_DEC_FRAME) {
                handle_frame(haltz_decoder_frame(&g_dec));
            } else {
                g_crc_errors++;
            }
        }
    }
    uint32_t flush_ms = haltz_link_send_ms(g_lr.now.bits_per_s, 3, false); /* 3 bytes */
    if (flush_ms < HALTZ_KBD_IDLE_FLUSH_MS) {
        flush_ms = HALTZ_KBD_IDLE_FLUSH_MS;
    }
    if (g_rx_partial &&
        absolute_time_diff_us(g_last_rx, get_absolute_time()) > (int64_t)flush_ms * 1000) {
        g_rx_partial = false;
        for (haltz_dec_result_t r = haltz_decoder_flush(&g_dec); r != HALTZ_DEC_NEED_MORE;
             r = haltz_decoder_poll(&g_dec)) {
            if (r == HALTZ_DEC_FRAME) {
                handle_frame(haltz_decoder_frame(&g_dec));
            } else {
                g_crc_errors++;
            }
        }
    }
    if (haltz_lr_fallback(&g_lr, now_ms())) {
        link_apply(&g_lr.now); /* silent at a slowed rate: back to FAST, as the I/O board */
    }
    if (time_reached(g_next_status) && link_tx_idle()) {
        g_next_status = make_timeout_time_ms(status_every_ms());
        send_status();
    }
}

/* ---- matrix ------------------------------------------------------------------------------ */

static void drive_col(int c, bool on) {
    uint pin = (uint)(PIN_COL_FIRST + c);
    if (on) {
        gpio_put(pin, 0);
        gpio_set_dir(pin, GPIO_OUT);
    } else {
        gpio_set_dir(pin, GPIO_IN); /* released: another column's key can't short to it */
    }
}

static void matrix_init(void) {
    for (int c = 0; c < KBD_COLS; c++) {
        gpio_init((uint)(PIN_COL_FIRST + c));
        gpio_set_dir((uint)(PIN_COL_FIRST + c), GPIO_IN);
        gpio_disable_pulls((uint)(PIN_COL_FIRST + c));
    }
    for (int r = 0; r < KBD_ROWS; r++) {
        gpio_init((uint)(PIN_ROW_FIRST + r));
        gpio_set_dir((uint)(PIN_ROW_FIRST + r), GPIO_IN);
        gpio_pull_up((uint)(PIN_ROW_FIRST + r));
    }
    for (int i = 0; i < KBD_LOOSE_COUNT; i++) {
        gpio_init(k_loose_pins[i]);
        gpio_set_dir(k_loose_pins[i], GPIO_IN);
        gpio_pull_up(k_loose_pins[i]);
    }
    kbd_init(&g_kbd);
    g_col = 0;
    drive_col(0, true);
    g_next_step = make_timeout_time_us(g_step_us);
}

/* The end of a column step: read its rows, then drive the next column. */
static void matrix_step(void) {
    if (!time_reached(g_next_step)) {
        return;
    }
    g_next_step = delayed_by_us(g_next_step, g_step_us);
    if (absolute_time_diff_us(g_next_step, get_absolute_time()) > 100000) {
        g_next_step = make_timeout_time_us(g_step_us); /* far behind: don't catch up */
    }
    uint32_t rows = gpio_get_all();
    for (int r = 0; r < KBD_ROWS; r++) {
        uint16_t bit = (uint16_t)(1u << g_col);
        if ((rows & (1u << (PIN_ROW_FIRST + r))) == 0) {
            g_raw.cols[r] |= bit; /* pulled LOW through a closed key */
        } else {
            g_raw.cols[r] &= (uint16_t)~bit;
        }
    }
    drive_col(g_col, false);
    if (++g_col == KBD_COLS) {
        g_col = 0;
        g_raw.loose = 0;
        for (int i = 0; i < KBD_LOOSE_COUNT; i++) {
            if (!gpio_get(k_loose_pins[i])) {
                g_raw.loose |= (uint8_t)(1u << i);
            }
        }
        g_scans++;
        if (kbd_scan(&g_kbd, &g_raw)) {
            send_keys();
        }
        uint8_t sticky = kbd_sticky_flags(&g_kbd);
        if (sticky != g_sticky_sent) {
            g_sticky_sent = sticky;
            send_status(); /* the I/O module's sticky LEDs follow at once */
        }
    }
    drive_col(g_col, true); /* read at the end of its step: long settled by then */
}

/* ---- knob -------------------------------------------------------------------------------- */

static int knob_read(void) {
    int sum = 0;
    for (int i = 0; i < KNOB_SAMPLES; i++) {
        sum += adc_read();
    }
    int k = (sum / KNOB_SAMPLES - KNOB_LO) * 255 / (KNOB_HI - KNOB_LO);
    return k < 0 ? 0 : (k > 255 ? 255 : k);
}

static void set_knob(int k) {
    g_knob = k;
    g_steps_per_s = haltz_knob_full((uint8_t)k) ? STEPS_FULL
                                                : haltz_knob_curve((uint8_t)k, STEPS_MIN, STEPS_FULL);
    g_step_us = 1000000u / g_steps_per_s;
    g_next_step = make_timeout_time_us(g_step_us); /* a faster knob takes effect at once */
}

static void knob_poll(void) {
    if (!time_reached(g_next_knob)) {
        return;
    }
    g_next_knob = make_timeout_time_ms(KNOB_EVERY_MS);
    g_knob_filt16 += knob_read() - g_knob_filt16 / 16;
    int k = g_knob_filt16 / 16;
    if (abs(k - g_knob) >= KNOB_HYST || ((k == 0 || k == 255) && k != g_knob)) {
        uint32_t before = g_steps_per_s;
        set_knob(k);
        if (g_steps_per_s != before) {
            send_speed();
            printf("knob: %d, %lu column steps per second\n", k, (unsigned long)g_steps_per_s);
        }
    }
}

/* ---- console ----------------------------------------------------------------------------- */

static void print_banner(void) {
    printf("\nHALTZ keyboard (HZI+), protocol v%u, git %s\n", (unsigned)HALTZ_PROTO_VERSION,
           HALTZ_GIT_HASH);
    printf("keys: s stats, k key state, v version\n");
}

static void console(void) {
    int c = getchar_timeout_us(0);
    if (c == PICO_ERROR_TIMEOUT) {
        return;
    }
    if (c == 's') {
        printf("scan: %lu scans/s, knob %d, %lu column steps/s, %lu ghost scans dropped\n",
               (unsigned long)g_scans_per_s, g_knob, (unsigned long)g_steps_per_s,
               (unsigned long)g_kbd.ghosts);
        printf("link: I/O board %s, %u bad frames\n", g_io_seen ? "seen" : "not seen yet",
               (unsigned)g_crc_errors);
    } else if (c == 'k') {
        for (int r = 0; r < KBD_ROWS; r++) {
            printf("R%d ", r);
            for (int col = 0; col < KBD_COLS; col++) {
                printf("%c", (g_kbd.stable.cols[r] >> col) & 1u ? '#' : '.');
                if (col % 4 == 3) {
                    printf(" ");
                }
            }
            printf("\n");
        }
        printf("loose %02X (Shift Ctrl Fn Space MENU HALT), report: mods %02X, keys",
               g_kbd.stable.loose, g_kbd.report.modifiers);
        for (int i = 0; i < g_kbd.report.count; i++) {
            printf(" %02X", g_kbd.report.usages[i]);
        }
        printf("\n");
    } else if (c == 'v') {
        print_banner();
    } else if (c != '\r' && c != '\n') {
        printf("keys: s stats, k key state, v version\n");
    }
}

/* ---- main -------------------------------------------------------------------------------- */

int main(void) {
    uart_init(LINK_UART, HALTZ_KBD_BAUD);
    gpio_set_function(PIN_LINK_TX, GPIO_FUNC_UART);
    gpio_set_function(PIN_LINK_RX, GPIO_FUNC_UART);
    gpio_pull_up(PIN_LINK_RX); /* idle HIGH while the I/O board is in reset */
    stdio_init_all();

    adc_init();
    adc_gpio_init(PIN_SPEED_KNOB);
    adc_select_input(ADC_SPEED_KNOB);
    g_knob_filt16 = knob_read() * 16;

    matrix_init();
    set_knob(g_knob_filt16 / 16);
    haltz_decoder_init(&g_dec);
    haltz_lr_init(&g_lr, HALTZ_KBD_BAUD, HALTZ_LINK_LONGEST_UART, false, now_ms());
    print_banner();
    printf("knob: %d, %lu column steps per second\n", g_knob, (unsigned long)g_steps_per_s);
    send_hello();
    g_next_status = make_timeout_time_ms(HALTZ_KBD_STATUS_EVERY_MS);
    g_next_second = make_timeout_time_ms(1000);

    for (;;) {
        matrix_step();
        link_poll();
        knob_poll();
        if (time_reached(g_next_second)) {
            g_next_second = delayed_by_ms(g_next_second, 1000);
            g_scans_per_s = g_scans - g_scans_at_second;
            g_scans_at_second = g_scans;
        }
        console();
    }
}
