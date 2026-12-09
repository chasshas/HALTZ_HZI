/*
 * HALTZ I/O: the keyboard link (kb_link.h).
 *
 * States: RESET (RUN held low HALTZ_KBD_RESET_MS) -> HANDSHAKE (our HELLO every 100 ms until
 * the keyboard's HELLO comes) -> UP. UP falls back to RESET when nothing arrives for
 * HALTZ_KBD_DEAD_MS. After 3 failed handshakes the keyboard counts as missing and is tried
 * again every 10 s, quietly.
 */
#include "kb_link.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "board_pins.h"

#if HALTZ_PLUS && HALTZ_KBD_MODULE

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "haltz/board_ids.h"
#include "haltz/linkrate.h"
#include "haltz_esp_uart.h"
#include "haltz/packet.h"
#include "haltz/proto.h"

#if defined(__has_include)
#if __has_include("haltz_git_hash.h")
#include "haltz_git_hash.h"
#endif
#endif
#ifndef HALTZ_GIT_HASH
#define HALTZ_GIT_HASH "00000000"
#endif

#define UART_NUM        UART_NUM_1
#define UART_RX_BUF     512
#define TASK_STACK      3072
#define TASK_PRIO       5
#define TASK_CORE       1
#define HELLO_TIMEOUT_MS 3000
#define HELLO_TRIES     3
#define MISSING_RETRY_MS 10000
#define HELLO_AGAIN_MS  500 /* an unasked HELLO while up: answer once (the keyboard rebooted) */

typedef enum { KB_RESET, KB_HANDSHAKE, KB_UP, KB_MISSING } kb_state_t;

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static kb_state_t s_state = KB_RESET;
static haltz_io_keys_t s_keys;
static bool s_keys_changed;
static kb_link_stats_t s_stats;
static haltz_decoder_t s_dec;
static int s_tries;

/* HZI+ bus knob: the rate the I/O link runs at is passed on (kb_link_set_rate); the keyboard
 * ACKs a LINK_RATE and both switch. Task only, except s_want (under s_mux). */
#define RATE_EVERY_MS 100
static haltz_esp_uart_t s_uart;
static haltz_lr_t s_lr;
static haltz_link_rate_t s_want = {HALTZ_LINK_FAST, HALTZ_KBD_BAUD};
static int64_t s_last_tx;

static int64_t now_ms(void) {
    return esp_timer_get_time() / 1000;
}

static void send_frame(uint8_t type, const uint8_t *payload, size_t len) {
    uint8_t frame[HALTZ_MAX_FRAME];
    size_t n = 0;
    if (haltz_frame_encode(type, payload, len, frame, sizeof frame, &n) == HALTZ_OK &&
        haltz_esp_uart_write(&s_uart, frame, n)) {
        s_last_tx = now_ms();
    }
}

static void send_hello(void) {
    haltz_hello_t h = {.board_id = HALTZ_BOARD_IO, .proto_version = HALTZ_PROTO_VERSION};
    haltz_git_hash_parse(HALTZ_GIT_HASH, h.git_hash);
    uint8_t p[HALTZ_MSG_HELLO_LEN];
    haltz_hello_pack(&h, p, sizeof p);
    send_frame(HALTZ_MSG_HELLO, p, sizeof p);
}

static void set_keys(const haltz_io_keys_t *k) {
    portENTER_CRITICAL(&s_mux);
    if (memcmp(k, &s_keys, sizeof s_keys) != 0) {
        s_keys = *k;
        s_keys_changed = true;
    }
    portEXIT_CRITICAL(&s_mux);
}

static void set_up(bool up) {
    portENTER_CRITICAL(&s_mux);
    s_stats.up = up;
    portEXIT_CRITICAL(&s_mux);
    if (!up) {
        haltz_io_keys_t none = {0};
        set_keys(&none); /* no stuck keys while the keyboard is away */
    }
}

/* A good frame from the keyboard (any good frame keeps the link alive). */
static void apply(const haltz_link_rate_t *r) {
    haltz_esp_uart_apply(&s_uart, r);
    printf("kb: link rate %s, %" PRIu32 " bit/s\n",
           r->mode == HALTZ_LINK_FAST ? "FAST" : r->mode == HALTZ_LINK_SLOW ? "SLOW" : "VISIBLE",
           r->bits_per_s);
}

