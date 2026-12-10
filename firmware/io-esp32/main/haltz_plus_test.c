/*
 * HALTZ I/O (ESP32 DevKit V1) - the HZI+ all-in-one wiring test, I/O side (PlatformIO env
 * "esp32dev_plustest", -DHALTZ_PLUS_TEST). Not the real I/O firmware: Bluetooth is not started.
 *
 * This is a test agent. The S3's test firmware (env cpu_plustest) is the conductor: it sends
 * request frames over the UART link (haltz/plustest.h) and this side lights the LEDs, reads
 * the stick and knobs, sounds the buzzers and blinks its TX wire as asked. The whole report is
 * printed by the S3; this console only shows what the agent itself is doing.
 *
 * Until the first request arrives (no S3 yet, or only this board is powered) it runs alone:
 * the 16 LEDs of the two 595s walk, so the strip can be checked without the S3.
 *
 * Parts: UART2 link (GPIO16/17), 595 chain (GPIO14/22/23), stick (GPIO34/35, button GPIO32),
 * knobs (GPIO36, GPIO39), buzzers (GPIO25/26), spare button GPIO33.
 */
#ifdef HALTZ_PLUS_TEST

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/uart.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "board_pins.h"
#include "haltz/board_ids.h"
#include "haltz/leds_plus.h"
#include "haltz/plustest.h"

#define CPU_UART_NUM UART_NUM_2
#define CPU_BAUD     115200
#define IO_BANNER    "HALTZ-IO-PLUSTEST"

static int64_t now_ms(void) {
    return esp_timer_get_time() / 1000;
}

/* ---- 595 chain ---- */

static void leds_init(void) {
    gpio_config_t out = {.pin_bit_mask = (1ull << PIN_LEDS_SER) | (1ull << PIN_LEDS_SRCLK) |
                                         (1ull << PIN_LEDS_RCLK),
                         .mode = GPIO_MODE_OUTPUT};
    gpio_config(&out);
}

static void leds_show(const uint8_t chips[HALTZ_LEDS_IO_CHIPS]) {
    uint8_t order[HALTZ_LEDS_IO_CHIPS];
    haltz_leds_shift_order(chips, HALTZ_LEDS_IO_CHIPS, order);
    for (int b = 0; b < HALTZ_LEDS_IO_CHIPS; b++) {
        for (int i = 7; i >= 0; i--) {
            gpio_set_level(PIN_LEDS_SER, (order[b] >> i) & 1u);
            esp_rom_delay_us(1);
            gpio_set_level(PIN_LEDS_SRCLK, 1);
            esp_rom_delay_us(1);
            gpio_set_level(PIN_LEDS_SRCLK, 0);
        }
    }
    gpio_set_level(PIN_LEDS_RCLK, 1);
    esp_rom_delay_us(1);
    gpio_set_level(PIN_LEDS_RCLK, 0);
}

/* ---- analog inputs ---- */

static adc_oneshot_unit_handle_t s_adc;
static adc_channel_t s_ch[HALTZ_PT_IO_AN_COUNT];
static const int k_an_pins[HALTZ_PT_IO_AN_COUNT] = {PIN_STICK_VRX, PIN_STICK_VRY, PIN_KNOB,
                                                    PIN_SPEED_KNOB};

static void analog_init(void) {
    adc_oneshot_unit_init_cfg_t ucfg = {.unit_id = ADC_UNIT_1};
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&ucfg, &s_adc));
    adc_oneshot_chan_cfg_t ccfg = {.atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12};
    for (int i = 0; i < HALTZ_PT_IO_AN_COUNT; i++) {
        adc_unit_t unit;
        ESP_ERROR_CHECK(adc_oneshot_io_to_channel(k_an_pins[i], &unit, &s_ch[i]));
        ESP_ERROR_CHECK(adc_oneshot_config_channel(s_adc, s_ch[i], &ccfg));
    }
}

/* Average of 16 readings and the burst's max - min (an open input jumps about). */
static void analog_read(int i, uint16_t *raw, uint16_t *spread) {
    int sum = 0, lo = 4095, hi = 0;
    for (int n = 0; n < 16; n++) {
        int v = 0;
        adc_oneshot_read(s_adc, s_ch[i], &v);
        sum += v;
        lo = v < lo ? v : lo;
        hi = v > hi ? v : hi;
    }
    *raw = (uint16_t)(sum / 16);
    *spread = (uint16_t)(hi - lo);
}

/* ---- buzzers ---- */

typedef struct {
    gpio_num_t pin;
    ledc_timer_t timer;
    ledc_channel_t ch;
    bool playing;
} voice_t;

static voice_t s_voice[2] = {{PIN_BUZZER_A, LEDC_TIMER_0, LEDC_CHANNEL_0, false},
                             {PIN_BUZZER_B, LEDC_TIMER_1, LEDC_CHANNEL_1, false}};

