/*
 * HALTZ GPU board (Raspberry Pi Pico 2 W #1, RP2350): pin assignments.
 * Constants only. These pins are fixed by the wiring; don't change them here alone.
 *
 * Two wirings (CMake option HALTZ_GPU_WIRING):
 *   2 (default): docs/gpu-hdmi-3d-v1.md section 2. GP12-GP19 are kept for HDMI (HSTX), so
 *     the S3 link and the TFT's CS/DC/RST sit on other pins.
 *   1: the original wiring of wiring-v1.md stages 2 and 3 (TFT CS/DC/RST on GP13-15, link
 *     on GP16-19). Build with -DHALTZ_GPU_WIRING=1 until the wires are moved.
 * Nothing changes on the S3 side.
 */
#ifndef HALTZ_GPU_BOARD_PINS_H
#define HALTZ_GPU_BOARD_PINS_H

#ifndef HALTZ_GPU_WIRING
#define HALTZ_GPU_WIRING 2
#endif

#if HALTZ_GPU_WIRING == 2

/* ---- ST7789V 240x320 TFT on SPI1 (master) ---- */
#define PIN_TFT_SCK  10 /* SPI1 SCK */
#define PIN_TFT_MOSI 11 /* SPI1 TX */
#define PIN_TFT_CS   9  /* chip select, active low (SPI1 CSn pin, driven as GPIO) */
#define PIN_TFT_DC   8  /* data/command select */
#define PIN_TFT_RST  26 /* panel reset, active low */
#define PIN_TFT_BL   22 /* backlight, PWM (slice 3 channel A) */

/* ---- Link from the S3 on SPI0 (slave) ---- */
#define PIN_LINK_RX    4 /* SPI0 RX: data from the S3 (its MOSI) */
#define PIN_LINK_CSN   5 /* SPI0 CSn: chip select from the S3 */
#define PIN_LINK_SCK   6 /* SPI0 SCK: clock from the S3 */
#define PIN_LINK_TX    7 /* SPI0 TX: data to the S3 (its MISO) */
#define PIN_LINK_BUSY  20 /* out: high while the GPU can't take commands */
#define PIN_LINK_FRAME 21 /* out: frame/vsync signal to the S3 */

/*
 * ---- HDMI (DVI) on HSTX: GP12-GP19, HSTX bits 0-7 ----
 * Not driven yet (bring-up step 2). Pairs: + on the even pin, - on the odd pin. Any pair may
 * go to any of the four pin pairs, and + / - may be swapped: HSTX sets each pin's bit and
 * inversion, so a different soldering only changes these numbers.
 */
#define PIN_HDMI_D0P  12
#define PIN_HDMI_D0N  13
#define PIN_HDMI_CKP  14
#define PIN_HDMI_CKN  15
#define PIN_HDMI_D2P  16
#define PIN_HDMI_D2N  17
#define PIN_HDMI_D1P  18
#define PIN_HDMI_D1N  19
#define PIN_HDMI_HPD  27 /* optional: hot-plug detect through a 10 k / 20 k divider */

#elif HALTZ_GPU_WIRING == 1

/* ---- ST7789V 240x320 TFT on SPI1 (master) ---- */
#define PIN_TFT_SCK  10 /* SPI1 SCK */
#define PIN_TFT_MOSI 11 /* SPI1 TX */
#define PIN_TFT_CS   13 /* chip select, active low (SPI1 CSn pin, driven as GPIO) */
#define PIN_TFT_DC   14 /* data/command select */
#define PIN_TFT_RST  15 /* panel reset, active low */
#define PIN_TFT_BL   22 /* backlight, PWM (slice 3 channel A) */

/* ---- Link from the S3 on SPI0 (slave) ---- */
#define PIN_LINK_RX    16 /* SPI0 RX: data from the S3 (its MOSI) */
#define PIN_LINK_CSN   17 /* SPI0 CSn: chip select from the S3 */
#define PIN_LINK_SCK   18 /* SPI0 SCK: clock from the S3 */
#define PIN_LINK_TX    19 /* SPI0 TX: data to the S3 (its MISO) */
#define PIN_LINK_BUSY  20 /* out: high while the GPU can't take commands */
#define PIN_LINK_FRAME 21 /* out: frame/vsync signal to the S3 */

#else
#error "HALTZ_GPU_WIRING must be 1 or 2"
#endif

/* ---- HZI+: the GPU knob (docs/wiring-plus-v1.md), same pin in both wirings ---- */
#define PIN_SPEED_KNOB 28 /* ADC input 2: knob wiper; ends on 3V3(OUT) and AGND */
#define ADC_SPEED_KNOB 2

/* ---- HZI+: the module LEDs, two 74HC595s (gpu_leds.h), same pins in both wirings. GP27 was
 * the optional HDMI hot-plug input: HZI+ uses it here instead. ---- */
#define PIN_LEDS_SER   2  /* 595 #0 SER (data) */
#define PIN_LEDS_SRCLK 3  /* SRCLK of both (shift clock) */
#define PIN_LEDS_RCLK  27 /* RCLK of both (latch) */

/* ---- stdio on UART0 to the debug probe ---- */
#define PIN_STDIO_UART_TX 0 /* UART0 TX -> probe RX */
#define PIN_STDIO_UART_RX 1 /* UART0 RX <- probe TX */

/*
 * SPI pins can't be moved freely: on the RP2350, GPn belongs to SPI((n >> 3) & 1) with the
 * role n & 3 (0 RX, 1 CSn, 2 SCK, 3 TX). Checked here so a wrong edit fails to build.
 */
#define PIN_SPI_UNIT(p) (((p) >> 3) & 1)
#define PIN_SPI_ROLE(p) ((p) & 3)
_Static_assert(PIN_SPI_UNIT(PIN_LINK_RX) == 0 && PIN_SPI_ROLE(PIN_LINK_RX) == 0, "link RX must be an SPI0 RX pin");
_Static_assert(PIN_SPI_UNIT(PIN_LINK_CSN) == 0 && PIN_SPI_ROLE(PIN_LINK_CSN) == 1, "link CSn must be an SPI0 CSn pin");
_Static_assert(PIN_SPI_UNIT(PIN_LINK_SCK) == 0 && PIN_SPI_ROLE(PIN_LINK_SCK) == 2, "link SCK must be an SPI0 SCK pin");
_Static_assert(PIN_SPI_UNIT(PIN_LINK_TX) == 0 && PIN_SPI_ROLE(PIN_LINK_TX) == 3, "link TX must be an SPI0 TX pin");
_Static_assert(PIN_SPI_UNIT(PIN_TFT_SCK) == 1 && PIN_SPI_ROLE(PIN_TFT_SCK) == 2, "TFT SCK must be an SPI1 SCK pin");
_Static_assert(PIN_SPI_UNIT(PIN_TFT_MOSI) == 1 && PIN_SPI_ROLE(PIN_TFT_MOSI) == 3, "TFT MOSI must be an SPI1 TX pin");

/*
 * Not on the header / never use (Pico 2 W wireless chip and board functions):
 *   GP23, GP24, GP25, GP29
 *
 * Spare, free for later:
 *   wiring 2: GP2, GP3, GP28 (and GP27 while hot-plug detect is not wired)
 *   wiring 1: GP2-GP9, GP12, GP26-GP28
 */

#endif /* HALTZ_GPU_BOARD_PINS_H */