static void send_link_rate(const haltz_link_rate_t *r) {
    uint8_t p[HALTZ_MSG_LINK_RATE_LEN];
    haltz_link_rate_pack(r, p, sizeof p);
    send_frame(HALTZ_MSG_LINK_RATE, p, sizeof p);
}

/* Link up: follow the wanted rate; while slowed, keep the link alive. */
static void rate_poll(int64_t now) {
    static int64_t next;
    if (now >= next) {
        next = now + RATE_EVERY_MS;
        portENTER_CRITICAL(&s_mux);
        haltz_link_rate_t want = s_want;
        portEXIT_CRITICAL(&s_mux);
        if (haltz_lr_request(&s_lr, &want, (uint32_t)now)) {
            send_link_rate(&s_lr.want);
            return;
        }
    }
    if (s_lr.now.mode != HALTZ_LINK_FAST && !s_lr.pending) {
        uint32_t fb = haltz_link_fallback_ms(s_lr.now.mode, s_lr.now.bits_per_s,
                                             HALTZ_LINK_LONGEST_UART, false);
        if (now - s_last_tx >= fb / HALTZ_LINK_KEEPALIVE_DIV && haltz_esp_uart_tx_idle(&s_uart)) {
            send_link_rate(&s_lr.now); /* keepalive: the keyboard ACKs */
        }
    }
}

static void handle_frame(const haltz_frame_t *f, int64_t *last_hello_sent) {
    s_stats.frames++;
    haltz_lr_good_frame(&s_lr, (uint32_t)now_ms());
    switch (f->type) {
    case HALTZ_MSG_ACK: {
        haltz_ack_t a;
        if (haltz_ack_unpack(&a, f->payload, f->len) == HALTZ_OK &&
            a.type == HALTZ_MSG_LINK_RATE && haltz_lr_acked(&s_lr, (uint32_t)now_ms())) {
            haltz_esp_uart_tx_done(&s_uart, 2000);
            apply(&s_lr.now);
        }
        break;
    }
    case HALTZ_MSG_HELLO: {
        haltz_hello_t h;
        if (haltz_hello_unpack(&h, f->payload, f->len) != HALTZ_OK || h.board_id != HALTZ_BOARD_KBD) {
            break;
        }
        if (s_state == KB_HANDSHAKE || s_state == KB_MISSING) {
            char git[9];
            haltz_git_hash_format(h.git_hash, git);
            printf("kb: keyboard up: protocol v%u, git %s%s\n", h.proto_version, git,
                   h.proto_version != HALTZ_PROTO_VERSION ? "  (PROTOCOL VERSION DIFFERS!)" : "");
            s_state = KB_UP;
            s_tries = 0;
            s_stats.link_ups++;
            set_up(true);
        } else if (now_ms() - *last_hello_sent > HELLO_AGAIN_MS) {
            *last_hello_sent = now_ms(); /* it rebooted: it wants to hear us */
            send_hello();
        }
        break;
    }
    case HALTZ_MSG_KB_KEYS: {
        haltz_io_keys_t k;
        if (haltz_io_keys_unpack(&k, f->payload, f->len) == HALTZ_OK) {
            if (s_state == KB_UP) {
                set_keys(&k);
            }
        } else {
            s_stats.bad_frames++;
        }
        break;
    }
    case HALTZ_MSG_KB_STATUS: {
        haltz_kb_status_t st;
        if (haltz_kb_status_unpack(&st, f->payload, f->len) == HALTZ_OK) {
            portENTER_CRITICAL(&s_mux);
            s_stats.status = st;
            s_stats.have_status = true;
            portEXIT_CRITICAL(&s_mux);
        }
        break;
    }
    case HALTZ_MSG_SPEED: {
        haltz_speed_t sp;
        if (haltz_speed_unpack(&sp, f->payload, f->len) == HALTZ_OK) {
            bool news = !s_stats.have_speed || sp.interval_ms != s_stats.speed.interval_ms;
            portENTER_CRITICAL(&s_mux);
            s_stats.speed = sp;
            s_stats.have_speed = true;
            portEXIT_CRITICAL(&s_mux);
            if (news) {
                printf("kb: scan knob %u: %u ms per column step\n", sp.knob,
                       (unsigned)sp.interval_ms);
            }
        }
        break;
    }
    default:
        s_stats.bad_frames++;
        break;
    }
}

