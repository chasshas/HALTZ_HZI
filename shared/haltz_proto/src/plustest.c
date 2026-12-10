/*
 * HALTZ: the HZI+ all-in-one wiring test's conversation (haltz/plustest.h).
 */
#include "haltz/plustest.h"

#include <string.h>

void haltz_pt_block_make(uint8_t blk[HALTZ_PT_BLOCK], uint8_t cmd, const uint8_t *args, size_t n) {
    memset(blk, 0, HALTZ_PT_BLOCK);
    blk[0] = cmd;
    if (n > HALTZ_PT_BLOCK - 1) {
        n = HALTZ_PT_BLOCK - 1;
    }
    if (args != NULL && n > 0) {
        memcpy(&blk[1], args, n);
    }
}

bool haltz_pt_block_is_reply(const uint8_t rep[HALTZ_PT_BLOCK], uint8_t cmd) {
    return rep[0] == (uint8_t)~cmd;
}

/* ---- UART frames ---- */

enum { ST_SOF = 0, ST_CMD, ST_LEN, ST_DATA, ST_SUM };

#define PT_SUM_SALT 0x3C /* so an all-zero frame is not valid */

static uint8_t frame_sum(uint8_t cmd, uint8_t len, const uint8_t *payload) {
    uint8_t s = PT_SUM_SALT ^ cmd ^ len;
    for (size_t i = 0; i < len; i++) {
        s ^= payload[i];
    }
    return s;
}

size_t haltz_pt_frame_encode(uint8_t sof, uint8_t cmd, const uint8_t *payload, size_t len,
                             uint8_t *out) {
    if (len > HALTZ_PT_MAX_PAYLOAD) {
        return 0;
    }
    out[0] = sof;
    out[1] = cmd;
    out[2] = (uint8_t)len;
    if (len > 0) {
        memcpy(&out[3], payload, len);
    }
    out[3 + len] = frame_sum(cmd, (uint8_t)len, len > 0 ? payload : out);
    return len + 4;
}

void haltz_pt_parser_init(haltz_pt_parser_t *p, uint8_t sof) {
    memset(p, 0, sizeof(*p));
    p->sof = sof;
    p->state = ST_SOF;
}

bool haltz_pt_parser_feed(haltz_pt_parser_t *p, uint8_t b) {
    switch (p->state) {
    case ST_SOF:
        if (b == p->sof) {
            p->state = ST_CMD;
        }
        return false;
    case ST_CMD:
        p->cmd = b;
        p->state = ST_LEN;
        return false;
    case ST_LEN:
        if (b > HALTZ_PT_MAX_PAYLOAD) {
            p->bad++;
            p->state = ST_SOF; /* the bytes after it get another chance to start a frame */
            return false;
        }
        p->len = b;
        p->pos = 0;
        p->state = b > 0 ? ST_DATA : ST_SUM;
        return false;
    case ST_DATA:
        p->payload[p->pos++] = b;
        if (p->pos >= p->len) {
            p->state = ST_SUM;
        }
        return false;
    case ST_SUM:
    default:
        p->state = ST_SOF;
        if (b == frame_sum(p->cmd, p->len, p->payload)) {
            return true;
        }
        p->bad++;
        return false;
    }
}

/* ---- helpers ---- */

void haltz_pt_walk(uint8_t *chips, size_t n_chips, unsigned step) {
    memset(chips, 0, n_chips);
    if (step < n_chips * 8) {
        chips[step / 8] = (uint8_t)(1u << (step % 8));
    }
}

void haltz_pt_span_init(haltz_pt_span_t *s) {
    s->min = 0xFFFF;
    s->max = 0;
    s->n = 0;
}

void haltz_pt_span_add(haltz_pt_span_t *s, uint16_t raw) {
    if (raw < s->min) {
        s->min = raw;
    }
    if (raw > s->max) {
        s->max = raw;
    }
    if (s->n < 0xFFFF) {
        s->n++;
    }
}

bool haltz_pt_span_full(const haltz_pt_span_t *s, uint16_t lo, uint16_t hi) {
    return s->n > 0 && s->min <= lo && s->max >= hi;
}

haltz_pt_an_verdict_t haltz_pt_analog_verdict(uint16_t raw, uint16_t spread) {
    if (spread > 300) {
        return HALTZ_PT_AN_NOISY;
    }
    if (raw > 4000) {
        return HALTZ_PT_AN_FULL;
    }
    if (raw < 50) {
        return HALTZ_PT_AN_ZERO;
    }
    return HALTZ_PT_AN_OK;
}
