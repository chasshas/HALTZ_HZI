/*
 * HALTZ I/O: the I/O knob (io_speed.h).
 */
#include "io_speed.h"

#include "haltz/speed.h"

void io_speed_set(io_speed_t *s, uint8_t knob) {
    s->knob = knob;
    if (haltz_knob_full(knob)) {
        s->percent = 100;
        s->sample_ms = IO_SPEED_SAMPLE_MS;
        s->tempo_div = 1;
        s->interval_ms = 0;
        return;
    }
    uint32_t pct = haltz_knob_curve(knob, IO_SPEED_MIN_PERCENT, 100);
    uint32_t div = (100u + pct / 2u) / pct;
    s->percent = (uint8_t)pct;
    s->sample_ms = (uint16_t)((IO_SPEED_SAMPLE_MS * 100u + pct / 2u) / pct);
    div = div < 1 ? 1 : div;
    s->tempo_div = (uint8_t)(div > IO_SPEED_MAX_TEMPO_DIV ? IO_SPEED_MAX_TEMPO_DIV : div);
    s->interval_ms = s->sample_ms;
}

uint32_t io_slow_clock_advance(io_slow_clock_t *c, uint32_t dt_ms, uint8_t div) {
    if (div <= 1) {
        c->rest = 0;
        c->now += dt_ms;
        return dt_ms;
    }
    c->rest += dt_ms;
    uint32_t adv = c->rest / div;
    c->rest -= adv * div;
    c->now += adv;
    return adv;
}
