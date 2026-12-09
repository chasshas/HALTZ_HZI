/*
 * HALTZ keyboard link (HZI+): the matrix keyboard (Pico 2 W #2) <-> the I/O board (ESP32
 * UART1). docs/hziplus-v1.md section 4. Same frame format as every link.
 *
 * Keyboard -> I/O board:
 *   HELLO      at boot, and as the answer to the I/O board's HELLO
 *   KB_KEYS    on every change and every HALTZ_KBD_STATUS_EVERY_MS: the IO_KEYS payload
 *              (modifier byte + up to 10 HID usages); pack it with haltz_io_keys_pack()
 *   SPEED      the scan knob (interval_ms = one column step), on change and before KB_STATUS
 *   KB_STATUS  every HALTZ_KBD_STATUS_EVERY_MS
 * I/O board -> keyboard:
 *   HELLO      every HALTZ_KBD_HELLO_EVERY_MS until the keyboard's HELLO comes back
 * The I/O board resets the keyboard (its GPIO27 -> the Pico's RUN, open-drain) when nothing
 * arrives for HALTZ_KBD_DEAD_MS, and merges KB_KEYS with any Bluetooth keyboard into IO_KEYS.
 */
#ifndef HALTZ_KBD_H
#define HALTZ_KBD_H

#include <stddef.h>
#include <stdint.h>

#include "haltz/proto.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HALTZ_KBD_BAUD             115200 /* 8N1 */
#define HALTZ_KBD_IDLE_FLUSH_MS    10
#define HALTZ_KBD_STATUS_EVERY_MS  250
#define HALTZ_KBD_HELLO_EVERY_MS   100
#define HALTZ_KBD_DEAD_MS          1500 /* nothing from the keyboard this long: reset it */
#define HALTZ_KBD_RESET_MS         20   /* RUN held low at least this long */

/* KB_STATUS flags */
#define HALTZ_KBD_STATUS_IO_SEEN 0x01u /* the I/O board's HELLO came */
/* Sticky modifiers tapped and waiting for the next key (shown on the I/O module's LEDs). A
 * change is sent at once, not only every 250 ms. */
#define HALTZ_KBD_STATUS_STICKY_SHIFT 0x02u
#define HALTZ_KBD_STATUS_STICKY_CTRL  0x04u
#define HALTZ_KBD_STATUS_STICKY_FN    0x08u

typedef struct {
    uint32_t uptime_ms;    /* going backwards = the keyboard rebooted */
    uint16_t scans_per_s;  /* whole matrix scans in the last second */
    uint16_t ghosts;       /* scans dropped as ambiguous (wraps) */
    uint16_t crc_errors;   /* bad frames from the I/O board (wraps) */
    uint8_t flags;         /* HALTZ_KBD_STATUS_* */
} haltz_kb_status_t;

haltz_err_t haltz_kb_status_pack(const haltz_kb_status_t *msg, uint8_t *buf, size_t cap);
haltz_err_t haltz_kb_status_unpack(haltz_kb_status_t *msg, const uint8_t *buf, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_KBD_H */
