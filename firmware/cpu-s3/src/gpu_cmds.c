/*
 * HALTZ CPU: the GPU drawing calls of gpu.h (protocol section 4). Each builds the command(s)
 * and hands them to gpu_cmd(), which checks, applies and sends them. Long runs (text, tiles,
 * palette, font, pixels) are split into as many messages as needed.
 *
 * Portable C (no ESP-IDF calls): the firmware links it with gpu.c, the PC simulator
 * (tools/hzsim) with its own gpu_cmd().
 */
#include <string.h>

#include "gpu.h"

haltz_err_t gpu_init_picture(void) {
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_INIT};
    return gpu_cmd(&c);
}

haltz_err_t gpu_backlight(uint8_t level) {
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_BACKLIGHT};
    c.u.backlight.level = level;
    return gpu_cmd(&c);
}

haltz_err_t gpu_layers(uint8_t mask) {
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_LAYERS};
    c.u.layers.mask = mask;
    return gpu_cmd(&c);
}

haltz_err_t gpu_palette(uint8_t first, const uint16_t *colors, size_t n) {
    if (n == 0) {
        return HALTZ_OK;
    }
    if (colors == NULL) {
        return HALTZ_ERR_ARG;
    }
    if (first + n > HALTZ_GPU_PALETTE_SIZE) {
        return HALTZ_ERR_BAD_VALUE;
    }
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_PALETTE};
    while (n > 0) {
        size_t k = n < HALTZ_GPU_PALETTE_MAX ? n : HALTZ_GPU_PALETTE_MAX;
        c.u.palette.first = first;
        c.u.palette.count = (uint8_t)k;
        memcpy(c.u.palette.colors, colors, k * sizeof(uint16_t));
        haltz_err_t err = gpu_cmd(&c);
        if (err != HALTZ_OK) {
            return err;
        }
        first = (uint8_t)(first + k);
        colors += k;
        n -= k;
    }
    return HALTZ_OK;
}

haltz_err_t gpu_text_put(uint8_t col, uint8_t row, uint8_t fg, uint8_t bg, const uint8_t *chars,
                         size_t n) {
    if (n == 0) {
        return HALTZ_OK;
    }
    if (chars == NULL) {
        return HALTZ_ERR_ARG;
    }
    if (col >= HALTZ_GPU_TEXT_COLS || row >= HALTZ_GPU_TEXT_ROWS) {
        return HALTZ_ERR_BAD_VALUE;
    }
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_TEXT_PUT};
    size_t pos = (size_t)row * HALTZ_GPU_TEXT_COLS + col;
    const size_t end = (size_t)HALTZ_GPU_TEXT_COLS * HALTZ_GPU_TEXT_ROWS;
    while (n > 0 && pos < end) {
        size_t k = n < HALTZ_GPU_TEXT_PUT_MAX ? n : HALTZ_GPU_TEXT_PUT_MAX;
        c.u.text_put.col = (uint8_t)(pos % HALTZ_GPU_TEXT_COLS);
        c.u.text_put.row = (uint8_t)(pos / HALTZ_GPU_TEXT_COLS);
        c.u.text_put.fg = fg;
        c.u.text_put.bg = bg;
        c.u.text_put.count = (uint8_t)k;
        memcpy(c.u.text_put.chars, chars, k);
        haltz_err_t err = gpu_cmd(&c);
        if (err != HALTZ_OK) {
            return err;
        }
        pos += k;
        chars += k;
        n -= k;
    }
    return HALTZ_OK;
}

haltz_err_t gpu_text_print(uint8_t col, uint8_t row, uint8_t fg, uint8_t bg, const char *s) {
    if (s == NULL) {
        return HALTZ_ERR_ARG;
    }
    return gpu_text_put(col, row, fg, bg, (const uint8_t *)s, strlen(s));
}

haltz_err_t gpu_text_fill(uint8_t col, uint8_t row, uint8_t w, uint8_t h, uint8_t ch, uint8_t fg,
                          uint8_t bg) {
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_TEXT_FILL};
    c.u.text_fill = (haltz_gpu_text_fill_t){col, row, w, h, ch, fg, bg};
    return gpu_cmd(&c);
}

haltz_err_t gpu_text_scroll(uint8_t top, uint8_t height, int8_t rows, uint8_t ch, uint8_t fg,
                            uint8_t bg) {
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_TEXT_SCROLL};
    c.u.text_scroll = (haltz_gpu_text_scroll_t){top, height, rows, ch, fg, bg};
    return gpu_cmd(&c);
}

haltz_err_t gpu_text_cursor(uint8_t col, uint8_t row, uint8_t style) {
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_TEXT_CURSOR};
    c.u.text_cursor = (haltz_gpu_text_cursor_t){col, row, style};
    return gpu_cmd(&c);
}

