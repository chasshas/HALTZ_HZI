/*
 * HALTZ I/O board (ESP32 DevKit V1, ESP32-WROOM-32, 30-pin): pin assignments.
 * Constants only. These pins are fixed by the wiring; don't change them here alone.
 */
#ifndef HALTZ_IO_BOARD_PINS_H
#define HALTZ_IO_BOARD_PINS_H

/* ---- UART2 link to the S3 ---- */
#define PIN_CPU_UART_RX 16 /* RX2, from S3 UART1 TX (GPIO17) */
#define PIN_CPU_UART_TX 17 /* TX2, to S3 UART1 RX (GPIO18) */

/* ---- Thumbstick ---- */
#define PIN_STICK_VRX 34 /* ADC1_CH6, input only */
#define PIN_STICK_VRY 35 /* ADC1_CH7, input only */
#define PIN_STICK_SW  32 /* push switch to GND, use the internal pull-up, active low */
/*
 * The stick is mounted turned 180 degrees (measured: pushing right reads X negative, pushing up
 * reads Y negative). Convention for the offsets after this fix: right = +X, up = +Y.
 * Set a flag to 1 to flip that axis, SWAP_XY to 1 to exchange X and Y first (a 90 degree turn).
 */
#define STICK_SWAP_XY 0
#define STICK_INVERT_X 1
#define STICK_INVERT_Y 1

/* ---- Knob (10 k pot wiper) ---- */
#define PIN_KNOB 36 /* ADC1_CH0 (SENSOR_VP), input only */
/* HZI+: the I/O speed knob (docs/wiring-plus-v1.md). Read only in the plus build. */
#define PIN_SPEED_KNOB 39 /* ADC1_CH3 (SENSOR_VN), input only */
/* HZI+ with the keyboard module (HALTZ_KBD_MODULE): the keyboard link to Pico 2 W #2 (UART1);
 * free otherwise */
#define PIN_KBD_UART_RX 13 /* from the keyboard's TX (its GP0) */
#define PIN_KBD_UART_TX 4  /* to the keyboard's RX (its GP1) */
#define PIN_KBD_RESET   27 /* open-drain, to the keyboard Pico's RUN */
/* HZI+: the module LEDs, two 74HC595s in a chain (io_leds.h, haltz/leds_plus.h) */
#define PIN_LEDS_SER   14 /* 595 #0 SER (data) */
#define PIN_LEDS_SRCLK 22 /* SRCLK of both (shift clock) */
#define PIN_LEDS_RCLK  23 /* RCLK of both (latch) */

/* ---- RGB LED module (resistors on board, common cathode: HIGH = on) ---- */
#define PIN_LED_R 18
#define PIN_LED_G 19
#define PIN_LED_B 21

/* ---- Buzzers (3-pin modules GND/VCC/SIG with a transistor; SIG straight to the pin, 1 k optional) ---- */
/* Silent = pin set to input with no pull (not driven HIGH or LOW). */
/* Playing = 50% square wave. GPIO25/26 are also the DAC pins. */
#define PIN_BUZZER_A 25 /* voice A */
#define PIN_BUZZER_B 26 /* voice B */

/* ---- Spare push button (optional, architecture-v1: right click?) ---- */
/* Button to GND, internal pull-up, active low. Not wired yet: then it reads released. */
#define PIN_SPARE_BUTTON 33

/* ---- Spare, free for later ---- */
/* 4, 13, 14, 22, 23, 27, 39 (39 is input only) */

/*
 * Never use:
 *   6-11            on-module SPI flash
 *   0, 2, 5, 12, 15 strapping pins
 *   1, 3            UART0 (USB console)
 * GPIO34-39 are input-only and have no internal pull-ups.
 */

#endif /* HALTZ_IO_BOARD_PINS_H */
