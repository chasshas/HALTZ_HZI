/*
 * HALTZ: the bus knob's rates and the link-rate switch (haltz/linkrate.h).
 */
#include "haltz/linkrate.h"

#include <stddef.h>

#include "haltz/speed.h"

#define STEPS_PER_RANGE 15u /* SLOW and VISIBLE */

/* lo .. hi geometric over t = 0 .. tmax (haltz_knob_curve's sweep, knob 8 .. 247). */
static uint32_t geo(uint32_t t, uint32_t tmax, uint32_t lo, uint32_t hi) {
    uint32_t knob = 8u + (t * 239u + tmax / 2u) / tmax;
    return haltz_knob_curve((uint8_t)knob, lo, hi);
}

haltz_bus_rate_t haltz_bus_rate(uint8_t knob) {
    haltz_bus_rate_t r;
    r.step = (uint8_t)(knob / 8u);
    if (knob >= 240u) {
        r.mode = HALTZ_LINK_FAST;
        r.step = 30; /* 240-255: one step */
        r.spi_hz = HALTZ_BUS_SPI_FAST_HZ;
        r.uart_baud = HALTZ_BUS_UART_FAST;
    } else if (knob >= 120u) {
        uint32_t t = r.step - 15u; /* 0 .. 14 */
        r.mode = HALTZ_LINK_SLOW;
        r.spi_hz = geo(t, STEPS_PER_RANGE - 1u, HALTZ_BUS_SPI_SLOW_MIN, HALTZ_BUS_SPI_SLOW_MAX);
        r.uart_baud =
            geo(t, STEPS_PER_RANGE - 1u, HALTZ_BUS_UART_SLOW_MIN, HALTZ_BUS_UART_SLOW_MAX);
    } else {
        uint32_t bps =
            geo(r.step, STEPS_PER_RANGE - 1u, HALTZ_BUS_VISIBLE_MIN, HALTZ_BUS_VISIBLE_MAX);
        r.mode = HALTZ_LINK_VISIBLE;
        r.spi_hz = bps;
        r.uart_baud = bps;
    }
    return r;
}

haltz_link_rate_t haltz_bus_link_rate(const haltz_bus_rate_t *r, bool spi) {
    haltz_link_rate_t l = {.mode = r->mode, .bits_per_s = spi ? r->spi_hz : r->uart_baud};
    return l;
}

uint32_t haltz_link_send_ms(uint32_t bits_per_s, uint32_t bytes, bool spi) {
    if (bits_per_s == 0) {
        return UINT32_MAX;
    }
    uint64_t bits = (uint64_t)bytes * (spi ? 8u : 10u);
    uint64_t ms = (bits * 1000u + bits_per_s - 1u) / bits_per_s;
    return ms > UINT32_MAX ? UINT32_MAX : (uint32_t)ms;
}

uint32_t haltz_link_fallback_ms(uint8_t mode, uint32_t bits_per_s, uint32_t longest_frame,
                                bool spi) {
    if (mode == HALTZ_LINK_FAST) {
        return 0;
    }
    uint32_t t = haltz_link_send_ms(bits_per_s, longest_frame, spi);
    uint64_t f = (uint64_t)t * 4u;
    if (f < HALTZ_BUS_FALLBACK_MIN_MS) {
        f = HALTZ_BUS_FALLBACK_MIN_MS;
    }
    return f > UINT32_MAX ? UINT32_MAX : (uint32_t)f;
}

void haltz_lr_init(haltz_lr_t *lr, uint32_t fast_bps, uint32_t longest_frame, bool spi,
                   uint32_t now_ms) {
    lr->now.mode = HALTZ_LINK_FAST;
    lr->now.bits_per_s = fast_bps;
    lr->want = lr->now;
    lr->pending = false;
    lr->since_ms = now_ms;
    lr->last_good_ms = now_ms;
    lr->longest_frame = longest_frame;
    lr->fast_bps = fast_bps;
    lr->spi = spi;
    lr->fallbacks = 0;
    lr->switches = 0;
}

static bool same(const haltz_link_rate_t *a, const haltz_link_rate_t *b) {
    return a->mode == b->mode && a->bits_per_s == b->bits_per_s;
}

static uint32_t fallback_ms(const haltz_lr_t *lr, const haltz_link_rate_t *r) {
    return haltz_link_fallback_ms(r->mode, r->bits_per_s, lr->longest_frame, lr->spi);
}

bool haltz_lr_request(haltz_lr_t *lr, const haltz_link_rate_t *want, uint32_t now_ms) {
    if (lr->pending ? same(want, &lr->want) : same(want, &lr->now)) {
        return false;
    }
    lr->want = *want;
    lr->pending = true;
    lr->since_ms = now_ms;
    return true;
}

bool haltz_lr_acked(haltz_lr_t *lr, uint32_t now_ms) {
    if (!lr->pending) {
        return false;
    }
    lr->pending = false;
    lr->now = lr->want;
    lr->last_good_ms = now_ms;
    lr->switches++;
    return true;
}

void haltz_lr_peer_set(haltz_lr_t *lr, const haltz_link_rate_t *r, uint32_t now_ms) {
    if (!same(r, &lr->now)) {
        lr->switches++;
    }
    lr->now = *r;
    lr->want = *r;
    lr->pending = false;
    lr->last_good_ms = now_ms;
}

void haltz_lr_good_frame(haltz_lr_t *lr, uint32_t now_ms) {
    lr->last_good_ms = now_ms;
}

bool haltz_lr_fallback(haltz_lr_t *lr, uint32_t now_ms) {
    /* The ACK of a request is sent at the current rate: give up after that rate's time. */
    if (lr->pending) {
        uint32_t limit = fallback_ms(lr, &lr->now);
        if (limit == 0) {
            limit = HALTZ_BUS_FALLBACK_MIN_MS;
        }
        if (now_ms - lr->since_ms >= limit) {
            lr->pending = false;
        }
    }
    if (lr->now.mode == HALTZ_LINK_FAST) {
        return false;
    }
    if (now_ms - lr->last_good_ms < fallback_ms(lr, &lr->now)) {
        return false;
    }
    lr->now.mode = HALTZ_LINK_FAST;
    lr->now.bits_per_s = lr->fast_bps;
    lr->want = lr->now;
    lr->pending = false;
    lr->last_good_ms = now_ms;
    lr->fallbacks++;
    return true;
}

uint32_t haltz_lr_slack_ms(const haltz_lr_t *lr) {
    if (lr->now.mode == HALTZ_LINK_FAST) {
        return 0;
    }
    return haltz_link_send_ms(lr->now.bits_per_s, lr->longest_frame, lr->spi);
}