haltz_err_t gpu_font_load(uint8_t first, const uint8_t (*glyphs)[HALTZ_GPU_GLYPH_BYTES],
                          size_t n) {
    if (n == 0) {
        return HALTZ_OK;
    }
    if (glyphs == NULL) {
        return HALTZ_ERR_ARG;
    }
    if (first + n > HALTZ_GPU_FONT_GLYPHS) {
        return HALTZ_ERR_BAD_VALUE;
    }
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_FONT_LOAD};
    while (n > 0) {
        size_t k = n < HALTZ_GPU_FONT_LOAD_MAX ? n : HALTZ_GPU_FONT_LOAD_MAX;
        c.u.font_load.first = first;
        c.u.font_load.count = (uint8_t)k;
        memcpy(c.u.font_load.glyphs, glyphs, k * HALTZ_GPU_GLYPH_BYTES);
        haltz_err_t err = gpu_cmd(&c);
        if (err != HALTZ_OK) {
            return err;
        }
        first = (uint8_t)(first + k);
        glyphs += k;
        n -= k;
    }
    return HALTZ_OK;
}

haltz_err_t gpu_pattern_load(uint8_t index, const uint8_t data[HALTZ_GPU_PATTERN_BYTES]) {
    if (data == NULL) {
        return HALTZ_ERR_ARG;
    }
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_PATTERN_LOAD};
    c.u.pattern_load.index = index;
    memcpy(c.u.pattern_load.data, data, HALTZ_GPU_PATTERN_BYTES);
    return gpu_cmd(&c);
}

haltz_err_t gpu_tile_put(uint8_t x, uint8_t y, const uint16_t *entries, size_t n) {
    if (n == 0) {
        return HALTZ_OK;
    }
    if (entries == NULL) {
        return HALTZ_ERR_ARG;
    }
    if (x >= HALTZ_GPU_MAP_W || y >= HALTZ_GPU_MAP_H) {
        return HALTZ_ERR_BAD_VALUE;
    }
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_TILE_PUT};
    size_t pos = (size_t)y * HALTZ_GPU_MAP_W + x;
    const size_t end = (size_t)HALTZ_GPU_MAP_W * HALTZ_GPU_MAP_H;
    while (n > 0 && pos < end) {
        size_t k = n < HALTZ_GPU_TILE_PUT_MAX ? n : HALTZ_GPU_TILE_PUT_MAX;
        c.u.tile_put.x = (uint8_t)(pos % HALTZ_GPU_MAP_W);
        c.u.tile_put.y = (uint8_t)(pos / HALTZ_GPU_MAP_W);
        c.u.tile_put.count = (uint8_t)k;
        memcpy(c.u.tile_put.entries, entries, k * sizeof(uint16_t));
        haltz_err_t err = gpu_cmd(&c);
        if (err != HALTZ_OK) {
            return err;
        }
        pos += k;
        entries += k;
        n -= k;
    }
    return HALTZ_OK;
}

haltz_err_t gpu_tile_fill(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t entry) {
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_TILE_FILL};
    c.u.tile_fill = (haltz_gpu_tile_fill_t){x, y, w, h, entry};
    return gpu_cmd(&c);
}

haltz_err_t gpu_tile_scroll(uint16_t sx, uint16_t sy) {
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_TILE_SCROLL};
    c.u.tile_scroll = (haltz_gpu_tile_scroll_t){sx, sy};
    return gpu_cmd(&c);
}

haltz_err_t gpu_sprite_set(uint8_t id, int16_t x, int16_t y, uint8_t pattern, uint8_t attr) {
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_SPRITE_SET};
    c.u.sprite_set = (haltz_gpu_sprite_set_t){id, x, y, pattern, attr};
    return gpu_cmd(&c);
}

haltz_err_t gpu_bmp_pixels(uint16_t x, uint16_t y, const uint8_t *pixels, size_t n) {
    if (n == 0) {
        return HALTZ_OK;
    }
    if (pixels == NULL) {
        return HALTZ_ERR_ARG;
    }
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_BMP_PIXELS};
    while (n > 0 && x < HALTZ_GPU_SCREEN_W) { /* the rest would be clipped anyway */
        size_t k = n < HALTZ_GPU_BMP_PIXELS_MAX ? n : HALTZ_GPU_BMP_PIXELS_MAX;
        c.u.bmp_pixels.x = x;
        c.u.bmp_pixels.y = y;
        c.u.bmp_pixels.count = (uint8_t)k;
        memcpy(c.u.bmp_pixels.pixels, pixels, k);
        haltz_err_t err = gpu_cmd(&c);
        if (err != HALTZ_OK) {
            return err;
        }
        x = (uint16_t)(x + k);
        pixels += k;
        n -= k;
    }
    return HALTZ_OK;
}

haltz_err_t gpu_bmp_fill(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint8_t color) {
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_BMP_FILL};
    c.u.bmp_fill = (haltz_gpu_bmp_fill_t){x, y, w, h, color};
    return gpu_cmd(&c);
}

haltz_err_t gpu_bmp_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t color) {
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_BMP_LINE};
    c.u.bmp_line = (haltz_gpu_bmp_line_t){x0, y0, x1, y1, color};
    return gpu_cmd(&c);
}

