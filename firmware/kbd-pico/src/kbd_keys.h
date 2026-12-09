/*
 * HALTZ keyboard (HZI+): from switch states to the HID report the I/O board gets (KB_KEYS).
 * Portable C, no Pico SDK: the PC tests run it. docs/hziplus-v1.md section 4.
 *
 * The matrix: 4 rows x 12 columns, three 4x4 pads side by side (C0-C3 the membrane pad,
 * C4-C7 tact pad 1, C8-C11 tact pad 2). No diodes, so a scan where two rows close two or more
 * of the same columns is ambiguous (ghosting) and is dropped. The loose keys (Shift, Ctrl,
 * Fn, Space, MENU, HALT) have their own pins and never ghost.
 *
 * Shift, Ctrl and Fn are also sticky: tapped alone, they apply to the next key.
 */
#ifndef HALTZ_KBD_KEYS_H
#define HALTZ_KBD_KEYS_H

#include <stdbool.h>
#include <stdint.h>

#include "haltz/io_msgs.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KBD_ROWS 4
#define KBD_COLS 12
#define KBD_DEBOUNCE_SCANS 2 /* a change must read the same in this many whole scans */

/* Loose keys, bit numbers in kbd_raw_t.loose */
enum { KBD_SHIFT, KBD_CTRL, KBD_FN, KBD_SPACE, KBD_MENU, KBD_HALT, KBD_LOOSE_COUNT };

typedef struct {
    uint16_t cols[KBD_ROWS]; /* bit c: key (row, column c) closed */
    uint8_t loose;           /* bit KBD_*: loose key pressed */
} kbd_raw_t;

typedef struct {
    kbd_raw_t stable;  /* debounced */
    kbd_raw_t last;    /* the last raw scan */
    uint8_t same;      /* whole scans the raw state has stayed as it is */
    uint32_t ghosts;   /* scans dropped as ambiguous */
    uint8_t mods_alone; /* Shift/Ctrl/Fn held with no other key pressed since (bits KBD_*) */
    uint8_t oneshot;    /* tapped: for the next key */
    uint8_t applied;    /* one-shot modifiers on the keys held now */
    haltz_io_keys_t report;
} kbd_t;

void kbd_init(kbd_t *k);

/* Two rows share two or more closed columns: some of the keys may be phantoms. */
bool kbd_ghosted(const kbd_raw_t *raw);

/* One whole scan of the matrix and the loose keys. True when k->report changed. */
bool kbd_scan(kbd_t *k, const kbd_raw_t *raw);

/* The sticky modifiers waiting for the next key, as KB_STATUS flags
 * (HALTZ_KBD_STATUS_STICKY_*; the I/O module shows them on its LEDs). */
uint8_t kbd_sticky_flags(const kbd_t *k);

/* The HID usage of matrix key (row, col) on the base or the Fn layer (0 = none). */
uint8_t kbd_usage(int row, int col, bool fn);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_KBD_KEYS_H */
