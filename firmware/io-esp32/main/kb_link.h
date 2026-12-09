/*
 * HALTZ I/O: the link to the HZI+ matrix keyboard module (Pico 2 W #2) on UART1, haltz/kbd.h
 * and docs/hziplus-v1.md section 4. Since rev 8 HZI+ uses the Bluetooth keyboard: the module
 * is an option, built only with HALTZ_PLUS and HALTZ_KBD_MODULE (env esp32dev_plus_kbd).
 * Otherwise every function here answers "no keyboard".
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

/* 1: the plus build also runs the matrix keyboard module's link (UART1, GPIO13 / 4 / 27). */
#ifndef HALTZ_KBD_MODULE
#define HALTZ_KBD_MODULE 0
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
