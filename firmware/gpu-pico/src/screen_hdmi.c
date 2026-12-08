#include "screen_hdmi.h"

#include <string.h>

#include "hardware/sync.h"
#include "pico/stdlib.h"

#include "gpu_render.h"
#include "hdmi.h"
#include "tft.h"

#define W HALTZ_GPU_SCREEN_W
#define H HALTZ_GPU_SCREEN_H
#define MIRROR_ROWS GPU_CELL /* one row of cells per TFT strip */

_Static_assert(W == HDMI_PIC_W && H == HDMI_PIC_H, "the picture is the HDMI picture");

static uint8_t s_fb[2][H][W] __attribute__((aligned(4)));
static int s_front; /* the buffer on HDMI; core 1 draws the other */

static gpu_rect_t s_prev[GPU_MAX_RECTS + 1]; /* the last job's rectangles */
static int s_prev_n;

static uint16_t s_pal_shown[HALTZ_GPU_PALETTE_SIZE]; /* palette on screen (for the mirror) */
static uint64_t s_mirror_dirty[GPU_CELLS_Y];          /* cells the TFT still has to get */
static uint16_t s_strip[W * MIRROR_ROWS];
static volatile bool s_mirror_on = true;
static volatile bool s_mirror_all_req; /* core 0 asks core 1 to resend everything */

bool screen_hdmi_start(const gpu_state_t *s) {
    memset(s_fb, 0, sizeof(s_fb));
    s_front = 0;
    s_prev_n = 0;
    memcpy(s_pal_shown, s->palette, sizeof(s_pal_shown));
    return hdmi_init(&s_fb[0][0][0], s->palette);
}

static void mirror_mark(const gpu_rect_t *r) {
    int c0 = r->x / GPU_CELL, c1 = (r->x + r->w - 1) / GPU_CELL;
    int r0 = r->y / GPU_CELL, r1 = (r->y + r->h - 1) / GPU_CELL;
    uint64_t bits = ((c1 - c0 + 1) >= 64 ? ~0ull : ((1ull << (c1 - c0 + 1)) - 1u)) << c0;
    for (int row = r0; row <= r1; row++) {
        s_mirror_dirty[row] |= bits;
    }
}

static void mirror_mark_all(void) {
    gpu_rect_t all = {0, 0, W, H};
    mirror_mark(&all);
}

static void draw(const gpu_state_t *s, int buf, const gpu_rect_t *rects, int n, bool blink_on) {
    for (int i = 0; i < n; i++) {
        const gpu_rect_t *r = &rects[i];
        if (r->w > 0 && r->h > 0) {
            gpu_render_rect_idx(s, r->x, r->y, r->w, r->h, blink_on, &s_fb[buf][r->y][r->x], W);
        }
    }
}

uint32_t screen_hdmi_job(const gpu_state_t *s, const gpu_rect_t *rects, int n, bool blink_on) {
    int back = s_front ^ 1;
    uint32_t t0 = time_us_32();
    /* The back buffer last got the job before the previous one: bring the previous job's
     * rectangles up to date too (overlaps are only drawn twice). */
    draw(s, back, s_prev, s_prev_n, blink_on);
    draw(s, back, rects, n, blink_on);
    uint32_t us = time_us_32() - t0;

    bool new_palette = memcmp(s_pal_shown, s->palette, sizeof(s_pal_shown)) != 0;
    hdmi_show(&s_fb[back][0][0], new_palette ? s->palette : NULL);
    hdmi_wait_vblank();
    s_front = back;

    if (new_palette) {
        memcpy(s_pal_shown, s->palette, sizeof(s_pal_shown));
        mirror_mark_all();
    }
    for (int i = 0; i < n; i++) {
        mirror_mark(&rects[i]);
    }
    memcpy(s_prev, rects, (size_t)n * sizeof(rects[0]));
    s_prev_n = n;
    return us;
}

bool screen_hdmi_mirror_step(void) {
    if (!s_mirror_on) {
        return false;
    }
    if (s_mirror_all_req) {
        s_mirror_all_req = false;
        mirror_mark_all();
    }
    for (int row = 0; row < GPU_CELLS_Y; row++) {
        uint64_t m = s_mirror_dirty[row];
        if (m == 0) {
            continue;
        }
        int c0 = __builtin_ctzll(m), c1 = 63 - __builtin_clzll(m);
        int x = c0 * GPU_CELL, w = (c1 - c0 + 1) * GPU_CELL, y = row * GPU_CELL;
        const uint8_t(*fb)[W] = s_fb[s_front];
        uint16_t *out = s_strip;
        for (int r = 0; r < MIRROR_ROWS; r++) {
            const uint8_t *src = &fb[y + r][x];
            for (int i = 0; i < w; i++) {
                *out++ = s_pal_shown[src[i]];
            }
        }
        s_mirror_dirty[row] = 0;
        tft_begin_rect(x, y, w, MIRROR_ROWS);
        tft_send(s_strip, (size_t)w * MIRROR_ROWS);
        tft_end_rect(); /* waits for the DMA: s_strip is free again */
        return true;
    }
    return false;
}

void screen_hdmi_mirror_enable(bool on) {
    if (on && !s_mirror_on) {
        s_mirror_all_req = true; /* the TFT missed everything while off */
    }
    s_mirror_on = on;
    __sev(); /* wake core 1 if it waits for work */
}

bool screen_hdmi_mirror_enabled(void) {
    return s_mirror_on;
}
