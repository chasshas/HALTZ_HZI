/*
 * HALTZ GPU (Pico 2 W #1) - the HZI+ all-in-one wiring test, GPU side (target
 * haltz_gpu_plustest). Not the real GPU firmware: flash haltz_gpu_plustest.uf2 only to check
 * the wires.
 *
 * This is a test agent. The S3's test firmware (env cpu_plustest) is the conductor and prints
 * the report; this side does what it is asked over the SPI link (haltz/plustest.h):
 *   - FRAME copies CS and BUSY copies SCK as plain pins (the S3 reads them back), as in the
 *     original wiring test (wiring_test.c).
 *   - SPI0 is a slave, mode 3. Every 8-byte block is a request; the answer to block k is
 *     clocked out during block k+1. ECHO answers the block inverted (the link's signal test).
 *   - LEDS shifts the 595 chain (GP2, GP3, GP27), ANALOG reads the GPU knob (GP28), WIRE blinks
 *     MISO, BUSY or FRAME so their link-bar LEDs show, SCREEN draws on the TFT and on HDMI.
 *
 * Alone (no S3 yet) it runs by itself: the 16 LEDs walk, the TFT cycles red, green, blue, white,
 * black and colour bars, HDMI cycles its pictures. The first request from the S3 stops that.
 *
 * The TFT uses the real driver (tft.c, same settings as the real firmware: tft.h); HDMI the
 * real scanout (hdmi.c) when the build has it (wiring 2, 252 MHz). Core 0 serves the link and
 * stays quiet on the console while requests arrive; core 1 draws.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "hardware/adc.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/spi.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"

#include "board_pins.h"
#include "haltz/board_ids.h"
#include "haltz/gpu.h"
#include "haltz/leds_plus.h"
#include "haltz/plustest.h"
#include "haltz/proto.h"
#include "tft.h"
#if HALTZ_PLUSTEST_HDMI
#include "clock_setup.h"
#include "hdmi.h"
#endif

#if defined(__has_include)
#if __has_include("haltz_git_hash.h")
#include "haltz_git_hash.h"
#endif
#endif
#ifndef HALTZ_GIT_HASH
#define HALTZ_GIT_HASH "00000000"
#endif

/* ================================ screens (core 1) ================================ */

#define TFT_W HALTZ_GPU_SCREEN_W
#define TFT_H HALTZ_GPU_SCREEN_H

static const uint16_t k_bars[8] = {
    HALTZ_GPU_RGB565(255, 255, 255), HALTZ_GPU_RGB565(255, 255, 0), HALTZ_GPU_RGB565(0, 255, 255),
    HALTZ_GPU_RGB565(0, 255, 0),     HALTZ_GPU_RGB565(255, 0, 255), HALTZ_GPU_RGB565(255, 0, 0),
    HALTZ_GPU_RGB565(0, 0, 255),     HALTZ_GPU_RGB565(0, 0, 0)};

#define RED   HALTZ_GPU_RGB565(255, 0, 0)
#define GREEN HALTZ_GPU_RGB565(0, 255, 0)
#define BLUE  HALTZ_GPU_RGB565(0, 0, 255)
#define WHITE HALTZ_GPU_RGB565(255, 255, 255)
#define BLACK 0x0000

static uint16_t s_line[2][TFT_W];

static void tft_fill(uint16_t color) {
    for (int x = 0; x < TFT_W; x++) {
        s_line[0][x] = color;
    }
    tft_begin_rect(0, 0, TFT_W, TFT_H);
    for (int y = 0; y < TFT_H; y++) {
        tft_send(s_line[0], TFT_W);
    }
    tft_end_rect();
}

/* Colour bars with a white frame (all four edges visible = no offset problem) and corner
 * squares: red top left, green top right, blue bottom left (a wrong place = mirrored image). */
