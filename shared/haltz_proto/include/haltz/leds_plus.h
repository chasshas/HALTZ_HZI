/*
 * HALTZ: the HZI+ module LEDs driven through 74HC595 shift registers (docs/hziplus-v1.md
 * section 5 "Module LEDs", docs/wiring-plus-v1.md). Values that live inside a chip (the VM's
 * PC, the GPU's receive ring, ...) aren't on any wire, so each module shifts them out to a
 * chain of 595s on three pins: SER (data), SRCLK (shift clock), RCLK (latch). OE is tied to
 * GND, MR to 3V3. Signals that are on a wire get an LED on the wire instead (link bars).
 *
 * Chip 0 is the one wired to the board (its SER), chip 1 hangs off chip 0's QH', and so on.
 * Within a chip, bit 0 is QA (the first LED on the strip). The meaning of every bit is here,
 * in one place, for the firmware, hzsim and the labels.
 *
 * Plain C, no platform headers; the pin wiggling stays in each firmware.
 */
#ifndef HALTZ_LEDS_PLUS_H
#define HALTZ_LEDS_PLUS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- CPU module (S3: SER GPIO4, SRCLK GPIO5, RCLK GPIO6), 3 chips ---- */
#define HALTZ_LEDS_CPU_CHIPS 3
#define HALTZ_LEDS_CPU_PC_LO 0 /* chip 0: VM program counter, bits 0-7 */
#define HALTZ_LEDS_CPU_PC_HI 1 /* chip 1: VM program counter, bits 8-15 */
#define HALTZ_LEDS_CPU_OP    2 /* chip 2: the opcode at PC (the next instruction) */

/* ---- GPU module (Pico #1: SER GP2, SRCLK GP3, RCLK GP27), 2 chips ---- */
#define HALTZ_LEDS_GPU_CHIPS 2
#define HALTZ_LEDS_GPU_RING  0 /* chip 0: receive ring fill, a bar of 8 */
#define HALTZ_LEDS_GPU_ACT   1 /* chip 1: activity, each bit held HALTZ_LEDS_HOLD_MS */
#define HALTZ_LEDS_GPU_TEXT    0x01u /* text layer command (0x18-0x1F) */
#define HALTZ_LEDS_GPU_TILE    0x02u /* patterns and tile layer (0x20-0x27) */
#define HALTZ_LEDS_GPU_SPRITE  0x04u /* sprites (0x28-0x2F) */
#define HALTZ_LEDS_GPU_BITMAP  0x08u /* bitmap layer (0x30-0x33) */
#define HALTZ_LEDS_GPU_3D      0x10u /* 3D layer (0x34-0x3C) */
#define HALTZ_LEDS_GPU_PRESENT 0x20u /* a frame went to the screen */
#define HALTZ_LEDS_GPU_BUSY    0x40u /* BUSY is high (not held: it is a level) */
#define HALTZ_LEDS_GPU_HELD    0x80u /* a PRESENT waits for the GPU knob (not held: a level) */

/* ---- I/O module (ESP32: SER GPIO14, SRCLK GPIO22, RCLK GPIO23), 2 chips ---- */
#define HALTZ_LEDS_IO_CHIPS 2
#define HALTZ_LEDS_IO_IN    0 /* chip 0: inputs */
#define HALTZ_LEDS_IO_UP     0x01u /* stick pushed up */
#define HALTZ_LEDS_IO_DOWN   0x02u
#define HALTZ_LEDS_IO_LEFT   0x04u
#define HALTZ_LEDS_IO_RIGHT  0x08u
#define HALTZ_LEDS_IO_BUTTON 0x10u /* stick button */
#define HALTZ_LEDS_IO_KEY    0x20u /* a key is held (any keyboard) */
#define HALTZ_LEDS_IO_KNOB   0x40u /* the knob is turning (held) */
#define HALTZ_LEDS_IO_BT     0x80u /* a Bluetooth device is connected */
#define HALTZ_LEDS_IO_OUT   1 /* chip 1: sound, links, the keyboard */
#define HALTZ_LEDS_IO_VOICE_A 0x01u /* voice A sounding */
#define HALTZ_LEDS_IO_VOICE_B 0x02u /* voice B sounding */
#define HALTZ_LEDS_IO_CPU     0x04u /* the CPU link is up (the S3's HELLO came) */
/* Bits 3-7 follow the keyboard. HZI+ (rev 8) uses a Bluetooth keyboard; the matrix keyboard
 * module is a build option (HALTZ_KBD_MODULE): the meaning with it is given second. */
#define HALTZ_LEDS_IO_KBD     0x08u /* a Bluetooth keyboard is connected / the keyboard link is up */
#define HALTZ_LEDS_IO_KB_KEYS 0x10u /* a key report came (held): Bluetooth report / KB_KEYS */
#define HALTZ_LEDS_IO_SHIFT   0x20u /* Shift held / sticky Shift waits for the next key */
#define HALTZ_LEDS_IO_CTRL    0x40u /* Ctrl held / sticky Ctrl */
#define HALTZ_LEDS_IO_ALT     0x80u /* Alt (Option) held; with the module: sticky Fn */
#define HALTZ_LEDS_IO_FN      HALTZ_LEDS_IO_ALT

#define HALTZ_LEDS_MAX_CHIPS 3
#define HALTZ_LEDS_HOLD_MS   80u /* a short event stays lit this long, so the eye sees it */
#define HALTZ_LEDS_STICK_MIN 400 /* stick axis beyond +-400 of 1000 lights a direction */

/* The order to shift a chain out: out[0] is shifted first and ends in the last chip.
 * Each byte goes MSB first (QH first). n <= HALTZ_LEDS_MAX_CHIPS. */
void haltz_leds_shift_order(const uint8_t *chips, size_t n, uint8_t *out);

/* A bar of 8: how many of 8 LEDs for used of total (0 only when used is 0, 8 when full). */
uint8_t haltz_leds_bar(uint32_t used, uint32_t total);

/* GPU activity bit for a message type (HALTZ_MSG_GPU_*), 0 for the others. */
uint8_t haltz_leds_gpu_kind(uint8_t msg_type);

/* Stick direction and button bits (HALTZ_LEDS_IO_UP ... BUTTON); y > 0 is up. */
uint8_t haltz_leds_stick(int16_t x, int16_t y, uint8_t buttons);

/* Short events held on for a while: hit() lights bits until now + hold_ms, bits() says which
 * are still lit. Times in ms, any clock that counts up (wraps after 49 days, handled). */
typedef struct {
    uint32_t until[8];
    uint8_t lit;
} haltz_leds_hold_t;

void haltz_leds_hold_hit(haltz_leds_hold_t *h, uint8_t bits, uint32_t now_ms, uint32_t hold_ms);
uint8_t haltz_leds_hold_bits(haltz_leds_hold_t *h, uint32_t now_ms);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_LEDS_PLUS_H */
