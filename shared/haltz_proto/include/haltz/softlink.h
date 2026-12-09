/*
 * HALTZ: the bus knob's VISIBLE range (docs/hziplus-v1.md section 5): links slow enough to
 * follow every bit on the link bar LEDs (2-50 bit/s). The hardware can't go that slow (the
 * S3's SPI stops at about 78 kHz, the UARTs at a few hundred baud), so the boards wiggle the
 * pins themselves. These are the engines, platform-free: a board calls the tick function from
 * a periodic timer, writes the pins it returns and passes in the pin it reads. PC tests wire
 * two engines together.
 *
 * Software UART (8N1, LSB first, idle high), ticked HALTZ_SUART_OVERSAMPLE times per bit:
 *   haltz_suart_tick(s, rx_level) -> the TX line level for the next tick.
 *   Bytes to send go into a ring (haltz_suart_write), received bytes come out of another
 *   (haltz_suart_read). A receiver re-syncs on every start bit, so the two ends' timers
 *   need only be close (a few percent).
 *
 * Bit-banged SPI master, mode 3 (SCK idles high, data out on the falling edge, sampled on the
 * rising edge, MSB first), ticked twice per bit:
 *   haltz_bbspi_start(s, tx, rx, n), then haltz_bbspi_tick(s, miso) -> CS, SCK, MOSI levels
 *   until haltz_bbspi_busy() is false. CS goes low one tick before the first edge and high one
 *   tick after the last.
 *
 * Neither is thread-safe by itself: the tick runs in a timer, the rest in a task, so the
 * caller guards the ring calls (one spinlock, interrupts off for a few instructions).
 */
#ifndef HALTZ_SOFTLINK_H
#define HALTZ_SOFTLINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- software UART ---- */
#define HALTZ_SUART_OVERSAMPLE 4
#define HALTZ_SUART_RING       512 /* bytes, each way; a power of two */

typedef struct {
    /* TX */
    uint8_t tx_ring[HALTZ_SUART_RING];
    uint32_t tx_head, tx_tail; /* written, sent (counters, wrap) */
    uint16_t tx_shift;         /* the frame being sent, LSB first: start, 8 data, stop */
    uint8_t tx_bits;           /* bits of tx_shift still to send (0 = idle) */
    uint8_t tx_sub;            /* ticks into the current bit */
    uint8_t tx_level;
    /* RX */
    uint8_t rx_ring[HALTZ_SUART_RING];
    uint32_t rx_head, rx_tail; /* received, read */
    uint8_t rx_state;          /* 0 idle, 1 start bit, 2 data, 3 stop bit */
    uint8_t rx_sub;            /* ticks until the next sample */
    uint8_t rx_bit;
    uint8_t rx_data;
    uint32_t rx_bytes, rx_framing_errors, rx_overruns;
} haltz_suart_t;

void haltz_suart_init(haltz_suart_t *s);

/* One tick: rx_level is the RX pin now (0 / 1); returns the TX pin's level from now on. */
int haltz_suart_tick(haltz_suart_t *s, int rx_level);

/* Queue bytes to send. Returns how many fit (all or nothing is the caller's choice: check
 * haltz_suart_tx_free first for whole frames). */
size_t haltz_suart_write(haltz_suart_t *s, const uint8_t *p, size_t n);
size_t haltz_suart_tx_free(const haltz_suart_t *s);
/* Nothing queued and the last stop bit sent. */
bool haltz_suart_tx_idle(const haltz_suart_t *s);

/* Take received bytes (up to cap). */
size_t haltz_suart_read(haltz_suart_t *s, uint8_t *p, size_t cap);

/* ---- bit-banged SPI master, mode 3 ---- */
typedef struct {
    const uint8_t *tx;
    uint8_t *rx;
    size_t n, pos;
    uint8_t bit;   /* 7..0 within the byte */
    uint8_t phase; /* 0 CS low, 1 falling edge, 2 rising edge, 3 CS high, 4 done */
    uint8_t in;
    int cs, sck, mosi;
} haltz_bbspi_t;

void haltz_bbspi_init(haltz_bbspi_t *s);
/* Start a transaction of n bytes: tx out (NULL = zeros), rx in (NULL = dropped). The buffers
 * must stay valid until it is done. */
void haltz_bbspi_start(haltz_bbspi_t *s, const uint8_t *tx, uint8_t *rx, size_t n);
bool haltz_bbspi_busy(const haltz_bbspi_t *s);
/* One half bit: miso is the MISO pin now. Afterwards set the pins to s->cs, s->sck, s->mosi. */
void haltz_bbspi_tick(haltz_bbspi_t *s, int miso);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_SOFTLINK_H */
