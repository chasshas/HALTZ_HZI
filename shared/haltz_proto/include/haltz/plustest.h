/*
 * HALTZ: the HZI+ all-in-one wiring test (docs/wiring-plus-test-ko.md). The S3 test firmware
 * (env cpu_plustest) is the conductor: it talks to a small test agent on the Pico (target
 * haltz_gpu_plustest, over the SPI link) and on the ESP32 (env esp32dev_plustest, over the UART
 * link), asks them to light their LEDs, read their knobs and so on, and prints one report.
 *
 * This file is the language of that conversation, in one place for the three firmwares and the
 * PC test. Plain C, no platform headers.
 *
 * Two transports, same commands:
 *  - SPI (GPU link): fixed 8-byte blocks. Request [cmd, a0..a6]; the Pico answers a block LATE:
 *    its reply to block k is clocked out during block k+1 (the S3 sends a NOP block to fetch
 *    it). Reply [~cmd, r0..r6]. ECHO is "send 7 bytes, get them back inverted", which is also
 *    the signal-integrity test of the link at 1, 4 and 10 MHz.
 *  - UART (I/O link): frames SOF, cmd, len, payload[len], checksum. Requests start with 0xA5,
 *    replies with 0x5A. Bytes outside a frame are ignored (the parser resyncs on SOF).
 */
#ifndef HALTZ_PLUSTEST_H
#define HALTZ_PLUSTEST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HALTZ_PT_VERSION 1

typedef enum {
    HALTZ_PT_NOP = 0x00,    /* nothing; the SPI block that fetches the previous reply */
    HALTZ_PT_ECHO = 0x01,   /* data comes back inverted (SPI: 7 bytes, UART: 1-64 bytes) */
    HALTZ_PT_INFO = 0x02,   /* -> [board, version, led_chips, analog_n, flags] */
    HALTZ_PT_LEDS = 0x03,   /* chips[0..n-1] go to the 595 chain at once; -> [n] */
    HALTZ_PT_ANALOG = 0x04, /* [ch] -> [ch, raw_lo, raw_hi, spread_lo, spread_hi] */
    HALTZ_PT_INPUTS = 0x05, /* -> [bits]: digital inputs, 1 = pressed (I/O: HALTZ_PT_IN_*) */
    HALTZ_PT_BEEP = 0x06,   /* [voice, hz_lo, hz_hi]: hz 0 = silent; -> [voice] */
    HALTZ_PT_WIRE = 0x07,   /* [wire, count, half_10ms]: blink an output wire; -> [wire] when done */
    HALTZ_PT_SCREEN = 0x08, /* [which, pic]: GPU test pictures (HALTZ_PT_SCR_*); -> [which, pic] */
} haltz_pt_cmd_t;

/* ---- INFO ---- */
#define HALTZ_PT_INFO_LEN 5
#define HALTZ_PT_FLAG_HDMI        0x01u /* GPU: HDMI scanout is built in */
#define HALTZ_PT_FLAG_STICK_INV_X 0x02u /* I/O: the stick's X is inverted in board_pins.h */
#define HALTZ_PT_FLAG_STICK_INV_Y 0x04u
#define HALTZ_PT_FLAG_STICK_SWAP  0x08u /* I/O: X and Y are exchanged first */

/* ---- ANALOG channels ---- */
#define HALTZ_PT_GPU_AN_KNOB   0 /* GPU: knob wiper GP28 */
#define HALTZ_PT_IO_AN_STICK_X 0 /* I/O: GPIO34 */
#define HALTZ_PT_IO_AN_STICK_Y 1 /* GPIO35 */
#define HALTZ_PT_IO_AN_KNOB    2 /* GPIO36: the program knob */
#define HALTZ_PT_IO_AN_SPEED   3 /* GPIO39: the I/O speed knob (HZI+) */
#define HALTZ_PT_IO_AN_COUNT   4

/* ---- INPUTS (I/O) ---- */
#define HALTZ_PT_IN_STICK_BTN 0x01u /* GPIO32 */
#define HALTZ_PT_IN_SPARE_BTN 0x02u /* GPIO33 (usually not fitted) */

/* ---- WIRE: the output wires an agent can blink so their link-bar LED shows ---- */
#define HALTZ_PT_GPU_WIRE_MISO  0 /* Pico GP7 -> S3 GPIO13 */
#define HALTZ_PT_GPU_WIRE_BUSY  1 /* Pico GP20 -> S3 GPIO9 */
#define HALTZ_PT_GPU_WIRE_FRAME 2 /* Pico GP21 -> S3 GPIO14 */
#define HALTZ_PT_IO_WIRE_TX2    0 /* ESP32 GPIO17 -> S3 GPIO18 */

