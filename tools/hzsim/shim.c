/*
 * hzsim: ESP-IDF and FreeRTOS calls of the CPU code (vm_task.c, vm_sys.c, io_cmds.c) on POSIX
 * threads. Only what that code uses: queues, one kind of mutex, task creation, delays, the
 * microsecond timer and a random number generator.
 */
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sim.h"

/* ---- time ------------------------------------------------------------------------------- */

static int64_t mono_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}

static int64_t s_t0_us;

void sim_clock_init(void) {
    s_t0_us = mono_us();
}

int64_t esp_timer_get_time(void) {
    return mono_us() - s_t0_us;
}

uint32_t sim_ms(void) {
    return (uint32_t)(esp_timer_get_time() / 1000);
}

void sim_sleep_us(int64_t us) {
    if (us <= 0) {
        return;
    }
    struct timespec ts = {.tv_sec = (time_t)(us / 1000000), .tv_nsec = (long)(us % 1000000) * 1000};
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {
    }
}

void vTaskDelay(TickType_t ticks) {
    sim_sleep_us((int64_t)ticks * 1000);
}

/* Absolute CLOCK_REALTIME deadline ticks ms from now, for pthread_cond_timedwait (macOS has no
 * pthread_condattr_setclock, so the monotonic clock can't be used there). */
static struct timespec deadline(TickType_t ticks) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    int64_t ns = (int64_t)tv.tv_usec * 1000 + (int64_t)ticks * 1000000;
    struct timespec ts = {.tv_sec = tv.tv_sec + (time_t)(ns / 1000000000),
                          .tv_nsec = (long)(ns % 1000000000)};
    return ts;
}

bool sim_cond_wait_ms(pthread_cond_t *c, pthread_mutex_t *m, uint32_t ms) {
    struct timespec ts = deadline(ms);
    return pthread_cond_timedwait(c, m, &ts) == 0;
}

/* ---- random ------------------------------------------------------------------------------ */

uint32_t esp_random(void) {
    static uint64_t x;
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&lock);
    if (x == 0) {
        x = (uint64_t)mono_us() * 0x9E3779B97F4A7C15ull | 1u;
    }
    x ^= x >> 12; /* xorshift64* */
    x ^= x << 25;
    x ^= x >> 27;
    uint32_t r = (uint32_t)((x * 0x2545F4914F6CDD1Dull) >> 32);
    pthread_mutex_unlock(&lock);
    return r;
}

/* ---- queues ------------------------------------------------------------------------------ */

struct hzsim_queue {
    pthread_mutex_t m;
    pthread_cond_t changed;
    size_t length, item_size, head, count;
    uint8_t *buf;
};

QueueHandle_t xQueueCreate(UBaseType_t length, UBaseType_t item_size) {
    QueueHandle_t q = calloc(1, sizeof *q);
    if (q == NULL) {
        return NULL;
    }
    q->buf = malloc((size_t)length * item_size);
    if (q->buf == NULL) {
        free(q);
        return NULL;
    }
    pthread_mutex_init(&q->m, NULL);
    pthread_cond_init(&q->changed, NULL);
    q->length = length;
    q->item_size = item_size;
    return q;
}

/* Wait while cond holds, up to ticks. True if cond no longer holds. Called with q->m held. */
#define WAIT_WHILE(q, cond, ticks)                                                         \
    do {                                                                                   \
        struct timespec ts_ = deadline(ticks);                                             \
        while ((cond)) {                                                                   \
            if ((ticks) == 0) {                                                            \
                break;                                                                     \
            }                                                                              \
            if ((ticks) == portMAX_DELAY) {                                                \
                pthread_cond_wait(&(q)->changed, &(q)->m);                                 \
            } else if (pthread_cond_timedwait(&(q)->changed, &(q)->m, &ts_) == ETIMEDOUT) { \
                break;                                                                     \
            }                                                                              \
        }                                                                                  \
    } while (0)

BaseType_t xQueueSend(QueueHandle_t q, const void *item, TickType_t ticks) {
    pthread_mutex_lock(&q->m);
    WAIT_WHILE(q, q->count == q->length, ticks);
    if (q->count == q->length) {
        pthread_mutex_unlock(&q->m);
        return pdFALSE;
    }
    size_t tail = (q->head + q->count) % q->length;
    memcpy(q->buf + tail * q->item_size, item, q->item_size);
    q->count++;
    pthread_cond_broadcast(&q->changed);
    pthread_mutex_unlock(&q->m);
    return pdTRUE;
}

BaseType_t xQueueReceive(QueueHandle_t q, void *item, TickType_t ticks) {
    pthread_mutex_lock(&q->m);
    WAIT_WHILE(q, q->count == 0, ticks);
    if (q->count == 0) {
        pthread_mutex_unlock(&q->m);
        return pdFALSE;
    }
    memcpy(item, q->buf + q->head * q->item_size, q->item_size);
    q->head = (q->head + 1) % q->length;
    q->count--;
    pthread_cond_broadcast(&q->changed);
    pthread_mutex_unlock(&q->m);
    return pdTRUE;
}

BaseType_t xQueueReset(QueueHandle_t q) {
    pthread_mutex_lock(&q->m);
    q->head = q->count = 0;
    pthread_cond_broadcast(&q->changed);
    pthread_mutex_unlock(&q->m);
    return pdPASS;
}

UBaseType_t uxQueueMessagesWaiting(QueueHandle_t q) {
    pthread_mutex_lock(&q->m);
    UBaseType_t n = (UBaseType_t)q->count;
    pthread_mutex_unlock(&q->m);
    return n;
}

/* ---- mutexes ----------------------------------------------------------------------------- */

struct hzsim_mutex {
    pthread_mutex_t m;
};

SemaphoreHandle_t xSemaphoreCreateMutex(void) {
    SemaphoreHandle_t s = calloc(1, sizeof *s);
    if (s != NULL) {
        pthread_mutex_init(&s->m, NULL);
    }
    return s;
}

BaseType_t xSemaphoreTake(SemaphoreHandle_t s, TickType_t ticks) {
    (void)ticks;
    pthread_mutex_lock(&s->m);
    return pdTRUE;
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t s) {
    pthread_mutex_unlock(&s->m);
    return pdTRUE;
}

/* ---- tasks ------------------------------------------------------------------------------- */

typedef struct {
    TaskFunction_t fn;
    void *arg;
} task_start_t;

static void *task_main(void *p) {
    task_start_t t = *(task_start_t *)p;
    free(p);
    t.fn(t.arg);
    return NULL;
}

BaseType_t xTaskCreatePinnedToCore(TaskFunction_t fn, const char *name, uint32_t stack_bytes,
                                   void *arg, UBaseType_t prio, TaskHandle_t *handle,
                                   BaseType_t core) {
    (void)name;
    (void)stack_bytes; /* the PC thread gets the default stack, much bigger than the S3's */
    (void)prio;
    (void)core;
    task_start_t *t = malloc(sizeof *t);
    if (t == NULL) {
        return pdFAIL;
    }
    t->fn = fn;
    t->arg = arg;
    pthread_t th;
    if (pthread_create(&th, NULL, task_main, t) != 0) {
        free(t);
        return pdFAIL;
    }
    pthread_detach(th);
    if (handle != NULL) {
        *handle = NULL;
    }
    return pdPASS;
}