static uint16_t bars_pixel(int x, int y) {
    if (x == 0 || y == 0 || x == TFT_W - 1 || y == TFT_H - 1) {
        return WHITE;
    }
    if (y >= 4 && y < 28 && x >= 4 && x < 28) {
        return RED;
    }
    if (y >= 4 && y < 28 && x >= TFT_W - 28 && x < TFT_W - 4) {
        return GREEN;
    }
    if (y >= TFT_H - 28 && y < TFT_H - 4 && x >= 4 && x < 28) {
        return BLUE;
    }
    return k_bars[x * 8 / TFT_W];
}

static void tft_bars(void) {
    tft_begin_rect(0, 0, TFT_W, TFT_H);
    for (int y = 0; y < TFT_H; y++) {
        uint16_t *buf = s_line[y & 1]; /* tft_send waits for the buffer before the last one */
        for (int x = 0; x < TFT_W; x++) {
            buf[x] = bars_pixel(x, y);
        }
        tft_send(buf, TFT_W);
    }
    tft_end_rect();
}

static void tft_picture(int pic) {
    switch (pic) {
    case HALTZ_PT_TFT_RED: tft_fill(RED); break;
    case HALTZ_PT_TFT_GREEN: tft_fill(GREEN); break;
    case HALTZ_PT_TFT_BLUE: tft_fill(BLUE); break;
    case HALTZ_PT_TFT_WHITE: tft_fill(WHITE); break;
    case HALTZ_PT_TFT_BLACK: tft_fill(BLACK); break;
    case HALTZ_PT_TFT_BARS: tft_bars(); break;
    case HALTZ_PT_TFT_BL_DIM: tft_backlight(40); break;
    case HALTZ_PT_TFT_BL_FULL: tft_backlight(255); break;
    default: break;
    }
}

#if HALTZ_PLUSTEST_HDMI

#define HW HDMI_PIC_W
#define HH HDMI_PIC_H

static uint8_t s_fb[2][HH][HW] __attribute__((aligned(4)));
static int s_back = 1;
static uint16_t s_pal[256];
static volatile bool s_hdmi_ok;

/* Palette entries: 0 black, 1 white, 2 red, 3 green, 4 blue, 5 yellow, 6 cyan, 7 magenta. */
static const uint8_t k_hdmi_bars[8] = {1, 5, 6, 3, 7, 2, 4, 0};

static void hdmi_draw(uint8_t (*fb)[HW], int pic) {
    switch (pic) {
    case HALTZ_PT_HDMI_BARS:
        for (int y = 0; y < HH; y++) {
            for (int x = 0; x < HW; x++) {
                bool edge = x == 0 || y == 0 || x == HW - 1 || y == HH - 1;
                fb[y][x] = edge ? 1 : k_hdmi_bars[x * 8 / HW];
            }
        }
        break;
    case HALTZ_PT_HDMI_RED: memset(fb, 2, HW * HH); break;
    case HALTZ_PT_HDMI_GREEN: memset(fb, 3, HW * HH); break;
    case HALTZ_PT_HDMI_BLUE: memset(fb, 4, HW * HH); break;
    case HALTZ_PT_HDMI_WHITE: memset(fb, 1, HW * HH); break;
    default: /* 1-pixel checks: the hardest signal for the cable */
        for (int y = 0; y < HH; y++) {
            for (int x = 0; x < HW; x++) {
                fb[y][x] = ((x ^ y) & 1) ? 1 : 0;
            }
        }
        break;
    }
}

static void hdmi_picture(int pic) {
    if (!s_hdmi_ok) {
        return;
    }
    hdmi_draw(s_fb[s_back], pic);
    hdmi_show(&s_fb[s_back][0][0], NULL);
    hdmi_wait_vblank();
    s_back ^= 1;
}

static void hdmi_start(void) {
    s_pal[0] = HALTZ_GPU_RGB565(0, 0, 0);
    s_pal[1] = HALTZ_GPU_RGB565(255, 255, 255);
    s_pal[2] = HALTZ_GPU_RGB565(255, 0, 0);
    s_pal[3] = HALTZ_GPU_RGB565(0, 255, 0);
    s_pal[4] = HALTZ_GPU_RGB565(0, 0, 255);
    s_pal[5] = HALTZ_GPU_RGB565(255, 255, 0);
    s_pal[6] = HALTZ_GPU_RGB565(0, 255, 255);
    s_pal[7] = HALTZ_GPU_RGB565(255, 0, 255);
    hdmi_draw(s_fb[0], HALTZ_PT_HDMI_BARS);
    s_hdmi_ok = hdmi_init(&s_fb[0][0][0], s_pal); /* on this core: its interrupt lands here */
}

