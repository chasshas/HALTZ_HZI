/* hzsim: FreeRTOS tasks are POSIX threads (no priorities, no cores). */
#ifndef HZSIM_FREERTOS_TASK_H
#define HZSIM_FREERTOS_TASK_H

#include <stdint.h>

#include "freertos/FreeRTOS.h"

typedef void (*TaskFunction_t)(void *arg);
typedef struct hzsim_task *TaskHandle_t;

void vTaskDelay(TickType_t ticks);
BaseType_t xTaskCreatePinnedToCore(TaskFunction_t fn, const char *name, uint32_t stack_bytes,
                                   void *arg, UBaseType_t prio, TaskHandle_t *handle,
                                   BaseType_t core);

#endif
