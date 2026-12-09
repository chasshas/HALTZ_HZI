/*
 * HALTZ GPU: the GPU module's LEDs in HZI+ (haltz/leds_plus.h): two 74HC595s on GP2 (SER),
 * GP3 (SRCLK) and GP27 (RCLK). Chip 0 is a bar of the receive ring's fill, chip 1 the activity
 * (which layer the commands draw on, PRESENT, BUSY, a PRESENT held by the GPU knob).
 * Core 0 only. In the original build (HALTZ_PLUS 0) every call does nothing.
 */
#ifndef HALTZ_GPU_LEDS_H
#define HALTZ_GPU_LEDS_H

#include <stdbool.h>
#include <stdint.h>

void gpu_leds_init(void);

/* A message was applied (or a PRESENT went to the screen): light its activity LED. */
void gpu_leds_hit(uint8_t msg_type);

/* Call often; shifts out at most every 10 ms, and only what changed. */
void gpu_leds_poll(uint32_t ring_used, uint32_t ring_size, bool busy, bool held);

#endif /* HALTZ_GPU_LEDS_H */
