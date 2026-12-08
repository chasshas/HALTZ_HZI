/*
 * HALTZ: knob curves (speed.h). Fixed point: log2 in Q16 by repeated squaring, 2^x by a
 * cubic for the fraction.
 */
#include "haltz/speed.h"

/* log2(v) in Q16, v >= 1. */
static uint32_t log2_q16(uint32_t v) {
    uint32_t ip = 0;
    while ((v >> ip) > 1u) {
        ip++;
    }
    /* m = v / 2^ip in Q30, in [1, 2) */
    uint64_t m = ((uint64_t)v << 30) >> ip;
    uint32_t frac = 0;
    for (int bit = 15; bit >= 0; bit--) {
        m = (m * m) >> 30; /* square: [1, 4) */
        if (m >= (2ull << 30)) {
            m >>= 1;
            frac |= 1u << bit;
        }
    }
    return (ip << 16) | frac;
}

/* 2^(f / 65536) in Q16 for f in [0, 65536): 1 + f (c1 + f (c2 + f c3)). */
static uint64_t exp2_frac_q16(uint32_t f) {
    const uint64_t c1 = 45575, c2 = 14874, c3 = 5070; /* least-squares fit, error < 0.02 % */
    uint64_t r = c3;
    r = c2 + ((r * f) >> 16);
    r = c1 + ((r * f) >> 16);
    return 65536u + ((r * f) >> 16);
}

uint32_t haltz_knob_curve(uint8_t knob, uint32_t lo, uint32_t hi) {
    if (lo == 0) {
        lo = 1;
    }
    if (hi <= lo || knob <= HALTZ_KNOB_BOTTOM_MAX + 1u) {
        return lo;
    }
    if (knob >= HALTZ_KNOB_TOP_MIN - 1u) {
        return hi;
    }
    const uint32_t span = (HALTZ_KNOB_TOP_MIN - 1u) - (HALTZ_KNOB_BOTTOM_MAX + 1u); /* 239 */
    uint32_t t = knob - (HALTZ_KNOB_BOTTOM_MAX + 1u);
    uint32_t l = log2_q16(hi) - log2_q16(lo);   /* log2(hi / lo), Q16 */
    uint64_t e = ((uint64_t)l * t + span / 2) / span; /* Q16 */
    uint32_t ip = (uint32_t)(e >> 16);
    uint64_t v = (((uint64_t)lo << ip) * exp2_frac_q16((uint32_t)(e & 0xFFFFu)) + 32768u) >> 16;
    return v > hi ? hi : (v < lo ? lo : (uint32_t)v);
}

uint16_t haltz_speed_interval_ms(uint32_t rate_x10) {
    if (rate_x10 == 0) {
        return 0xFFFFu;
    }
    uint32_t ms = (10000u + rate_x10 / 2u) / rate_x10;
    return ms == 0 ? 1 : (ms > 0xFFFFu ? 0xFFFFu : (uint16_t)ms);
}
