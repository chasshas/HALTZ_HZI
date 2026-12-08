#include "burn_rx.h"

#include <string.h>

#include "haltz/cart.h"

void burn_rx_init(burn_rx_t *r) {
    r->matched = 0;
    r->in_hex = false;
    r->hi = -1;
    r->bad = false;
    r->len = 0;
}

bool burn_rx_active(const burn_rx_t *r) {
    return r->matched > 0 || r->in_hex;
}

static int hexval(int c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

burn_rx_result_t burn_rx_feed(burn_rx_t *r, int c) {
    static const char magic[] = BURN_RX_MAGIC;
    if (!r->in_hex) {
        if (c == magic[r->matched]) {
            if (++r->matched == sizeof(magic) - 1) {
                r->in_hex = true;
                r->hi = -1;
                r->bad = false;
                r->len = 0;
            }
            return BURN_RX_MORE;
        }
        bool was = r->matched > 0;
        r->matched = 0;
        return was ? BURN_RX_ERROR : BURN_RX_IGNORED;
    }
    if (c == '\n' || c == '\r') {
        bool ok = !r->bad && r->hi < 0 && r->len >= HALTZ_CART_HEADER_LEN;
        haltz_cart_header_t h;
        ok = ok && haltz_cart_check(r->image, r->image + HALTZ_CART_HEADER_LEN,
                                    r->len - HALTZ_CART_HEADER_LEN, &h) == HALTZ_OK &&
             r->len == HALTZ_CART_HEADER_LEN + h.length;
        size_t len = r->len;
        burn_rx_init(r);
        r->len = len;
        return ok ? BURN_RX_DONE : BURN_RX_ERROR;
    }
    int v = hexval(c);
    if (v < 0 || (r->hi < 0 && r->len >= sizeof(r->image))) {
        r->bad = true; /* keep eating the line, report at its end */
        return BURN_RX_MORE;
    }
    if (r->hi < 0) {
        r->hi = v;
    } else {
        r->image[r->len++] = (uint8_t)(r->hi << 4 | v);
        r->hi = -1;
    }
    return BURN_RX_MORE;
}
