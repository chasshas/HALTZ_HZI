/*
 * HALTZ GPU (Pico 2 W #1) - HDMI test firmware (target haltz_gpu_hdmi_test), bring-up step 2
 * of docs/gpu-hdmi-3d-v1.md section 9. Not the real GPU firmware.
 *
 * Shows test pictures on the HDMI cable (GP12-GP19, wiring 2) through the real scanout
 * (hdmi.c: 320 x 240 palette indices, doubled to 640 x 480 at 60 Hz). Nothing else is used:
 * no TFT, no link to the S3.
 *
 * Console (USB, and UART0 on GP0/GP1), keys without Enter:
 *   p  next picture: bars (colour bars, grey ramp, white border, grid), palette (all 256
 *      colours), red, green, blue, white (one lane at a time: a wrong colour points at a
 *      swapped pair), fine (1-pixel checks: the hardest signal)
 *   a  animate on/off (a bar moves every frame: shows the frame swap and the frame rate)
 *   d  next GPIO drive strength (2, 4, 8, 12 mA)     f  fast slew on/off
 *   s  statistics                                     v  banner
 *
 * Screen stays black: check +5 V on HDMI pin 18, the clock pair (GP14/15) and the grounds.
 * Wrong colours: data pairs swapped (fix PIN_HDMI_* in board_pins.h). Sparkles or dropouts:
 * wire length, resistors, the drive strength (d).
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "hardware/clocks.h"
#include "pico/stdio_usb.h"
#include "pico/stdlib.h"

#include "board_pins.h"
#include "clock_setup.h"
#include "haltz/gpu.h"
#include "hdmi.h"

#define W HDMI_PIC_W
#define H HDMI_PIC_H

/* Two frame buffers: one shown, one drawn (the animation swaps them at vertical blank). */
static uint8_t s_fb[2][H][W] __attribute__((aligned(4)));
static int s_back = 1;
static uint16_t s_pal[256];

enum { PIC_BARS, PIC_PALETTE, PIC_RED, PIC_GREEN, PIC_BLUE, PIC_WHITE, PIC_FINE, PIC_COUNT };
static const char *const k_pic_names[PIC_COUNT] = {"bars", "palette", "red", "green",
                                                   "blue", "white", "fine"};

/* Palette: the GPU's default one, plus pure colours for the lane tests at 240-243 (greys
 * 232-255 are not needed here except 255 = white). */
#define C_RED   240
#define C_GREEN 241
#define C_BLUE  242
#define C_WHITE 255
#define C_BLACK 16 /* opaque black */

static void fill(uint8_t (*fb)[W], int x, int y, int w, int h, uint8_t c) {
    for (int r = y; r < y + h; r++) {
        memset(&fb[r][x], c, (size_t)w);
    }
}

static void draw(uint8_t (*fb)[W], int pic, int frame) {
    switch (pic) {
    case PIC_BARS: {
        static const uint8_t bars[8] = {HALTZ_COLOR_WHITE, 5, 6, 3, 7, 2, 4, C_BLACK};
        for (int i = 0; i < 8; i++) {
            fill(fb, i * 40, 0, 40, 160, bars[i]);
        }
        for (int i = 0; i < 24; i++) { /* grey ramp 232-255 */
            fill(fb, i * W / 24, 160, W / 24 + 1, 50, (uint8_t)(232 + i));
        }
        fill(fb, 0, 210, W, 30, C_BLACK);
        for (int x = 0; x < W; x += 32) { /* grid in the black band */
            fill(fb, x, 210, 1, 30, C_WHITE);
        }
        fill(fb, 0, 0, W, 1, C_WHITE); /* 1-pixel border: every edge must be visible */
        fill(fb, 0, H - 1, W, 1, C_WHITE);
        fill(fb, 0, 0, 1, H, C_WHITE);
        fill(fb, W - 1, 0, 1, H, C_WHITE);
        break;
    }
    case PIC_PALETTE:
        for (int i = 0; i < 256; i++) {
            fill(fb, (i % 16) * 20, (i / 16) * 15, 20, 15, (uint8_t)i);
        }
        break;
    case PIC_RED:
        fill(fb, 0, 0, W, H, C_RED);
        break;
    case PIC_GREEN:
        fill(fb, 0, 0, W, H, C_GREEN);
        break;
    case PIC_BLUE:
        fill(fb, 0, 0, W, H, C_BLUE);
        break;
    case PIC_WHITE:
        fill(fb, 0, 0, W, H, C_WHITE);
        break;
    default:
        for (int y = 0; y < H; y++) {
            for (int x = 0; x < W; x++) {
                fb[y][x] = ((x ^ y) & 1) ? C_WHITE : C_BLACK;
            }
        }
        break;
    }
    if (frame >= 0) { /* animation: a bar sweeping across, one pixel per frame */
        fill(fb, frame % W, 100, 4, 40, 1 + (frame / W) % 14);
    }
}