#else
#define s_hdmi_ok false
static void hdmi_picture(int pic) {
    (void)pic;
}
static void hdmi_start(void) {
}
#endif

/* Requests from core 0: -1 = none. */
static volatile int s_req_tft = -1;
static volatile int s_req_hdmi = -1;
static volatile bool s_manual; /* the S3 is in charge: stop the standalone cycling */

static void core1_main(void) {
    tft_init();
    hdmi_start();
    int step = 0;
    absolute_time_t next = get_absolute_time();
    while (true) {
        int r = s_req_tft;
        if (r >= 0) {
            s_req_tft = -1;
            tft_picture(r);
        }
        r = s_req_hdmi;
        if (r >= 0) {
            s_req_hdmi = -1;
            hdmi_picture(r);
        }
        if (!s_manual && time_reached(next)) { /* alone: cycle the pictures */
            next = make_timeout_time_ms(1500);
            tft_picture(step % 6);
            hdmi_picture(step % 6);
            step++;
        }
        sleep_ms(5);
    }
}

/* ================================ the 595 chain (core 0) ================================ */

static void leds_init(void) {
    const uint pins[3] = {PIN_LEDS_SER, PIN_LEDS_SRCLK, PIN_LEDS_RCLK};
    for (int i = 0; i < 3; i++) {
        gpio_init(pins[i]);
        gpio_put(pins[i], 0);
        gpio_set_dir(pins[i], GPIO_OUT);
    }
}

static void leds_show(const uint8_t chips[HALTZ_LEDS_GPU_CHIPS]) {
    uint8_t order[HALTZ_LEDS_GPU_CHIPS];
    haltz_leds_shift_order(chips, HALTZ_LEDS_GPU_CHIPS, order);
    for (int b = 0; b < HALTZ_LEDS_GPU_CHIPS; b++) {
        for (int i = 7; i >= 0; i--) {
            gpio_put(PIN_LEDS_SER, (order[b] >> i) & 1u);
            busy_wait_us_32(1);
            gpio_put(PIN_LEDS_SRCLK, 1);
            busy_wait_us_32(1);
            gpio_put(PIN_LEDS_SRCLK, 0);
        }
    }
    gpio_put(PIN_LEDS_RCLK, 1);
    busy_wait_us_32(1);
    gpio_put(PIN_LEDS_RCLK, 0);
}

/* ================================ the knob ================================ */

static void analog_read(uint16_t *raw, uint16_t *spread) {
    adc_select_input(ADC_SPEED_KNOB);
    uint32_t sum = 0, lo = 4095, hi = 0;
    for (int i = 0; i < 16; i++) {
        uint32_t v = adc_read();
        sum += v;
        lo = v < lo ? v : lo;
        hi = v > hi ? v : hi;
    }
    *raw = (uint16_t)(sum / 16);
    *spread = (uint16_t)(hi - lo);
}

/* ================================ the link (core 0) ================================ */

static void link_init(void) {
    spi_init(spi0, 1000000); /* rate is set by the S3; slave only needs clk_peri >= 12x SCK */
    spi_set_slave(spi0, true);
    spi_set_format(spi0, 8, SPI_CPOL_1, SPI_CPHA_1, SPI_MSB_FIRST);
    gpio_set_function(PIN_LINK_RX, GPIO_FUNC_SPI);
    gpio_set_function(PIN_LINK_CSN, GPIO_FUNC_SPI);
    gpio_set_function(PIN_LINK_SCK, GPIO_FUNC_SPI);
    gpio_set_function(PIN_LINK_TX, GPIO_FUNC_SPI);

    gpio_init(PIN_LINK_BUSY);
    gpio_set_dir(PIN_LINK_BUSY, GPIO_OUT);
    gpio_init(PIN_LINK_FRAME);
    gpio_set_dir(PIN_LINK_FRAME, GPIO_OUT);
}

