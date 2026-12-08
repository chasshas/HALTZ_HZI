/* hzsim: the FreeRTOS types and macros the CPU code uses, on POSIX threads (shim.c).
 * One tick = 1 ms. */
#ifndef HZSIM_FREERTOS_H
#define HZSIM_FREERTOS_H

#include <stdint.h>

typedef uint32_t TickType_t;
typedef int BaseType_t;
typedef unsigned UBaseType_t;

#define pdFALSE 0
#define pdTRUE  1
#define pdFAIL  0
#define pdPASS  1

#define configTICK_RATE_HZ 1000
#define portMAX_DELAY      ((TickType_t)0xFFFFFFFFu)
#define pdMS_TO_TICKS(ms)  ((TickType_t)(ms))

#endif
