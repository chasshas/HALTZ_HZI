/*
 * HALTZ: software UART and bit-banged SPI engines for the VISIBLE bus range
 * (haltz/softlink.h).
 */
#include "haltz/softlink.h"

#include <string.h>

#define RING_MASK (HALTZ_SUART_RING - 1u)
_Static_assert((HALTZ_SUART_RING & RING_MASK) == 0, "ring size must be a power of two");

/* ---- software UART ---- */

enum { RX_IDLE, RX_START, RX_DATA, RX_STOP };

void haltz_suart_init(haltz_suart_t *s) {
    memset(s, 0, sizeof *s);
    s->tx_level = 1;
}

static int tx_tick(haltz_suart_t *s) {
    if (s->tx_bits == 0) {
        if (s->tx_head == s->tx_tail) {
            s->tx_level = 1; /* idle: the line stays high */
            return 1;
        }
        uint8_t b = s->tx_ring[s->tx_tail & RING_MASK];
        s->tx_tail++;
        s->tx_shift = (uint16_t)((1u << 9) | ((uint16_t)b << 1)); /* stop, data, start (0) */
        s->tx_bits = 10;
        s->tx_sub = 0;
    }
    s->tx_level = (uint8_t)(s->tx_shift & 1u);
    if (++s->tx_sub == HALTZ_SUART_OVERSAMPLE) {
        s->tx_sub = 0;
        s->tx_shift >>= 1;
        s->tx_bits--;
    }
    return s->tx_level;
}

static void rx_put(haltz_suart_t *s, uint8_t b) {
    if (s->rx_head - s->rx_tail >= HALTZ_SUART_RING) {
        s->rx_overruns++; /* the reader is too slow: drop the new byte */
        return;
    }
    s->rx_ring[s->rx_head & RING_MASK] = b;
    s->rx_head++;
    s->rx_bytes++;
}

static void rx_tick(haltz_suart_t *s, int level) {
    switch (s->rx_state) {
    case RX_IDLE:
        if (level == 0) { /* a start bit begins somewhere in the last tick */
            s->rx_state = RX_START;
            s->rx_sub = HALTZ_SUART_OVERSAMPLE / 2 - 1; /* sample in its middle */
        }
        return;
    case RX_START:
        if (s->rx_sub > 0) {
            s->rx_sub--;
            return;
        }
        if (level != 0) {
            s->rx_state = RX_IDLE; /* a glitch, not a start bit */
            return;
        }
        s->rx_state = RX_DATA;
        s->rx_bit = 0;
        s->rx_data = 0;
        s->rx_sub = HALTZ_SUART_OVERSAMPLE - 1;
        return;
    case RX_DATA:
        if (s->rx_sub > 0) {
            s->rx_sub--;
            return;
        }
        s->rx_data = (uint8_t)(s->rx_data | ((level ? 1u : 0u) << s->rx_bit));
        s->rx_sub = HALTZ_SUART_OVERSAMPLE - 1;
        if (++s->rx_bit == 8) {
            s->rx_state = RX_STOP;
        }
        return;
    default: /* RX_STOP */
        if (s->rx_sub > 0) {
            s->rx_sub--;
            return;
        }
        if (level) {
            rx_put(s, s->rx_data);
        } else {
            s->rx_framing_errors++; /* no stop bit: drop it, wait for the line to go high */
        }
        s->rx_state = RX_IDLE;
        return;
    }
}

int haltz_suart_tick(haltz_suart_t *s, int rx_level) {
    rx_tick(s, rx_level ? 1 : 0);
    return tx_tick(s);
}

size_t haltz_suart_tx_free(const haltz_suart_t *s) {
    return HALTZ_SUART_RING - (size_t)(s->tx_head - s->tx_tail);
}

size_t haltz_suart_write(haltz_suart_t *s, const uint8_t *p, size_t n) {
    size_t room = haltz_suart_tx_free(s);
    if (n > room) {
        n = room;
    }
    for (size_t i = 0; i < n; i++) {
        s->tx_ring[(s->tx_head + i) & RING_MASK] = p[i];
    }
    s->tx_head += (uint32_t)n;
    return n;
}

bool haltz_suart_tx_idle(const haltz_suart_t *s) {
    return s->tx_head == s->tx_tail && s->tx_bits == 0;
}

size_t haltz_suart_read(haltz_suart_t *s, uint8_t *p, size_t cap) {
    size_t n = 0;
    while (n < cap && s->rx_tail != s->rx_head) {
        p[n++] = s->rx_ring[s->rx_tail & RING_MASK];
        s->rx_tail++;
    }
    return n;
}

/* ---- bit-banged SPI master, mode 3 ---- */

enum { BB_CS_LOW, BB_FALL, BB_RISE, BB_CS_HIGH, BB_DONE };

void haltz_bbspi_init(haltz_bbspi_t *s) {
    memset(s, 0, sizeof *s);
    s->phase = BB_DONE;
    s->cs = 1;
    s->sck = 1;
    s->mosi = 1;
}

void haltz_bbspi_start(haltz_bbspi_t *s, const uint8_t *tx, uint8_t *rx, size_t n) {
    s->tx = tx;
    s->rx = rx;
    s->n = n;
    s->pos = 0;
    s->bit = 7;
    s->in = 0;
    s->phase = n > 0 ? BB_CS_LOW : BB_DONE;
}

bool haltz_bbspi_busy(const haltz_bbspi_t *s) {
    return s->phase != BB_DONE;
}

void haltz_bbspi_tick(haltz_bbspi_t *s, int miso) {
    switch (s->phase) {
    case BB_CS_LOW:
        s->cs = 0;
        s->sck = 1;
        s->phase = BB_FALL;
        return;
    case BB_FALL: { /* SCK low, the next bit on MOSI */
        uint8_t out = s->tx != NULL ? s->tx[s->pos] : 0;
        s->sck = 0;
        s->mosi = (out >> s->bit) & 1u;
        s->phase = BB_RISE;
        return;
    }
    case BB_RISE: /* SCK high: both ends sample */
        s->sck = 1;
        s->in = (uint8_t)(s->in | ((miso ? 1u : 0u) << s->bit));
        if (s->bit > 0) {
            s->bit--;
            s->phase = BB_FALL;
            return;
        }
        if (s->rx != NULL) {
            s->rx[s->pos] = s->in;
        }
        s->in = 0;
        s->bit = 7;
        s->pos++;
        s->phase = s->pos < s->n ? BB_FALL : BB_CS_HIGH;
        return;
    case BB_CS_HIGH:
        s->cs = 1;
        s->mosi = 1;
        s->phase = BB_DONE;
        return;
    default:
        return;
    }
}
