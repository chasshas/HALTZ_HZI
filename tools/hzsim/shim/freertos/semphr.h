/* hzsim: FreeRTOS mutexes on POSIX threads. */
#ifndef HZSIM_FREERTOS_SEMPHR_H
#define HZSIM_FREERTOS_SEMPHR_H

#include "freertos/FreeRTOS.h"

typedef struct hzsim_mutex *SemaphoreHandle_t;

SemaphoreHandle_t xSemaphoreCreateMutex(void);
/* ticks: portMAX_DELAY waits forever; anything else is treated the same (nothing here holds
 * a mutex for long). */
BaseType_t xSemaphoreTake(SemaphoreHandle_t m, TickType_t ticks);
BaseType_t xSemaphoreGive(SemaphoreHandle_t m);

#endif
