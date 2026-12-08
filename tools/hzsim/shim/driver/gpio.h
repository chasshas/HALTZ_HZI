/* hzsim: GPIO input only. gpio_get_level() asks the simulator (BOOT button = a PC key). */
#ifndef HZSIM_DRIVER_GPIO_H
#define HZSIM_DRIVER_GPIO_H

#include <stdint.h>

#include "esp_err.h"

typedef int gpio_num_t;

typedef enum { GPIO_MODE_DISABLE, GPIO_MODE_INPUT, GPIO_MODE_OUTPUT, GPIO_MODE_OUTPUT_OD } gpio_mode_t;
typedef enum { GPIO_PULLUP_DISABLE, GPIO_PULLUP_ENABLE } gpio_pullup_t;
typedef enum { GPIO_PULLDOWN_DISABLE, GPIO_PULLDOWN_ENABLE } gpio_pulldown_t;

typedef struct {
    uint64_t pin_bit_mask;
    gpio_mode_t mode;
    gpio_pullup_t pull_up_en;
    gpio_pulldown_t pull_down_en;
    int intr_type;
} gpio_config_t;

static inline esp_err_t gpio_config(const gpio_config_t *cfg) {
    (void)cfg;
    return ESP_OK;
}

/* Implemented by the simulator: 1 = released (pull-up), 0 = pressed. */
int gpio_get_level(gpio_num_t pin);

#endif