static void do_reset(void) {
    set_up(false);
    gpio_set_level(PIN_KBD_RESET, 0);
    if (s_lr.now.mode != HALTZ_LINK_FAST) {
        haltz_link_rate_t fast = {HALTZ_LINK_FAST, HALTZ_KBD_BAUD};
        apply(&fast); /* the keyboard boots at FAST */
    }
    haltz_lr_init(&s_lr, HALTZ_KBD_BAUD, HALTZ_LINK_LONGEST_UART, false, (uint32_t)now_ms());
    vTaskDelay(pdMS_TO_TICKS(HALTZ_KBD_RESET_MS));
    gpio_set_level(PIN_KBD_RESET, 1);
    uart_flush_input(UART_NUM);
    haltz_decoder_init(&s_dec);
    s_stats.resets++;
    s_tries++;
    s_state = KB_HANDSHAKE;
}

static void kb_task(void *arg) {
    (void)arg;
    uint8_t buf[64];
    int64_t last_rx = 0, state_since = now_ms(), next_hello = 0, last_hello_sent = 0;
    bool partial = false;
    for (;;) {
        int n = (int)haltz_esp_uart_read_wait(&s_uart, buf, sizeof buf, pdMS_TO_TICKS(5));
        int64_t now = now_ms();
        if (n > 0) {
            last_rx = now;
            partial = true;
            for (int i = 0; i < n; i++) {
                for (haltz_dec_result_t r = haltz_decoder_feed(&s_dec, buf[i]);
                     r != HALTZ_DEC_NEED_MORE; r = haltz_decoder_poll(&s_dec)) {
                    if (r == HALTZ_DEC_FRAME) {
                        kb_state_t before = s_state;
                        handle_frame(haltz_decoder_frame(&s_dec), &last_hello_sent);
                        if (s_state != before) {
                            state_since = now;
                        }
                    } else {
                        s_stats.bad_frames++;
                    }
                }
            }
        } else if (partial &&
                   now - last_rx >= haltz_esp_uart_flush_ms(&s_uart, HALTZ_KBD_IDLE_FLUSH_MS)) {
            partial = false;
            haltz_decoder_flush(&s_dec); /* half a frame: give up on it */
            while (haltz_decoder_poll(&s_dec) != HALTZ_DEC_NEED_MORE) {
            }
        }

        switch (s_state) {
        case KB_RESET:
            do_reset();
            state_since = next_hello = now_ms();
            break;
        case KB_HANDSHAKE:
        case KB_MISSING:
            if (s_state == KB_MISSING && now - state_since >= MISSING_RETRY_MS) {
                s_tries = 0;
                s_state = KB_RESET;
                break;
            }
            if (now >= next_hello) {
                next_hello = now + HALTZ_KBD_HELLO_EVERY_MS;
                last_hello_sent = now;
                send_hello();
            }
            if (s_state == KB_HANDSHAKE && now - state_since >= HELLO_TIMEOUT_MS) {
                if (s_tries >= HELLO_TRIES) {
                    if (s_stats.resets == HELLO_TRIES) {
                        printf("kb: no keyboard (Pico #2 on UART1?); trying every %d s\n",
                               MISSING_RETRY_MS / 1000);
                    }
                    s_state = KB_MISSING;
                    state_since = now;
                } else {
                    s_state = KB_RESET;
                }
            }
            break;
        case KB_UP:
            if (s_lr.now.mode == HALTZ_LINK_FAST && now - last_rx > HALTZ_KBD_DEAD_MS) {
                printf("kb: nothing from the keyboard for %d ms, resetting it\n",
                       HALTZ_KBD_DEAD_MS);
                s_tries = 0;
                s_state = KB_RESET;
                break;
            }
            if (haltz_lr_fallback(&s_lr, (uint32_t)now)) {
                printf("kb: nothing at the slowed bus rate, back to FAST\n");
                apply(&s_lr.now);
                s_tries = 0;
                s_state = KB_RESET; /* the keyboard went back to FAST by itself too */
                break;
            }
            rate_poll(now);
            break;
        }
    }
}

