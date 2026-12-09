/*
 * HALTZ I/O: the I/O module's LEDs in HZI+ (io_leds.h).
 */
#include "io_leds.h"

#include <stdbool.h>

#include "board_pins.h"

#if HALTZ_PLUS

#include "driver/gpio.h"
#include "esp_rom_sys.h"

static uint8_t s_shown[HALTZ_LEDS_IO_CHIPS];
static bool s_valid, s_started;

static void shift_out(const uint8_t chips[HALTZ_LEDS_IO_CHIPS]) {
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
    for (int i = 0; i < HALTZ_LEDS_IO_CHIPS; i++) {
        s_shown[i] = chips[i];
    }
    s_valid = true;
}

void io_leds_init(void) {
    gpio_config_t out = {.pin_bit_mask = (1ull << PIN_LEDS_SER) | (1ull << PIN_LEDS_SRCLK) |
                                         (1ull << PIN_LEDS_RCLK),
                         .mode = GPIO_MODE_OUTPUT};
    if (gpio_config(&out) != ESP_OK) {
        return;
    }
    s_started = true;
    shift_out((const uint8_t[HALTZ_LEDS_IO_CHIPS]){0}); /* 595s power up with any value */
}

void io_leds_show(const uint8_t chips[HALTZ_LEDS_IO_CHIPS]) {
    if (s_started && (!s_valid || chips[0] != s_shown[0] || chips[1] != s_shown[1])) {
        shift_out(chips);
    }
}

#else /* the original build: no module LEDs */

void io_leds_init(void) {
}

void io_leds_show(const uint8_t chips[HALTZ_LEDS_IO_CHIPS]) {
    (void)chips;
}

#endif
