/*
 * HALTZ keyboard (HZI+, Pico 2 W #2): pins. docs/wiring-plus-v1.md, keyboard module.
 * Constants only; change them together with the wiring.
 */
#ifndef HALTZ_KBD_BOARD_PINS_H
#define HALTZ_KBD_BOARD_PINS_H

/* Keyboard link to the I/O board (UART0) */
#define PIN_LINK_TX 0 /* to ESP32 GPIO13 (UART1 RX) */
#define PIN_LINK_RX 1 /* from ESP32 GPIO4 (UART1 TX) */

/* Matrix: columns driven LOW one at a time (released = input), rows read with pull-ups.
 * C0-C3 the membrane pad, C4-C7 tact pad 1, C8-C11 tact pad 2. */
#define PIN_COL_FIRST 2  /* C0..C11 = GP2..GP13 */
#define PIN_ROW_FIRST 14 /* R0..R3 = GP14..GP17 */

/* Loose keys to GND, pull-ups; in kbd_keys.h's order: Shift, Ctrl, Fn, Space, MENU, HALT */
#define PIN_LOOSE {18, 19, 20, 21, 22, 27}

/* Scan speed knob */
#define PIN_SPEED_KNOB 26 /* ADC input 0 */
#define ADC_SPEED_KNOB 0

#endif /* HALTZ_KBD_BOARD_PINS_H */