static void voice_set(int v, uint32_t hz) {
    voice_t *s = &s_voice[v];
    if (hz == 0) {
        if (s->playing) {
            ledc_stop(LEDC_LOW_SPEED_MODE, s->ch, 0);
            s->playing = false;
        }
        /* Silent = released: input, no pull (wiring-v1.md). */
        gpio_set_direction(s->pin, GPIO_MODE_INPUT);
        gpio_set_pull_mode(s->pin, GPIO_FLOATING);
        return;
    }
    ledc_timer_config_t tc = {.speed_mode = LEDC_LOW_SPEED_MODE,
                              .duty_resolution = LEDC_TIMER_10_BIT,
                              .timer_num = s->timer,
                              .freq_hz = hz,
                              .clk_cfg = LEDC_AUTO_CLK};
    ledc_timer_config(&tc);
    ledc_channel_config_t cc = {.gpio_num = s->pin,
                                .speed_mode = LEDC_LOW_SPEED_MODE,
                                .channel = s->ch,
                                .timer_sel = s->timer,
                                .duty = 512,
                                .hpoint = 0};
    ledc_channel_config(&cc);
    s->playing = true;
}

/* ---- the link ---- */

static void link_init(void) {
    uart_config_t cfg = {.baud_rate = CPU_BAUD,
                         .data_bits = UART_DATA_8_BITS,
                         .parity = UART_PARITY_DISABLE,
                         .stop_bits = UART_STOP_BITS_1,
                         .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
                         .source_clk = UART_SCLK_DEFAULT};
    ESP_ERROR_CHECK(uart_driver_install(CPU_UART_NUM, 1024, 1024, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(CPU_UART_NUM, &cfg));
    ESP_ERROR_CHECK(uart_set_pin(CPU_UART_NUM, PIN_CPU_UART_TX, PIN_CPU_UART_RX,
                                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    gpio_pullup_en(PIN_CPU_UART_RX); /* open RX idles high instead of picking up noise */
}

static void reply(uint8_t cmd, const uint8_t *data, size_t n) {
    uint8_t out[HALTZ_PT_MAX_PAYLOAD + 4];
    size_t len = haltz_pt_frame_encode(HALTZ_PT_SOF_REP, cmd, data, n, out);
    if (len > 0) {
        uart_write_bytes(CPU_UART_NUM, out, len);
    }
}

/* Blink TX2 by hand so its link-bar LED shows (circuit A: lit = HIGH), then give it back to
 * the UART. The S3 reads the junk this makes as noise and flushes it. */
static void blink_tx(uint8_t count, uint32_t half_ms) {
    uart_wait_tx_done(CPU_UART_NUM, pdMS_TO_TICKS(100));
    gpio_reset_pin(PIN_CPU_UART_TX);
    gpio_set_direction(PIN_CPU_UART_TX, GPIO_MODE_OUTPUT);
    for (uint8_t i = 0; i < count; i++) {
        gpio_set_level(PIN_CPU_UART_TX, 0);
        vTaskDelay(pdMS_TO_TICKS(half_ms));
        gpio_set_level(PIN_CPU_UART_TX, 1);
        vTaskDelay(pdMS_TO_TICKS(half_ms));
    }
    uart_set_pin(CPU_UART_NUM, PIN_CPU_UART_TX, PIN_CPU_UART_RX, UART_PIN_NO_CHANGE,
                 UART_PIN_NO_CHANGE);
}

static uint8_t info_flags(void) {
    uint8_t f = 0;
    if (STICK_INVERT_X) {
        f |= HALTZ_PT_FLAG_STICK_INV_X;
    }
    if (STICK_INVERT_Y) {
        f |= HALTZ_PT_FLAG_STICK_INV_Y;
    }
    if (STICK_SWAP_XY) {
        f |= HALTZ_PT_FLAG_STICK_SWAP;
    }
    return f;
}

static void handle(const haltz_pt_parser_t *p) {
    uint8_t r[HALTZ_PT_MAX_PAYLOAD];
    size_t n = 0;
    switch (p->cmd) {
    case HALTZ_PT_ECHO:
        for (size_t i = 0; i < p->len; i++) {
            r[i] = (uint8_t)~p->payload[i];
        }
        reply(p->cmd, r, p->len);
        return;
    case HALTZ_PT_INFO:
        r[n++] = HALTZ_BOARD_IO;
        r[n++] = HALTZ_PT_VERSION;
        r[n++] = HALTZ_LEDS_IO_CHIPS;
        r[n++] = HALTZ_PT_IO_AN_COUNT;
        r[n++] = info_flags();
        break;
    case HALTZ_PT_LEDS: {
        uint8_t chips[HALTZ_LEDS_IO_CHIPS] = {0};
        for (size_t i = 0; i < p->len && i < HALTZ_LEDS_IO_CHIPS; i++) {
            chips[i] = p->payload[i];
        }
        leds_show(chips);
        r[n++] = (uint8_t)p->len;
        break;
    }
    case HALTZ_PT_ANALOG:
        if (p->len >= 1 && p->payload[0] < HALTZ_PT_IO_AN_COUNT) {
            uint16_t raw, spread;
            analog_read(p->payload[0], &raw, &spread);
            r[n++] = p->payload[0];
            r[n++] = (uint8_t)raw;
            r[n++] = (uint8_t)(raw >> 8);
            r[n++] = (uint8_t)spread;
            r[n++] = (uint8_t)(spread >> 8);
        } else {
            r[n++] = 0xFF; /* no such channel */
        }
        break;
    case HALTZ_PT_INPUTS:
        r[n++] = (uint8_t)((gpio_get_level(PIN_STICK_SW) ? 0 : HALTZ_PT_IN_STICK_BTN) |
                           (gpio_get_level(PIN_SPARE_BUTTON) ? 0 : HALTZ_PT_IN_SPARE_BTN));
        break;
    case HALTZ_PT_BEEP:
        if (p->len >= 3 && p->payload[0] < 2) {
            voice_set(p->payload[0], (uint32_t)(p->payload[1] | (p->payload[2] << 8)));
            r[n++] = p->payload[0];
        } else {
            r[n++] = 0xFF;
        }
        break;
    case HALTZ_PT_WIRE:
        if (p->len >= 3 && p->payload[0] == HALTZ_PT_IO_WIRE_TX2) {
            blink_tx(p->payload[1], (uint32_t)p->payload[2] * 10u);
            r[n++] = p->payload[0];
        } else {
            r[n++] = 0xFF;
        }
        break;
    default:
        return; /* unknown: no reply, the S3 times out and says so */
    }
    reply(p->cmd, r, n);
}

void haltz_io_plus_test(void) {
    printf("\n==========================================\n");
    printf(" HALTZ I/O - HZI+ WIRING TEST AGENT (v%d)\n", HALTZ_PT_VERSION);
    printf(" Bluetooth is off in this build. Start the S3's cpu_plustest: it runs the tests\n");
    printf(" and prints the report. Alone, this board walks its 16 LEDs.\n");
    printf("==========================================\n");

    voice_set(0, 0); /* buzzers released first: silent, whatever transistor the module has */
    voice_set(1, 0);
    gpio_reset_pin(PIN_STICK_SW);
    gpio_set_direction(PIN_STICK_SW, GPIO_MODE_INPUT);
    gpio_set_pull_mode(PIN_STICK_SW, GPIO_PULLUP_ONLY);
    gpio_reset_pin(PIN_SPARE_BUTTON);
    gpio_set_direction(PIN_SPARE_BUTTON, GPIO_MODE_INPUT);
    gpio_set_pull_mode(PIN_SPARE_BUTTON, GPIO_PULLUP_ONLY);
    analog_init();
    leds_init();
    link_init();

    /* First thing on the link: the S3 waits for it right after it released EN. */
    const char banner[] = IO_BANNER "\r\n";
    uart_write_bytes(CPU_UART_NUM, banner, sizeof(banner) - 1);

    haltz_pt_parser_t parser;
    haltz_pt_parser_init(&parser, HALTZ_PT_SOF_REQ);
    uint32_t frames = 0, last_frames = 0, last_bad = 0;
    int64_t last_walk = 0, last_report = now_ms();
    unsigned walk = 0;
    while (true) {
        uint8_t buf[64];
        int n = uart_read_bytes(CPU_UART_NUM, buf, sizeof(buf), pdMS_TO_TICKS(10));
        for (int i = 0; i < n; i++) {
            if (haltz_pt_parser_feed(&parser, buf[i])) {
                frames++;
                handle(&parser);
            }
        }
        if (frames == 0 && now_ms() - last_walk >= 150) { /* alone: the walking light */
            last_walk = now_ms();
            uint8_t chips[HALTZ_LEDS_IO_CHIPS];
            haltz_pt_walk(chips, HALTZ_LEDS_IO_CHIPS, walk);
            walk = (walk + 1) % (HALTZ_LEDS_IO_CHIPS * 8 + 4);
            leds_show(chips);
        }
        if (now_ms() - last_report >= 2000) {
            last_report = now_ms();
            if (frames != last_frames || parser.bad != last_bad) {
                printf("link: %lu requests answered, %lu bad frames\n", (unsigned long)frames,
                       (unsigned long)parser.bad);
                last_frames = frames;
                last_bad = parser.bad;
            }
        }
    }
}

#endif /* HALTZ_PLUS_TEST */
