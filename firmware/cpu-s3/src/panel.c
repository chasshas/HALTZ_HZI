/*
 * HALTZ CPU: the HZI+ front panel (panel.h). Knobs on ADC1 (GPIO1, GPIO2), averaged and
 * filtered like the I/O board's knob, reported with a little hysteresis so they don't jitter.
 * The 24 LEDs (PC and opcode) are three 74HC595s on GPIO4-6 (haltz/leds_plus.h). The "waiting
 * for the GPU" LED is on GPIO7.
 */
#include "panel.h"

#include <stdio.h>
#include <stdlib.h>

#include "board_pins.h"
#include "haltz/leds_plus.h"
#include "plus_config.h"

#if HALTZ_PLUS

#include "driver/gpio.h"
#include "driver/rmt_encoder.h"
#include "driver/rmt_tx.h"
#include "esp_adc/adc_oneshot.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define SAMPLE_MS      10
#define KNOB_SAMPLES   8
#define KNOB_LO        80   /* raw ADC at the ends (the S3 ADC is flat near 0 and 4095) */
#define KNOB_HI        4000
#define KNOB_HYST      2
#define STEP_DEBOUNCE  3 /* samples (30 ms) */


static adc_oneshot_unit_handle_t s_adc;
static adc_channel_t s_ch[2];
static int s_filt16[2];
static volatile uint8_t s_knob[2] = {255, 255};
static volatile uint32_t s_step_presses;
static uint32_t s_step_taken;
static uint8_t s_leds_shown[HALTZ_LEDS_CPU_CHIPS];
static bool s_started;
static int s_gpu_waiters; /* panel_gpu_wait(): tasks waiting for the GPU */
static portMUX_TYPE s_wait_mux = portMUX_INITIALIZER_UNLOCKED;

/* RUN/HALT LED: the DevKit's WS2812 driven by RMT (10 MHz ticks), GRB, MSB first. */
#define RGB_RES_HZ 10000000
static rmt_channel_handle_t s_rgb_ch;
static rmt_encoder_handle_t s_rgb_enc;
static volatile panel_run_t s_run_state = PANEL_RUN_OFF;

static esp_err_t rgb_init(void) {
    rmt_tx_channel_config_t ch = {.gpio_num = PIN_RGB_LED,
                                  .clk_src = RMT_CLK_SRC_DEFAULT,
                                  .resolution_hz = RGB_RES_HZ,
                                  .mem_block_symbols = 48,
                                  .trans_queue_depth = 2};
    esp_err_t err = rmt_new_tx_channel(&ch, &s_rgb_ch);
    rmt_bytes_encoder_config_t enc = {
        .bit0 = {.level0 = 1, .duration0 = 3, .level1 = 0, .duration1 = 9}, /* 0.3 / 0.9 us */
        .bit1 = {.level0 = 1, .duration0 = 9, .level1 = 0, .duration1 = 3}, /* 0.9 / 0.3 us */
        .flags.msb_first = 1};
    if (err == ESP_OK) {
        err = rmt_new_bytes_encoder(&enc, &s_rgb_enc);
    }
    if (err == ESP_OK) {
        err = rmt_enable(s_rgb_ch);
    }
    return err;
}

void panel_run_led(panel_run_t state) {
    if (!s_started || s_rgb_ch == NULL || state == s_run_state) {
        return;
    }
    s_run_state = state;
    /* G, R, B; kept dim: the DevKit's LED is bright and right next to the visitors */
    static const uint8_t k_grb[4][3] = {{0, 0, 12}, {40, 0, 0}, {0, 40, 0}, {0, 0, 0}};
    rmt_transmit_config_t tx = {.loop_count = 0};
    rmt_transmit(s_rgb_ch, s_rgb_enc, k_grb[state], 3, &tx);
}

/* 24 bits into the 595 chain, then the latch: the LEDs change all at once. A few us. */
static void shift_out(const uint8_t chips[HALTZ_LEDS_CPU_CHIPS]) {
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
    for (int i = 0; i < HALTZ_LEDS_CPU_CHIPS; i++) {
        s_leds_shown[i] = chips[i];
    }
}

static int read_avg(adc_channel_t ch) {
    int sum = 0;
    for (int i = 0; i < KNOB_SAMPLES; i++) {
        int raw = 0;
        adc_oneshot_read(s_adc, ch, &raw);
        sum += raw;
    }
    return sum / KNOB_SAMPLES;
}

static void sample_knob(int i) {
    int raw = read_avg(s_ch[i]);
    s_filt16[i] += raw - s_filt16[i] / 16; /* IIR, x16 */
    int k = (s_filt16[i] / 16 - KNOB_LO) * 255 / (KNOB_HI - KNOB_LO);
    k = k < 0 ? 0 : (k > 255 ? 255 : k);
    if (abs(k - s_knob[i]) >= KNOB_HYST || ((k == 0 || k == 255) && k != s_knob[i])) {
        s_knob[i] = (uint8_t)k;
    }
}

static void panel_task(void *arg) {
    (void)arg;
    int stable = 1, last = 1, same = 0;
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(SAMPLE_MS));
        sample_knob(0);
        sample_knob(1);
        int level = gpio_get_level(PIN_PANEL_STEP);
        same = level == last ? same + 1 : 0;
        last = level;
        if (same >= STEP_DEBOUNCE && level != stable) {
            stable = level;
            if (level == 0) {
                s_step_presses++;
            }
        }
    }
}