static bool s_force_busy, s_force_frame; /* a WIRE blink owns the pin: no mirroring meanwhile */

/* Blink one of the Pico's output wires so its link-bar LED shows (circuit A: lit = HIGH). */
static bool blink_wire(uint8_t wire, uint8_t count, uint32_t half_ms) {
    uint pin;
    switch (wire) {
    case HALTZ_PT_GPU_WIRE_MISO:
        pin = PIN_LINK_TX;
        gpio_set_function(pin, GPIO_FUNC_SIO);
        gpio_set_dir(pin, GPIO_OUT);
        break;
    case HALTZ_PT_GPU_WIRE_BUSY:
        pin = PIN_LINK_BUSY;
        s_force_busy = true;
        break;
    case HALTZ_PT_GPU_WIRE_FRAME:
        pin = PIN_LINK_FRAME;
        s_force_frame = true;
        break;
    default:
        return false;
    }
    for (uint8_t i = 0; i < count; i++) {
        gpio_put(pin, 0);
        sleep_ms(half_ms);
        gpio_put(pin, 1);
        sleep_ms(half_ms);
    }
    gpio_put(pin, 0);
    s_force_busy = s_force_frame = false;
    if (wire == HALTZ_PT_GPU_WIRE_MISO) {
        gpio_set_function(pin, GPIO_FUNC_SPI); /* the SPI slave takes it back */
    }
    return true;
}

static uint8_t info_flags(void) {
    uint8_t f = 0;
    if (s_hdmi_ok) {
        f |= HALTZ_PT_FLAG_HDMI;
    }
    return f;
}

/* Handle one request block, put the answer into the TX FIFO: it is clocked out during the next
 * block. Returns true if the S3 is in charge (anything but NOP). */
static bool handle(const uint8_t blk[HALTZ_PT_BLOCK]) {
    uint8_t rep[HALTZ_PT_BLOCK] = {0};
    rep[0] = (uint8_t)~blk[0];
    switch (blk[0]) {
    case HALTZ_PT_NOP:
        break;
    case HALTZ_PT_ECHO:
        for (int i = 1; i < HALTZ_PT_BLOCK; i++) {
            rep[i] = (uint8_t)~blk[i];
        }
        break;
    case HALTZ_PT_INFO:
        rep[1] = HALTZ_BOARD_GPU;
        rep[2] = HALTZ_PT_VERSION;
        rep[3] = HALTZ_LEDS_GPU_CHIPS;
        rep[4] = 1; /* one analog input: the knob */
        rep[5] = info_flags();
        break;
    case HALTZ_PT_LEDS:
        leds_show((const uint8_t[HALTZ_LEDS_GPU_CHIPS]){blk[1], blk[2]});
        rep[1] = 2;
        break;
    case HALTZ_PT_ANALOG: {
        uint16_t raw = 0, spread = 0;
        if (blk[1] == HALTZ_PT_GPU_AN_KNOB) {
            analog_read(&raw, &spread);
        } else {
            rep[1] = 0xFF;
            break;
        }
        rep[1] = blk[1];
        rep[2] = (uint8_t)raw;
        rep[3] = (uint8_t)(raw >> 8);
        rep[4] = (uint8_t)spread;
        rep[5] = (uint8_t)(spread >> 8);
        break;
    }
    case HALTZ_PT_WIRE:
        rep[1] = blink_wire(blk[1], blk[2], (uint32_t)blk[3] * 10u) ? blk[1] : 0xFF;
        break;
    case HALTZ_PT_SCREEN:
        s_manual = true;
        if (blk[1] == HALTZ_PT_SCR_TFT) {
            s_req_tft = blk[2];
            rep[1] = blk[1];
        } else if (blk[1] == HALTZ_PT_SCR_HDMI && s_hdmi_ok) {
            s_req_hdmi = blk[2];
            rep[1] = blk[1];
        } else {
            rep[1] = 0xFF; /* no HDMI in this build */
        }
        rep[2] = blk[2];
        break;
    default:
        rep[1] = 0xFF; /* not supported here (BEEP, INPUTS) */
        break;
    }
    for (int i = 0; i < HALTZ_PT_BLOCK; i++) {
        if (spi_is_writable(spi0)) {
            spi_get_hw(spi0)->dr = rep[i];
        }
    }
    return blk[0] != HALTZ_PT_NOP;
}

