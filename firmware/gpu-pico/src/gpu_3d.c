/*
 * GPU 3D layer renderer: placeholder until the rasteriser is written (gpu_3d.h has the
 * contract). Draws nothing.
 */
#include "gpu_3d.h"

void gpu_3d_draw(const gpu_state_t *s, int x, int y, int w, int h, uint8_t *out, int stride) {
    (void)s;
    (void)x;
    (void)y;
    (void)w;
    (void)h;
    (void)out;
    (void)stride;
}

void gpu_3d_stats(uint16_t *tris, uint16_t *drops) {
    if (tris) {
        *tris = 0;
    }
    if (drops) {
        *drops = 0;
    }
}

void gpu_3d_invalidate(void) {}
