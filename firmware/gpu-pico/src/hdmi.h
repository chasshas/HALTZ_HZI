/*
 * HDMI (DVI) output from the RP2350's HSTX block (docs/gpu-hdmi-3d-v1.md section 1).
 *
 * 640 x 480 at 60 Hz (800 x 525 total, negative syncs, 25.2 MHz pixel clock) showing a
 * 320 x 240 picture of 8-bit palette indices, every pixel 2 x 2:
 *   - HSTX's TMDS encoder takes RGB565 from 32-bit words that hold one pixel twice
 *     (horizontal doubling), from a line buffer of 320 words.
 *   - A DMA interrupt (once or twice per output line, on the core that calls hdmi_init)
 *     sends each line's command list and pixels, and turns the next picture row into the
 *     line buffer through the palette, about 1,000 cycles per row. Each row is sent twice
 *     (vertical doubling).
 *   - The frame buffer and palette shown change only at vertical blank (hdmi_show), so a
 *     frame is never shown half old, half new.
 *
 * Needs clk_sys = 252 MHz (CMake HALTZ_GPU_SYS_MHZ=252); clk_hstx is set to clk_sys / 2.
 * Pins: PIN_HDMI_* in board_pins.h (wiring 2).
 */
#ifndef HALTZ_GPU_HDMI_H
#define HALTZ_GPU_HDMI_H

#include <stdbool.h>
#include <stdint.h>

#define HDMI_PIC_W 320 /* picture size; the output is twice that in both directions */
#define HDMI_PIC_H 240

typedef struct {
    uint32_t frames;       /* frames sent since hdmi_init */
    uint32_t irqs;         /* DMA interrupts handled */
    uint32_t irq_max_us;   /* longest interrupt, rounded up to whole microseconds */
    uint32_t fifo_empty;   /* times the HSTX FIFO was found empty when pixels were posted:
                              the output fell behind (should stay 0) */
    uint32_t swaps;        /* frame buffer / palette changes taken at vertical blank */
} hdmi_stats_t;

/*
 * Start the output showing frame (HDMI_PIC_W x HDMI_PIC_H indices, row by row) through
 * palette (256 RGB565). Both are read while the output runs: frame directly, palette at
 * every swap (it is copied then). False if clk_sys is not 252 MHz or no DMA channel is free.
 */
bool hdmi_init(const uint8_t *frame, const uint16_t *palette);

/* Show another frame buffer and/or palette (NULL = keep) from the next vertical blank on. */
void hdmi_show(const uint8_t *frame, const uint16_t *palette);

/* Wait until the next vertical blank has started (the swap of hdmi_show is done then). */
void hdmi_wait_vblank(void);

void hdmi_get_stats(hdmi_stats_t *out);

/* Bring-up aids: GPIO drive strength 0-3 (2, 4, 8, 12 mA) and fast slew for the 8 pins. */
void hdmi_set_drive(unsigned strength, bool fast_slew);

#endif /* HALTZ_GPU_HDMI_H */
