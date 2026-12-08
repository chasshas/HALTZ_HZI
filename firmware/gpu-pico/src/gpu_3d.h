/*
 * GPU 3D layer renderer (docs/gpu-hdmi-3d-v1.md sections 4 and 5).
 * Portable C, no Pico SDK calls (PC tests, hzsim and the S3 build use it too).
 *
 * The compositor (gpu_render.c) calls gpu_3d_draw() for each piece of the screen it
 * composes, after the backdrop and bitmap and before tiles, sprites and text, when the
 * HALTZ_GPU_LAYER_3D bit is on. gpu_3d.c does the rest:
 *   - per frame, on the first draw after the 3D state changed (key: state pointer and
 *     s->g3d.gen): transform, light, cull, clip against the near plane, project, and sort the
 *     visible triangles by top row. At most HALTZ_GPU_3D_POOL_TRIS triangles are kept (plus
 *     what clipping adds, up to HALTZ_GPU_3D_CLIP_EXTRA); the rest are counted as drops.
 *   - per call: clear a depth buffer for the rectangle, draw every visible triangle that
 *     touches it, clipped to the rectangle and the viewport.
 * One renderer at a time (static working memory); not reentrant.
 */
#ifndef HALTZ_GPU_3D_H
#define HALTZ_GPU_3D_H

#include <stdint.h>

#include "gpu_state.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GPU_3D_STRIP_H 16 /* most rows one gpu_3d_draw call may cover (depth buffer height) */

/*
 * Draw the 3D layer into out, palette indices, for the screen rectangle (x, y, w, h).
 * The rectangle must lie on screen with 1 <= h <= GPU_3D_STRIP_H. out points at the pixel
 * for (x, y); stride = elements per out row (>= w). Writes only pixels a triangle covers
 * (texel 0 of a TEXTURE material is transparent and not written); leaves the others as
 * they are, so what was composed below shows through.
 */
void gpu_3d_draw(const gpu_state_t *s, int x, int y, int w, int h, uint8_t *out, int stride);

/* From the last prepared frame: triangles drawn, and the drop counter (wraps). */
void gpu_3d_stats(uint16_t *tris, uint16_t *drops);

/* Forget the cached frame, so the next draw prepares again (tests). */
void gpu_3d_invalidate(void);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_GPU_3D_H */