haltz_err_t gpu_bmp_copy(uint16_t sx, uint16_t sy, uint16_t w, uint16_t h, int16_t dx,
                         int16_t dy) {
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_BMP_COPY};
    c.u.bmp_copy = (haltz_gpu_bmp_copy_t){sx, sy, w, h, dx, dy};
    return gpu_cmd(&c);
}

/* ---- 3D layer ---------------------------------------------------------------------------- */

haltz_err_t gpu3d_reset(void) {
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_3D_RESET};
    return gpu_cmd(&c);
}

haltz_err_t gpu3d_viewport(uint16_t x, uint16_t y, uint16_t w, uint16_t h) {
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_3D_VIEWPORT};
    c.u.g3d_viewport = (haltz_gpu_3d_viewport_t){x, y, w, h};
    return gpu_cmd(&c);
}

haltz_err_t gpu3d_camera(const haltz_gpu_3d_camera_t *camera) {
    if (camera == NULL) {
        return HALTZ_ERR_ARG;
    }
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_3D_CAMERA};
    c.u.g3d_camera = *camera;
    return gpu_cmd(&c);
}

haltz_err_t gpu3d_light(const haltz_gpu_3d_light_t *light) {
    if (light == NULL) {
        return HALTZ_ERR_ARG;
    }
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_3D_LIGHT};
    c.u.g3d_light = *light;
    return gpu_cmd(&c);
}

haltz_err_t gpu3d_material(const haltz_gpu_3d_material_t *material) {
    if (material == NULL) {
        return HALTZ_ERR_ARG;
    }
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_3D_MATERIAL};
    c.u.g3d_material = *material;
    return gpu_cmd(&c);
}

haltz_err_t gpu3d_mesh(uint8_t id, uint16_t verts, uint16_t tris) {
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_3D_MESH};
    c.u.g3d_mesh = (haltz_gpu_3d_mesh_t){id, verts, tris};
    return gpu_cmd(&c);
}

haltz_err_t gpu3d_verts(uint8_t mesh, uint16_t first, const haltz_gpu_3d_vertex_t *v, size_t n) {
    if (n == 0) {
        return HALTZ_OK;
    }
    if (v == NULL) {
        return HALTZ_ERR_ARG;
    }
    if (first + n > 0xFFFFu) {
        return HALTZ_ERR_BAD_VALUE;
    }
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_3D_VERTS};
    while (n > 0) {
        size_t k = n < HALTZ_GPU_3D_VERTS_MAX ? n : HALTZ_GPU_3D_VERTS_MAX;
        c.u.g3d_verts.mesh = mesh;
        c.u.g3d_verts.first = first;
        c.u.g3d_verts.count = (uint8_t)k;
        memcpy(c.u.g3d_verts.v, v, k * sizeof(*v));
        haltz_err_t err = gpu_cmd(&c);
        if (err != HALTZ_OK) {
            return err;
        }
        first = (uint16_t)(first + k);
        v += k;
        n -= k;
    }
    return HALTZ_OK;
}

haltz_err_t gpu3d_tris(uint8_t mesh, uint16_t first, const haltz_gpu_3d_triangle_t *t, size_t n) {
    if (n == 0) {
        return HALTZ_OK;
    }
    if (t == NULL) {
        return HALTZ_ERR_ARG;
    }
    if (first + n > 0xFFFFu) {
        return HALTZ_ERR_BAD_VALUE;
    }
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_3D_TRIS};
    while (n > 0) {
        size_t k = n < HALTZ_GPU_3D_TRIS_MAX ? n : HALTZ_GPU_3D_TRIS_MAX;
        c.u.g3d_tris.mesh = mesh;
        c.u.g3d_tris.first = first;
        c.u.g3d_tris.count = (uint8_t)k;
        memcpy(c.u.g3d_tris.t, t, k * sizeof(*t));
        haltz_err_t err = gpu_cmd(&c);
        if (err != HALTZ_OK) {
            return err;
        }
        first = (uint16_t)(first + k);
        t += k;
        n -= k;
    }
    return HALTZ_OK;
}

haltz_err_t gpu3d_object(const haltz_gpu_3d_object_t *object) {
    if (object == NULL) {
        return HALTZ_ERR_ARG;
    }
    haltz_gpu_cmd_t c = {.type = HALTZ_MSG_GPU_3D_OBJECT};
    c.u.g3d_object = *object;
    return gpu_cmd(&c);
}

haltz_err_t gpu3d_load_mesh(uint8_t id, const haltz_gpu_3d_vertex_t *v, size_t nv,
                            const haltz_gpu_3d_triangle_t *t, size_t nt) {
    if (nv == 0 || nt == 0 || nv > HALTZ_GPU_3D_POOL_VERTS || nt > HALTZ_GPU_3D_POOL_TRIS) {
        return HALTZ_ERR_BAD_VALUE;
    }
    haltz_err_t err = gpu3d_mesh(id, (uint16_t)nv, (uint16_t)nt);
    if (err == HALTZ_OK) {
        err = gpu3d_verts(id, 0, v, nv);
    }
    if (err == HALTZ_OK) {
        err = gpu3d_tris(id, 0, t, nt);
    }
    return err;
}
