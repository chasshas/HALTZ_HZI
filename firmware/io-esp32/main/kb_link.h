/*
 * HALTZ I/O: the link to the HZI+ matrix keyboard (Pico 2 W #2) on UART1, haltz/kbd.h and
 * docs/hziplus-v1.md section 4. Only the plus build (HALTZ_PLUS) starts it; otherwise every
 * function here answers "no keyboard".
 */
#ifndef HALTZ_IO_KB_LINK_H
#define HALTZ_IO_KB_LINK_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "haltz/io_msgs.h"
#include "haltz/kbd.h"
#include "haltz/msgs.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool up;
    uint32_t resets, link_ups, frames, bad_frames;
    bool have_status;
    haltz_kb_status_t status;
    bool have_speed;
    haltz_speed_t speed;
} kb_link_stats_t;

/* UART1, the reset pin and a task on core 1. Resets the keyboard and starts the handshake. */
esp_err_t kb_link_start(void);

/* The keyboard's keys, if they changed since the last call (all released when the link went
 * down). Any task. */
bool kb_link_take_keys(haltz_io_keys_t *out);

bool kb_link_up(void);
/* HZI+ bus knob: the rate the I/O link now runs at; the keyboard link follows it (LINK_RATE to
 * the keyboard, ACK, both switch). Any task. */
void kb_link_set_rate(const haltz_link_rate_t *r);
void kb_link_get_stats(kb_link_stats_t *out);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_IO_KB_LINK_H */