int main(void) {
    stdio_init_all(); /* UART0 GP0/GP1 to the debug probe, and the board's USB port */

    /* Mirror right away so the S3 sees us as soon as possible after a reset. */
    link_init();
    uint32_t in = gpio_get_all();
    gpio_put(PIN_LINK_FRAME, (in >> PIN_LINK_CSN) & 1u);
    gpio_put(PIN_LINK_BUSY, (in >> PIN_LINK_SCK) & 1u);

    leds_init();
    leds_show((const uint8_t[HALTZ_LEDS_GPU_CHIPS]){0});
    adc_init();
    adc_gpio_init(PIN_SPEED_KNOB);

    printf("\n==========================================\n");
    printf(" HALTZ GPU - HZI+ WIRING TEST AGENT (v%u)\n", (unsigned)HALTZ_PT_VERSION);
    printf(" protocol v%u, git %s, clk_sys %lu MHz\n", (unsigned)HALTZ_PROTO_VERSION,
           HALTZ_GIT_HASH, (unsigned long)(clock_get_hz(clk_sys) / 1000000u));
    printf("==========================================\n");
    printf("Start the S3's cpu_plustest: it runs the tests and prints the report.\n");
    printf("Alone, this board walks its 16 LEDs and cycles TFT/HDMI pictures.\n");

    multicore_launch_core1(core1_main);

    uint8_t blk[HALTZ_PT_BLOCK];
    int n = 0;
    uint32_t requests = 0, partial = 0, last_requests = 0, last_partial = 0;
    bool in_charge = false; /* the S3 has sent a request */
    absolute_time_t last_traffic = get_absolute_time();
    absolute_time_t next_walk = get_absolute_time();
    unsigned walk = 0;

    while (true) {
        in = gpio_get_all();
        if (!s_force_frame) {
            gpio_put(PIN_LINK_FRAME, (in >> PIN_LINK_CSN) & 1u);
        }
        if (!s_force_busy) {
            gpio_put(PIN_LINK_BUSY, (in >> PIN_LINK_SCK) & 1u);
        }

        while (spi_is_readable(spi0)) {
            blk[n++] = (uint8_t)spi_get_hw(spi0)->dr;
            last_traffic = get_absolute_time();
            if (n == HALTZ_PT_BLOCK) {
                n = 0;
                requests++;
                if (handle(blk)) {
                    in_charge = true;
                    s_manual = true; /* no stray drawing while the S3 measures the link */
                }
            }
        }
        /* CS high in the middle of a block: the S3 sent a short transfer (or the wires were
         * wiggled as plain pins). Start over. */
        if (n != 0 && ((in >> PIN_LINK_CSN) & 1u)) {
            busy_wait_us(5); /* let the last byte reach the RX FIFO */
            if (!spi_is_readable(spi0)) {
                partial++;
                n = 0;
            }
        }

        if (!in_charge && time_reached(next_walk)) { /* alone: the walking light */
            next_walk = make_timeout_time_ms(150);
            uint8_t chips[HALTZ_LEDS_GPU_CHIPS];
            haltz_pt_walk(chips, HALTZ_LEDS_GPU_CHIPS, walk);
            walk = (walk + 1) % (HALTZ_LEDS_GPU_CHIPS * 8 + 4);
            leds_show(chips);
        }

        /* Console: only when the link has been quiet, a printed line stalls the SPI. */
        if ((requests != last_requests || partial != last_partial) &&
            absolute_time_diff_us(last_traffic, get_absolute_time()) > 500000) {
            printf("link: %lu requests, %lu short transfers%s\n", (unsigned long)requests,
                   (unsigned long)partial, in_charge ? ", the S3 is in charge" : "");
            last_requests = requests;
            last_partial = partial;
        }
    }
}
