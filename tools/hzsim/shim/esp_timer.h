/* hzsim: esp_timer_get_time(), microseconds since the simulator started. */
#ifndef HZSIM_ESP_TIMER_H
#define HZSIM_ESP_TIMER_H

#include <stdint.h>

int64_t esp_timer_get_time(void);

#endif
