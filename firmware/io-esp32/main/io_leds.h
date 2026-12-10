/*
 * HALTZ I/O: the I/O module's LEDs in HZI+ (haltz/leds_plus.h): two 74HC595s on GPIO14 (SER),
 * GPIO22 (SRCLK) and GPIO23 (RCLK). Chip 0: the inputs (stick, keys, knob, Bluetooth);
 * chip 1: sound, the CPU link and the Bluetooth keyboard (connected, keys, Shift / Ctrl / Alt).
 * io_link.c works out the bits.
 * In the original build (no HALTZ_PLUS) every call does nothing.
 */
#ifndef HALTZ_IO_LEDS_H
#define HALTZ_IO_LEDS_H

#include <stdint.h>

#include "haltz/leds_plus.h"

void io_leds_init(void);

/* Shift the bits out if they changed. One task only (the link task). */
void io_leds_show(const uint8_t chips[HALTZ_LEDS_IO_CHIPS]);

#endif /* HALTZ_IO_LEDS_H */
