/* hzsim: esp_random() (not a hardware RNG here, just a seeded generator). */
#ifndef HZSIM_ESP_RANDOM_H
#define HZSIM_ESP_RANDOM_H

#include <stdint.h>

uint32_t esp_random(void);

#endif
