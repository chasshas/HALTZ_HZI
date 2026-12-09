/*
 * HALTZ: the bus knob (HZI+, docs/hziplus-v1.md section 5 "Bus knob"): one knob on the CPU
 * module sets the bit rate of every link, so a visitor can slow the wires down until the link
 * bar LEDs show single bits. Platform-free: the S3, the I/O board and the keyboard use the
 * same numbers and the same switching rules; PC tests check them.
 *
 * Knob ranges (read in steps of 8, so a noisy knob doesn't send a stream of LINK_RATEs):
 *   FAST     240-255  GPU SPI 10 MHz, UARTs 115 200 baud (as without HZI+)
 *   SLOW     120-239  15 steps, geometric: SPI 78 kHz .. 5 MHz, UARTs 1 200 .. 57 600 baud
 *   VISIBLE    0-119  15 steps, geometric: 2 .. 50 bit/s on every link, by software
 *
 * Switching (haltz_lr_t, one per link end):
 *   master: haltz_lr_request() -> send LINK_RATE at the current rate -> the peer's ACK
 *           (haltz_lr_acked) -> switch the hardware once the LINK_RATE frame is out.
 *   peer:   LINK_RATE arrives -> send ACK at the current rate -> once it is out, switch
 *           (haltz_lr_peer_set).
 *   both:   haltz_lr_good_frame() for every good frame; haltz_lr_fallback() true = no good
 *           frame for haltz_link_fallback_ms(): go back to FAST (the master then re-handshakes).
 *   A master whose ACK doesn't come within the fallback time gives the request up.
 */
#ifndef HALTZ_LINKRATE_H
#define HALTZ_LINKRATE_H

#include <stdbool.h>
#include <stdint.h>

#include "haltz/msgs.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HALTZ_BUS_SPI_FAST_HZ   10000000u
#define HALTZ_BUS_UART_FAST     115200u
#define HALTZ_BUS_SPI_SLOW_MIN  78125u   /* the S3's slowest SPI clock: 80 MHz / 1024 */
#define HALTZ_BUS_SPI_SLOW_MAX  5000000u
#define HALTZ_BUS_UART_SLOW_MIN 1200u
#define HALTZ_BUS_UART_SLOW_MAX 57600u
#define HALTZ_BUS_VISIBLE_MIN   2u       /* bit/s */
#define HALTZ_BUS_VISIBLE_MAX   50u
#define HALTZ_BUS_FALLBACK_MIN_MS 3000u
/* The longest frame a UART link (I/O, keyboard) carries while slowed, for the fallback time:
 * IO_STATUS and the rest stay below it (a longer one just waits for the wire). */
#define HALTZ_LINK_LONGEST_UART 32u
/* While slowed, the master re-sends the current LINK_RATE (the peer ACKs, nothing switches)
 * when it has sent nothing for this part of the fallback time, and the peers send their
 * periodic status this often: both ends keep hearing good frames. */
#define HALTZ_LINK_KEEPALIVE_DIV 3u

typedef struct {
    uint8_t mode;       /* HALTZ_LINK_* */
    uint8_t step;       /* the knob / 8: equal steps give equal rates */
    uint32_t spi_hz;    /* GPU link: SPI clock (VISIBLE: bit/s, bit-banged) */
    uint32_t uart_baud; /* I/O and keyboard links (VISIBLE: bit/s, software UART) */
} haltz_bus_rate_t;

haltz_bus_rate_t haltz_bus_rate(uint8_t knob);

/* The LINK_RATE for one link: spi true for the GPU link. */
haltz_link_rate_t haltz_bus_link_rate(const haltz_bus_rate_t *r, bool spi);

/* Time to send bytes at bits_per_s: 10 bits a byte on a UART (start, 8, stop), 8 on SPI. */
uint32_t haltz_link_send_ms(uint32_t bits_per_s, uint32_t bytes, bool spi);

/* How long a link at this rate may hear no good frame before both ends go back to FAST:
 * max(3 s, 4 x the time of the longest frame). FAST: 0 (never: the normal health checks). */
uint32_t haltz_link_fallback_ms(uint8_t mode, uint32_t bits_per_s, uint32_t longest_frame,
                                bool spi);

typedef struct {
    haltz_link_rate_t now;     /* the rate the hardware runs at */
    haltz_link_rate_t want;    /* master: requested, waiting for the ACK */
    bool pending;
    uint32_t since_ms;         /* request sent */
    uint32_t last_good_ms;     /* last good frame */
    uint32_t longest_frame;    /* bytes, for the fallback time */
    uint32_t fast_bps;         /* the link's FAST rate */
    bool spi;
    uint32_t fallbacks, switches;
} haltz_lr_t;

/* At FAST (fast_bps = the link's normal rate). */
void haltz_lr_init(haltz_lr_t *lr, uint32_t fast_bps, uint32_t longest_frame, bool spi,
                   uint32_t now_ms);
/* Master: a new rate is wanted. False if it is the rate already (or already asked for):
 * nothing to send. Else the caller sends LINK_RATE(lr->want) at the current rate. */
bool haltz_lr_request(haltz_lr_t *lr, const haltz_link_rate_t *want, uint32_t now_ms);
/* Master: the peer's ACK of LINK_RATE came. True: switch the hardware to lr->now (already
 * set to the new rate) once the LINK_RATE frame is fully out. */
bool haltz_lr_acked(haltz_lr_t *lr, uint32_t now_ms);
/* Peer: LINK_RATE arrived (and was ACKed). lr->now becomes it; switch once the ACK is out. */
void haltz_lr_peer_set(haltz_lr_t *lr, const haltz_link_rate_t *r, uint32_t now_ms);
void haltz_lr_good_frame(haltz_lr_t *lr, uint32_t now_ms);
/* True once when the link should go back to FAST (lr->now is FAST again: switch the
 * hardware). Also gives up an unanswered request. */
bool haltz_lr_fallback(haltz_lr_t *lr, uint32_t now_ms);
/* Extra time for the link's own health deadlines: the longest frame at the current rate
 * (0 at FAST). */
uint32_t haltz_lr_slack_ms(const haltz_lr_t *lr);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_LINKRATE_H */
