/* Reference renderer for the PC tests (see render_reference.c). */
#ifndef HALTZ_GPU_RENDER_REFERENCE_H
#define HALTZ_GPU_RENDER_REFERENCE_H

#include <stdbool.h>
#include <stdint.h>

#include "gpu_render.h"
#include "gpu_state.h"

/* Same contract as gpu_render_rect_idx / gpu_render_rect. */
void ref_render_rect_idx(const gpu_state_t *s, int x, int y, int w, int h, bool blink_on,
                         uint8_t *out, int stride);
void ref_render_rect(const gpu_state_t *s, int x, int y, int w, int h, bool blink_on,
                     uint16_t *out);

#endif
