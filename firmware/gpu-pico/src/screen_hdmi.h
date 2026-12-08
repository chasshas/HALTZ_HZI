/*
 * The picture on HDMI with the TFT as a mirror (docs/gpu-hdmi-3d-v1.md sections 1 and 4).
 * Used by main.c when the firmware is built for HDMI (HALTZ_GPU_HDMI).
 *
 * Two frame buffers of palette indices: the front one is on HDMI (hdmi.c), core 1 draws the
 * back one. A render job draws its rectangles, and the previous job's (the back buffer is two
 * frames old), into the back buffer, then swaps the buffers at the next vertical blank. So
 * the screen changes exactly at a PRESENT, at most 60 times a second.
 *
 * The TFT copies the front buffer in 320 x 8 strips, in core 1's time between jobs: changed
 * cells are collected and sent when the panel link is free, merging if it falls behind.
 */
#ifndef HALTZ_GPU_SCREEN_HDMI_H
#define HALTZ_GPU_SCREEN_HDMI_H

#include <stdbool.h>

#include "gpu_state.h"

/* Core 0, before core 1 starts drawing: frame buffers, HDMI output (its interrupt runs on
 * the calling core) showing the state's palette. False if HDMI could not start. */
bool screen_hdmi_start(const gpu_state_t *s);

/* Core 1: draw rects[0..n) (and the previous job's) into the back buffer, swap at the next
 * vertical blank and wait for it. Returns the microseconds spent composing. */
uint32_t screen_hdmi_job(const gpu_state_t *s, const gpu_rect_t *rects, int n, bool blink_on);

/* Core 1, between jobs: send one strip of changed cells to the TFT. False if nothing is
 * left to send. */
bool screen_hdmi_mirror_step(void);
void screen_hdmi_mirror_enable(bool on);
bool screen_hdmi_mirror_enabled(void);

#endif /* HALTZ_GPU_SCREEN_HDMI_H */
