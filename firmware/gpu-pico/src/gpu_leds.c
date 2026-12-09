/*
 * HALTZ GPU: the GPU module's LEDs in HZI+ (gpu_leds.h).
 */
#include "gpu_leds.h"

#if HALTZ_PLUS

#include "board_pins.h"
#include "haltz/leds_plus.h"
#include "hardware/gpio.h"
#include "pico/time.h"

#define LEDS_EVERY_MS 10

static haltz_leds_hold_t s_act;
static uint8_t s_shown[HALTZ_LEDS_GPU_CHIPS];
static bool s_valid;
static absolute_time_t s_next;

static uint32_t ms(void) {
    return to_ms_since_boot(get_absolute_time());
}

static void shift_out(const uint8_t chips[HALTZ_LEDS_GPU_CHIPS]) {
    uint8_t order[HALTZ_LEDS_GPU_CHIPS];
    haltz_leds_shift_order(chips, HALTZ_LEDS_GPU_CHIPS, order);
    for (int b = 0; b < HALTZ_LEDS_GPU_CHIPS; b++) {
        for (int i = 7; i >= 0; i--) {
            gpio_put(PIN_LEDS_SER, (order[b] >> i) & 1u);
            busy_wait_us_32(1); /* 595 needs ~20 ns; the LED wires like it slower */
            gpio_put(PIN_LEDS_SRCLK, 1);
            busy_wait_us_32(1);
            gpio_put(PIN_LEDS_SRCLK, 0);
        }
    }
    gpio_put(PIN_LEDS_RCLK, 1);
    busy_wait_us_32(1);
    gpio_put(PIN_LEDS_RCLK, 0);
    for (int i = 0; i < HALTZ_LEDS_GPU_CHIPS; i++) {
        s_shown[i] = chips[i];
    }
    s_valid = true;
}

void gpu_leds_init(void) {
    const uint pins[3] = {PIN_LEDS_SER, PIN_LEDS_SRCLK, PIN_LEDS_RCLK};
    for (int i = 0; i < 3; i++) {
        gpio_init(pins[i]);
        gpio_put(pins[i], 0);
        gpio_set_dir(pins[i], GPIO_OUT);
    }
    shift_out((const uint8_t[HALTZ_LEDS_GPU_CHIPS]){0}); /* 595s power up with any value */
    s_next = get_absolute_time();
}

void gpu_leds_hit(uint8_t msg_type) {
    haltz_leds_hold_hit(&s_act, haltz_leds_gpu_kind(msg_type), ms(), HALTZ_LEDS_HOLD_MS);
}

void gpu_leds_poll(uint32_t ring_used, uint32_t ring_size, bool busy, bool held) {
    if (!time_reached(s_next)) {
        return;
    }
    s_next = make_timeout_time_ms(LEDS_EVERY_MS);
    uint8_t chips[HALTZ_LEDS_GPU_CHIPS];
    chips[HALTZ_LEDS_GPU_RING] = haltz_leds_bar(ring_used, ring_size);
    chips[HALTZ_LEDS_GPU_ACT] = haltz_leds_hold_bits(&s_act, ms());
    if (busy) {
        chips[HALTZ_LEDS_GPU_ACT] |= HALTZ_LEDS_GPU_BUSY;
    }
    if (held) {
        chips[HALTZ_LEDS_GPU_ACT] |= HALTZ_LEDS_GPU_HELD;
    }
    if (!s_valid || chips[0] != s_shown[0] || chips[1] != s_shown[1]) {
        shift_out(chips);
    }
}

#else /* the original build: no module LEDs */

void gpu_leds_init(void) {
}

void gpu_leds_hit(uint8_t msg_type) {
    (void)msg_type;
}

void gpu_leds_poll(uint32_t ring_used, uint32_t ring_size, bool busy, bool held) {
    (void)ring_used;
    (void)ring_size;
    (void)busy;
    (void)held;
}

#endif
