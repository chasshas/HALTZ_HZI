/*
 * HALTZ GPU: the GPU knob of HZI+ (docs/hziplus-v1.md section 5). Portable C (PC tests).
 *
 * The knob caps the frame rate: 0.5 to 60 frames per second on haltz_knob_curve(), full speed
 * at 248-255. A PRESENT that comes early is held until its time; meanwhile the GPU reads no
 * commands, so the S3 waits too (its deadlines grow by the interval it got in SPEED).
 * Slowing down is announced first: SPEED goes out at once, the new interval applies
 * HALTZ_SPEED_NOTICE_MS later. Speeding up applies at once.
 */
#ifndef HALTZ_GPU_SPEED_H
#define HALTZ_GPU_SPEED_H

#include <stdbool.h>
#include <stdint.h>

#include "haltz/msgs.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GPU_SPEED_MIN_FPS_X10 5   /* 0.5 frames per second */
#define GPU_SPEED_MAX_FPS_X10 600 /* 60 */

typedef struct {
    uint8_t knob;
    uint16_t interval_ms; /* in force: 0 = no cap */
    uint16_t target_ms;   /* announced (SPEED); becomes interval_ms at apply_at_ms */
    bool pending;
    uint32_t apply_at_ms;
    bool presented;       /* a PRESENT went through since start */
    uint32_t last_present_ms;
} gpu_speed_t;

/* Full speed, knob 255. */
void gpu_speed_init(gpu_speed_t *s);

/* The frame interval for a knob position (0 = no cap). */
uint16_t gpu_speed_interval_for(uint8_t knob);

/* A knob reading. True if the announced speed changed: send SPEED now. At boot (nothing
 * presented yet, the S3 doesn't know us) a slower speed applies at once. */
bool gpu_speed_knob(gpu_speed_t *s, uint8_t knob, uint32_t now_ms);

/* Applies an announced slow-down when its notice is over. Call often. */
void gpu_speed_tick(gpu_speed_t *s, uint32_t now_ms);

/* May a PRESENT go to the panel now? */
bool gpu_speed_present_due(const gpu_speed_t *s, uint32_t now_ms);

/* A PRESENT went to the panel. */
void gpu_speed_presented(gpu_speed_t *s, uint32_t now_ms);

/* The SPEED message: the knob and the announced interval. */
haltz_speed_t gpu_speed_msg(const gpu_speed_t *s);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_GPU_SPEED_H */
