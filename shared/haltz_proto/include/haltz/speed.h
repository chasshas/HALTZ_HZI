/*
 * HALTZ: the speed knobs of HZI+ (docs/hziplus-v1.md section 5). Every board turns its knob
 * (0-255) into a speed with the same curve, so the knobs feel the same.
 *
 * Zones: 0-7 the bottom (the slowest, or paused where a board can pause), 8-247 a geometric
 * (logarithmic) sweep, 248-255 full speed. Integer only (no libm).
 */
#ifndef HALTZ_SPEED_H
#define HALTZ_SPEED_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HALTZ_KNOB_BOTTOM_MAX 7u   /* 0..7: bottom zone */
#define HALTZ_KNOB_TOP_MIN    248u /* 248..255: full speed */

static inline bool haltz_knob_bottom(uint8_t knob) {
    return knob <= HALTZ_KNOB_BOTTOM_MAX;
}

static inline bool haltz_knob_full(uint8_t knob) {
    return knob >= HALTZ_KNOB_TOP_MIN;
}

/* lo at knob 8, hi at knob 247, geometric in between (lo < hi, lo >= 1); knob 0-7 gives lo,
 * 248-255 gives hi. Never decreasing; within 0.1 % of the exact curve once the value is above
 * 1000 (below that, integer rounding dominates). */
uint32_t haltz_knob_curve(uint8_t knob, uint32_t lo, uint32_t hi);

/* The time per step for a rate given in steps per 10 s (rate_x10 = 10 x steps per second),
 * rounded, at least 1 ms. For SPEED's interval_ms. */
uint16_t haltz_speed_interval_ms(uint32_t rate_x10);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_SPEED_H */
