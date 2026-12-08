/*
 * HALTZ I/O: the I/O knob of HZI+ (docs/hziplus-v1.md section 5). Portable C (PC tests).
 *
 * The knob sets the board's pace: knob 248-255 full speed (input sampled every 10 ms, tunes
 * and LED patterns in real time); below that the speed falls geometrically to 2 % at knob 8
 * (and 0-7): input sampled every 500 ms, tunes and LED patterns at a tenth of their speed (the
 * slowest that still sounds like the tune). IO_STATUS keeps its 250 ms whatever the knob says,
 * so the S3's link checks don't change.
 */
#ifndef HALTZ_IO_SPEED_H
#define HALTZ_IO_SPEED_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IO_SPEED_SAMPLE_MS    10 /* full speed */
#define IO_SPEED_MIN_PERCENT  2
#define IO_SPEED_MAX_TEMPO_DIV 10

typedef struct {
    uint8_t knob;
    uint8_t percent;      /* 2..100 */
    uint16_t sample_ms;   /* 10..500 */
    uint8_t tempo_div;    /* tunes and LED patterns run 1/tempo_div as fast; 1..10 */
    uint16_t interval_ms; /* for SPEED: sample_ms, 0 at full speed */
} io_speed_t;

void io_speed_set(io_speed_t *s, uint8_t knob);

/* A clock that runs 1/div as fast as real time (for the sequencer and the LED patterns). */
typedef struct {
    uint32_t now;  /* slowed milliseconds */
    uint32_t rest; /* real milliseconds not turned into slowed ones yet */
} io_slow_clock_t;

/* Real dt in, slowed milliseconds out (also added to c->now). */
uint32_t io_slow_clock_advance(io_slow_clock_t *c, uint32_t dt_ms, uint8_t div);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_IO_SPEED_H */