esp_err_t kb_link_start(void) {
    gpio_config_t rst = {.pin_bit_mask = 1ull << PIN_KBD_RESET, .mode = GPIO_MODE_OUTPUT_OD};
    esp_err_t err = gpio_config(&rst);
    if (err == ESP_OK) {
        gpio_set_level(PIN_KBD_RESET, 1); /* released: the Pico's own pull-up holds RUN high */
    }
    uart_config_t cfg = {.baud_rate = HALTZ_KBD_BAUD,
                         .data_bits = UART_DATA_8_BITS,
                         .parity = UART_PARITY_DISABLE,
                         .stop_bits = UART_STOP_BITS_1,
                         .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
                         .source_clk = UART_SCLK_DEFAULT};
    if (err == ESP_OK) {
        err = uart_driver_install(UART_NUM, UART_RX_BUF, 0, 0, NULL, 0);
    }
    if (err == ESP_OK) {
        err = uart_param_config(UART_NUM, &cfg);
    }
    if (err == ESP_OK) {
        err = uart_set_pin(UART_NUM, PIN_KBD_UART_TX, PIN_KBD_UART_RX, UART_PIN_NO_CHANGE,
                           UART_PIN_NO_CHANGE);
    }
    if (err != ESP_OK) {
        printf("kb: UART1 did not start: %s\n", esp_err_to_name(err));
        return err;
    }
    gpio_pullup_en(PIN_KBD_UART_RX);
    haltz_esp_uart_init(&s_uart, UART_NUM, PIN_KBD_UART_TX, PIN_KBD_UART_RX, HALTZ_KBD_BAUD);
    haltz_lr_init(&s_lr, HALTZ_KBD_BAUD, HALTZ_LINK_LONGEST_UART, false, (uint32_t)now_ms());
    haltz_decoder_init(&s_dec);
    if (xTaskCreatePinnedToCore(kb_task, "kb_link", TASK_STACK, NULL, TASK_PRIO, NULL,
                                TASK_CORE) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    printf("kb: keyboard link on UART1 at %d baud (TX GPIO%d, RX GPIO%d, reset GPIO%d)\n",
           HALTZ_KBD_BAUD, PIN_KBD_UART_TX, PIN_KBD_UART_RX, PIN_KBD_RESET);
    return ESP_OK;
}

bool kb_link_take_keys(haltz_io_keys_t *out) {
    portENTER_CRITICAL(&s_mux);
    bool changed = s_keys_changed;
    if (changed) {
        *out = s_keys;
        s_keys_changed = false;
    }
    portEXIT_CRITICAL(&s_mux);
    return changed;
}

bool kb_link_up(void) {
    return s_stats.up;
}

void kb_link_set_rate(const haltz_link_rate_t *r) {
    haltz_link_rate_t w = *r;
    if (w.mode == HALTZ_LINK_FAST) {
        w.bits_per_s = HALTZ_KBD_BAUD;
    }
    portENTER_CRITICAL(&s_mux);
    s_want = w;
    portEXIT_CRITICAL(&s_mux);
}

void kb_link_get_stats(kb_link_stats_t *out) {
    portENTER_CRITICAL(&s_mux);
    *out = s_stats;
    portEXIT_CRITICAL(&s_mux);
}

#else /* the original build, and HZI+ with the Bluetooth keyboard: no keyboard link */

esp_err_t kb_link_start(void) {
    return ESP_OK;
}

bool kb_link_take_keys(haltz_io_keys_t *out) {
    (void)out;
    return false;
}

bool kb_link_up(void) {
    return false;
}

void kb_link_set_rate(const haltz_link_rate_t *r) {
    (void)r;
}

void kb_link_get_stats(kb_link_stats_t *out) {
    memset(out, 0, sizeof *out);
}

#endif
