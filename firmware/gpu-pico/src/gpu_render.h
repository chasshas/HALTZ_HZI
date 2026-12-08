/*
 * GPU compositor: turns the picture state into palette indices (or RGB565 pixels) for any
 * rectangle.
 * Portable C, no Pico SDK calls (used by the PC tests, and later by the S3 fallback).
 */
#ifndef HALTZ_GPU_RENDER_H
#define HALTZ_GPU_RENDER_H

#include <stdbool.h>
#include <stdint.h>

#include "gpu_state.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Compose the rectangle (x, y, w, h), which must lie on screen, into palette indices.
 * out points at the element for pixel (x, y); stride = elements per out row (>= w). Only
 * the w x h elements are written. Layers back to front: backdrop (index 0, where nothing
 * opaque is drawn), bitmap, 3D, tiles, sprites, text (with cursor), sprites marked
 * ABOVE_TEXT. Index 0 is transparent in every layer.
 * The 3D layer (when HALTZ_GPU_LAYER_3D is on) is drawn by gpu_3d_draw() in pieces of at
 * most GPU_3D_STRIP_H rows, top to bottom, each piece once, after the bitmap and before
 * the tiles. gpu_3d_draw is not reentrant, so neither is this while the 3D layer is on.
 * blink_on: blink phase of the text cursor. A blinking cursor shows only when true; a
 * steady cursor always shows.
 */
void gpu_render_rect_idx(const gpu_state_t *s, int x, int y, int w, int h, bool blink_on,
                         uint8_t *out, int stride);

/*
 * The same picture as RGB565 colours from s->palette: out[w * h], row by row.
 */
void gpu_render_rect(const gpu_state_t *s, int x, int y, int w, int h, bool blink_on,
                     uint16_t *out);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_GPU_RENDER_H */
