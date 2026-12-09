/*
 * HALTZ CPU: the HZI+ front panel (panel.h). Knobs on ADC1 (GPIO1, GPIO2), averaged and
 * filtered like the I/O board's knob, reported with a little hysteresis so they don't jitter.
 * The 24 LEDs (PC and opcode) are three 74HC595s on GPIO4-6 (haltz/leds_plus.h).
 */
#include "panel.h"

#include <stdio.h>
#include <stdlib.h>

#include "board_pins.h"
#include "haltz/leds_plus.h"
#include "plus_config.h"

#if HALTZ_PLUS

#include "driver/gpio.h"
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
    uint64_t mask = (1ull << PIN_PANEL_SER) | (1ull << PIN_PANEL_SRCLK) | (1ull << PIN_PANEL_RCLK);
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
    s_started = true;
    shift_out((const uint8_t[HALTZ_LEDS_CPU_CHIPS]){0}); /* the 595s power up with any value */
    for (int i = 0; i < 2; i++) { /* start the filters at the knobs' positions */
        s_filt16[i] = read_avg(s_ch[i]) * 16;
        int k = (s_filt16[i] / 16 - KNOB_LO) * 255 / (KNOB_HI - KNOB_LO);
        s_knob[i] = (uint8_t)(k < 0 ? 0 : (k > 255 ? 255 : k));
    }
    if (xTaskCreatePinnedToCore(panel_task, "panel", 3072, NULL, 3, NULL, 0) != pdPASS) {
        return ESP_ERR_NO_MEM;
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

#endif