esp_err_t panel_start(void) {
    if (s_started) {
        return ESP_ERR_INVALID_STATE;
    }
    uint64_t mask = (1ull << PIN_PANEL_SER) | (1ull << PIN_PANEL_SRCLK) | (1ull << PIN_PANEL_RCLK) |
                    (1ull << PIN_PANEL_GPU_WAIT);
    gpio_config_t out = {.pin_bit_mask = mask, .mode = GPIO_MODE_OUTPUT};
    esp_err_t err = gpio_config(&out);
    gpio_config_t in = {.pin_bit_mask = 1ull << PIN_PANEL_STEP,
                        .mode = GPIO_MODE_INPUT,
                        .pull_up_en = GPIO_PULLUP_ENABLE};
    if (err == ESP_OK) {
        err = gpio_config(&in);
    }
    adc_oneshot_unit_init_cfg_t ucfg = {.unit_id = ADC_UNIT_1};
    if (err == ESP_OK) {
        err = adc_oneshot_new_unit(&ucfg, &s_adc);
    }
    const int pins[2] = {PIN_PANEL_CPU_KNOB, PIN_PANEL_BUS_KNOB};
    adc_oneshot_chan_cfg_t ccfg = {.atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12};
    for (int i = 0; i < 2 && err == ESP_OK; i++) {
        adc_unit_t unit;
        err = adc_oneshot_io_to_channel(pins[i], &unit, &s_ch[i]);
        if (err == ESP_OK) {
            err = adc_oneshot_config_channel(s_adc, s_ch[i], &ccfg);
        }
    }
    if (err != ESP_OK) {
        printf("panel: not started: %s (knobs read full speed)\n", esp_err_to_name(err));
        return err;
    }
    portENTER_CRITICAL(&s_wait_mux);
    s_started = true;
    gpio_set_level(PIN_PANEL_GPU_WAIT, s_gpu_waiters > 0);
    portEXIT_CRITICAL(&s_wait_mux);
    shift_out((const uint8_t[HALTZ_LEDS_CPU_CHIPS]){0}); /* the 595s power up with any value */
    for (int i = 0; i < 2; i++) { /* start the filters at the knobs' positions */
        s_filt16[i] = read_avg(s_ch[i]) * 16;
        int k = (s_filt16[i] / 16 - KNOB_LO) * 255 / (KNOB_HI - KNOB_LO);
        s_knob[i] = (uint8_t)(k < 0 ? 0 : (k > 255 ? 255 : k));
    }
    if (xTaskCreatePinnedToCore(panel_task, "panel", 3072, NULL, 3, NULL, 0) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    if (rgb_init() != ESP_OK) {
        printf("panel: no RUN/HALT LED on GPIO%d\n", PIN_RGB_LED);
        s_rgb_ch = NULL;
    } else {
        panel_run_led(PANEL_RUN_IDLE);
    }
    printf("panel: CPU knob %u, bus knob %u\n", s_knob[0], s_knob[1]);
    return ESP_OK;
}

uint8_t panel_cpu_knob(void) {
    return s_knob[0];
}

uint8_t panel_bus_knob(void) {
    return s_knob[1];
}

bool panel_step_take(void) {
    uint32_t n = s_step_presses;
    if (n != s_step_taken) {
        s_step_taken++; /* one press per call */
        return true;
    }
    return false;
}

void panel_show(uint16_t pc, uint8_t op) {
    if (!s_started) {
        return;
    }
    const uint8_t chips[HALTZ_LEDS_CPU_CHIPS] = {[HALTZ_LEDS_CPU_PC_LO] = (uint8_t)pc,
                                                 [HALTZ_LEDS_CPU_PC_HI] = (uint8_t)(pc >> 8),
                                                 [HALTZ_LEDS_CPU_OP] = op};
    if (chips[0] != s_leds_shown[0] || chips[1] != s_leds_shown[1] ||
        chips[2] != s_leds_shown[2]) {
        shift_out(chips);
    }
}

void panel_gpu_wait(bool waiting) {
    /* The count and the pin change together, so two tasks crossing can't leave it wrong. */
    portENTER_CRITICAL(&s_wait_mux);
    s_gpu_waiters += waiting ? 1 : -1;
    if (s_gpu_waiters < 0) {
        s_gpu_waiters = 0;
    }
    if (s_started) {
        gpio_set_level(PIN_PANEL_GPU_WAIT, s_gpu_waiters > 0);
    }
    portEXIT_CRITICAL(&s_wait_mux);
}

#else /* the original HALTZ build: no panel; the RC522 has these pins */

esp_err_t panel_start(void) {
    return ESP_OK;
}

uint8_t panel_cpu_knob(void) {
    return 255;
}

uint8_t panel_bus_knob(void) {
    return 255;
}

bool panel_step_take(void) {
    return false;
}

void panel_show(uint16_t pc, uint8_t op) {
    (void)pc;
    (void)op;
}

void panel_run_led(panel_run_t state) {
    (void)state;
}

void panel_gpu_wait(bool waiting) {
    (void)waiting;
}

#endif