/* ---- SCREEN (GPU) ---- */
#define HALTZ_PT_SCR_TFT  0
#define HALTZ_PT_SCR_HDMI 1
/* TFT pictures */
#define HALTZ_PT_TFT_RED   0
#define HALTZ_PT_TFT_GREEN 1
#define HALTZ_PT_TFT_BLUE  2
#define HALTZ_PT_TFT_WHITE 3
#define HALTZ_PT_TFT_BLACK 4
#define HALTZ_PT_TFT_BARS  5
#define HALTZ_PT_TFT_BL_DIM  6 /* backlight to 15 % (BL wire), picture kept */
#define HALTZ_PT_TFT_BL_FULL 7
/* HDMI pictures */
#define HALTZ_PT_HDMI_BARS  0
#define HALTZ_PT_HDMI_RED   1
#define HALTZ_PT_HDMI_GREEN 2
#define HALTZ_PT_HDMI_BLUE  3
#define HALTZ_PT_HDMI_WHITE 4
#define HALTZ_PT_HDMI_FINE  5 /* 1-pixel checks: the hardest signal for the cable */

/* ================================ SPI blocks ================================ */
#define HALTZ_PT_BLOCK 8

/* [cmd, args padded with 0] */
void haltz_pt_block_make(uint8_t blk[HALTZ_PT_BLOCK], uint8_t cmd, const uint8_t *args, size_t n);

/* True if rep is the answer to cmd: first byte is ~cmd. */
bool haltz_pt_block_is_reply(const uint8_t rep[HALTZ_PT_BLOCK], uint8_t cmd);

/* ================================ UART frames ================================ */
#define HALTZ_PT_SOF_REQ     0xA5
#define HALTZ_PT_SOF_REP     0x5A
#define HALTZ_PT_MAX_PAYLOAD 64

/* Writes sof, cmd, len, payload, checksum into out (room for len + 4). Returns the size, or 0
 * if len > HALTZ_PT_MAX_PAYLOAD. */
size_t haltz_pt_frame_encode(uint8_t sof, uint8_t cmd, const uint8_t *payload, size_t len,
                             uint8_t *out);

typedef struct {
    uint8_t sof;     /* the start byte this parser accepts */
    uint8_t state;   /* internal */
    uint8_t pos;     /* internal */
    uint8_t sum;     /* internal */
    uint8_t cmd;     /* the last good frame */
    uint8_t len;
    uint8_t payload[HALTZ_PT_MAX_PAYLOAD];
    uint32_t bad;    /* frames dropped for a bad length or checksum */
} haltz_pt_parser_t;

void haltz_pt_parser_init(haltz_pt_parser_t *p, uint8_t sof);

/* One received byte. True when a complete frame with a good checksum is now in p->cmd,
 * p->len and p->payload (valid until the next feed). */
bool haltz_pt_parser_feed(haltz_pt_parser_t *p, uint8_t byte);

/* ================================ helpers shared by the three programs ================ */

/* The walking light: step 0 .. n_chips*8-1 lights LED number step (chip step/8, bit step%8);
 * other steps (>= n_chips*8) light nothing. chips[0..n_chips) is overwritten. */
void haltz_pt_walk(uint8_t *chips, size_t n_chips, unsigned step);

/* A knob or axis must be seen at both ends: feed every reading, then ask. */
typedef struct {
    uint16_t min;
    uint16_t max;
    uint16_t n;
} haltz_pt_span_t;

void haltz_pt_span_init(haltz_pt_span_t *s);
void haltz_pt_span_add(haltz_pt_span_t *s, uint16_t raw);
/* min <= lo and max >= hi (raw 0..4095). */
bool haltz_pt_span_full(const haltz_pt_span_t *s, uint16_t lo, uint16_t hi);

#define HALTZ_PT_KNOB_LO 300  /* raw (of 4095): a knob that went below this reached its low end */
#define HALTZ_PT_KNOB_HI 3800 /* ... above this its high end */

typedef enum {
    HALTZ_PT_AN_OK = 0,
    HALTZ_PT_AN_NOISY, /* readings jump about: an open (floating) input */
    HALTZ_PT_AN_ZERO,  /* stuck at 0: wiper shorted to GND, or the knob's 3V3 end missing */
    HALTZ_PT_AN_FULL,  /* stuck at full scale: wiper shorted to 3V3, or the GND end missing */
} haltz_pt_an_verdict_t;

/* A resting reading (average of a burst and the burst's max - min). */
haltz_pt_an_verdict_t haltz_pt_analog_verdict(uint16_t raw, uint16_t spread);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_PLUSTEST_H */