static int s_pic = PIC_BARS;
static bool s_animate;
static unsigned s_drive = 1; /* 4 mA, the reset value */
static bool s_fast = false;

static void show_picture(int frame) {
    draw(s_fb[s_back], s_pic, s_animate ? frame : -1);
    hdmi_show(&s_fb[s_back][0][0], NULL);
    hdmi_wait_vblank();
    s_back ^= 1;
}

static void banner(void) {
    static const char *const ma[] = {"2", "4", "8", "12"};
    printf("\n==========================================\n");
    printf(" HALTZ GPU - HDMI test (640 x 480 at 60 Hz)\n");
    printf("==========================================\n");
    clock_report();
    printf("pins: D0 GP%d/%d, CLK GP%d/%d, D2 GP%d/%d, D1 GP%d/%d (+/-)\n", PIN_HDMI_D0P,
           PIN_HDMI_D0N, PIN_HDMI_CKP, PIN_HDMI_CKN, PIN_HDMI_D2P, PIN_HDMI_D2N, PIN_HDMI_D1P,
           PIN_HDMI_D1N);
    printf("picture: %s, animation %s, drive %s mA, slew %s\n", k_pic_names[s_pic],
           s_animate ? "on" : "off", ma[s_drive], s_fast ? "fast" : "slow");
    printf("keys: p picture, a animate, d drive, f slew, s stats, v banner\n");
}

static void stats(void) {
    hdmi_stats_t st;
    hdmi_get_stats(&st);
    static uint32_t last_frames, last_ms;
    uint32_t now = to_ms_since_boot(get_absolute_time());
    uint32_t dt = now - last_ms;
    uint32_t fps10 = dt ? (st.frames - last_frames) * 10000u / dt : 0;
    last_frames = st.frames;
    last_ms = now;
    printf("hdmi: %lu frames (%lu.%lu fps since last), %lu interrupts, longest %lu us, "
           "FIFO found empty %lu times, %lu swaps\n",
           (unsigned long)st.frames, (unsigned long)(fps10 / 10), (unsigned long)(fps10 % 10),
           (unsigned long)st.irqs, (unsigned long)st.irq_max_us, (unsigned long)st.fifo_empty,
           (unsigned long)st.swaps);
}

int main(void) {
    stdio_init_all();
    memcpy(s_pal, haltz_gpu_default_palette, sizeof(s_pal));
    s_pal[C_RED] = HALTZ_GPU_RGB565(255, 0, 0);
    s_pal[C_GREEN] = HALTZ_GPU_RGB565(0, 255, 0);
    s_pal[C_BLUE] = HALTZ_GPU_RGB565(0, 0, 255);
    s_pal[C_WHITE] = HALTZ_GPU_RGB565(255, 255, 255);
    draw(s_fb[0], s_pic, -1);
    s_back = 1;
    bool ok = hdmi_init(&s_fb[0][0][0], s_pal);
    banner();
    if (!ok) {
        printf("hdmi: NOT started: clk_sys must be 252 MHz (build with HALTZ_GPU_SYS_MHZ=252)\n");
    }
    int frame = 0;
    bool was_connected = false;
    for (;;) {
        bool connected = stdio_usb_connected();
        if (connected && !was_connected) {
            banner();
        }
        was_connected = connected;
        if (ok && s_animate) {
            show_picture(frame++);
        } else {
            sleep_ms(10);
        }
        int c = getchar_timeout_us(0);
        if (c < 0) {
            continue;
        }
        if (c == 'p') {
            s_pic = (s_pic + 1) % PIC_COUNT;
            printf("picture: %s\n", k_pic_names[s_pic]);
            if (ok) {
                show_picture(frame);
            }
        } else if (c == 'a') {
            s_animate = !s_animate;
            printf("animation %s\n", s_animate ? "on" : "off");
            if (ok && !s_animate) {
                show_picture(-1);
            }
        } else if (c == 'd' || c == 'f') {
            if (c == 'd') {
                s_drive = (s_drive + 1) & 3u;
            } else {
                s_fast = !s_fast;
            }
            hdmi_set_drive(s_drive, s_fast);
            banner();
        } else if (c == 's') {
            stats();
        } else if (c == 'v') {
            banner();
        }
    }
}
