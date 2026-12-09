/*
 * HALTZ: HZI+ module LEDs through 74HC595 chains (haltz/leds_plus.h).
 */
#include "haltz/leds_plus.h"

#include "haltz/msgs.h"

void haltz_leds_shift_order(const uint8_t *chips, size_t n, uint8_t *out) {
    if (chips == NULL || out == NULL) {
        return;
    }
    for (size_t i = 0; i < n; i++) {
        out[i] = chips[n - 1 - i]; /* the farthest chip first: it is pushed along the most */
    }
}

uint8_t haltz_leds_bar(uint32_t used, uint32_t total) {
    if (used == 0 || total == 0) {
        return 0;
    }
    if (used >= total) {
        return 0xFF;
    }
    uint32_t n = (uint32_t)(((uint64_t)used * 8u + total - 1u) / total); /* rounded up: 1..8 */
    return (uint8_t)((1u << n) - 1u);
}

uint8_t haltz_leds_gpu_kind(uint8_t t) {
    if (t == HALTZ_MSG_GPU_PRESENT) {
        return HALTZ_LEDS_GPU_PRESENT;
    }
    if (t >= 0x18 && t <= 0x1F) {
        return HALTZ_LEDS_GPU_TEXT;
    }
    if (t >= 0x20 && t <= 0x27) {
        return HALTZ_LEDS_GPU_TILE;
    }
    if (t >= 0x28 && t <= 0x2F) {
        return HALTZ_LEDS_GPU_SPRITE;
    }
    if (t >= 0x30 && t <= 0x33) {
        return HALTZ_LEDS_GPU_BITMAP;
    }
    if (t >= 0x34 && t <= 0x3C) {
        return HALTZ_LEDS_GPU_3D;
    }
    return 0;
}

uint8_t haltz_leds_stick(int16_t x, int16_t y, uint8_t buttons) {
    uint8_t b = 0;
    if (y > HALTZ_LEDS_STICK_MIN) {
        b |= HALTZ_LEDS_IO_UP;
    } else if (y < -HALTZ_LEDS_STICK_MIN) {
        b |= HALTZ_LEDS_IO_DOWN;
    }
    if (x < -HALTZ_LEDS_STICK_MIN) {
        b |= HALTZ_LEDS_IO_LEFT;
    } else if (x > HALTZ_LEDS_STICK_MIN) {
        b |= HALTZ_LEDS_IO_RIGHT;
    }
    if (buttons != 0) {
        b |= HALTZ_LEDS_IO_BUTTON;
    }
    return b;
}

void haltz_leds_hold_hit(haltz_leds_hold_t *h, uint8_t bits, uint32_t now_ms, uint32_t hold_ms) {
    for (int i = 0; i < 8; i++) {
        if (bits & (1u << i)) {
            h->until[i] = now_ms + hold_ms;
            h->lit |= (uint8_t)(1u << i);
        }
    }
}

uint8_t haltz_leds_hold_bits(haltz_leds_hold_t *h, uint32_t now_ms) {
    for (int i = 0; i < 8; i++) {
        if ((h->lit & (1u << i)) && (int32_t)(now_ms - h->until[i]) >= 0) {
            h->lit &= (uint8_t)~(1u << i);
        }
    }
    return h->lit;
}
