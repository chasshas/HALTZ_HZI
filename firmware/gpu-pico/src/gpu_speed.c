/*
 * HALTZ GPU: the GPU knob (gpu_speed.h).
 */
#include "gpu_speed.h"

#include "haltz/speed.h"

static bool reached(uint32_t now, uint32_t t) {
    return (int32_t)(now - t) >= 0;
}

/* Is a slower than b? 0 = no cap, the fastest. */
static bool slower(uint16_t a, uint16_t b) {
    return a != 0 && (b == 0 || a > b);
}

void gpu_speed_init(gpu_speed_t *s) {
    *s = (gpu_speed_t){.knob = 255};
}

uint16_t gpu_speed_interval_for(uint8_t knob) {
    if (haltz_knob_full(knob)) {
        return 0;
    }
    return haltz_speed_interval_ms(
        haltz_knob_curve(knob, GPU_SPEED_MIN_FPS_X10, GPU_SPEED_MAX_FPS_X10));
}

bool gpu_speed_knob(gpu_speed_t *s, uint8_t knob, uint32_t now_ms) {
    s->knob = knob;
    uint16_t t = gpu_speed_interval_for(knob);
    if (t == s->target_ms) {
        return false;
    }
    s->target_ms = t;
    if (slower(t, s->interval_ms) && s->presented) {
        s->pending = true;
        s->apply_at_ms = now_ms + HALTZ_SPEED_NOTICE_MS;
    } else {
        s->interval_ms = t;
        s->pending = false;
    }
    return true;
}

void gpu_speed_tick(gpu_speed_t *s, uint32_t now_ms) {
    if (s->pending && reached(now_ms, s->apply_at_ms)) {
        s->interval_ms = s->target_ms;
        s->pending = false;
    }
}

bool gpu_speed_present_due(const gpu_speed_t *s, uint32_t now_ms) {
    /* From the last PRESENT, with the interval in force now: a faster knob shortens a hold
     * that has already started. */
    return s->interval_ms == 0 || !s->presented ||
           reached(now_ms, s->last_present_ms + s->interval_ms);
}

void gpu_speed_presented(gpu_speed_t *s, uint32_t now_ms) {
    s->presented = true;
    s->last_present_ms = now_ms;
}

haltz_speed_t gpu_speed_msg(const gpu_speed_t *s) {
    /* While a slow-down waits for its notice, the S3 already gets the slower interval. */
    return (haltz_speed_t){.knob = s->knob, .flags = 0, .interval_ms = s->target_ms};
}
