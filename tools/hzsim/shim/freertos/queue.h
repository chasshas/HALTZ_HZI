/* hzsim: FreeRTOS queues (copy-in, copy-out, fixed item size) on POSIX threads. */
#ifndef HZSIM_FREERTOS_QUEUE_H
#define HZSIM_FREERTOS_QUEUE_H

#include "freertos/FreeRTOS.h"

typedef struct hzsim_queue *QueueHandle_t;

QueueHandle_t xQueueCreate(UBaseType_t length, UBaseType_t item_size);
/* Copy the item to the back; wait up to ticks while the queue is full. */
BaseType_t xQueueSend(QueueHandle_t q, const void *item, TickType_t ticks);
/* Copy the front item out; wait up to ticks while the queue is empty. */
BaseType_t xQueueReceive(QueueHandle_t q, void *item, TickType_t ticks);
BaseType_t xQueueReset(QueueHandle_t q);
UBaseType_t uxQueueMessagesWaiting(QueueHandle_t q);

#endif
