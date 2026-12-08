#include "gpu_replay.h"

#include <stdbool.h>
#include <string.h>

typedef struct {
    haltz_gpu_cmd_t *c;
    gpu_replay_emit_fn emit;
    void *ctx;
} out_t;

static int mini(int a, int b) {
    return a < b ? a : b;
}

static void put(const out_t *o) {
    o->emit(o->c, o->ctx);
}

static bool text_cell_default(const gpu_state_t *s, int r, int c) {
    return s->text_ch[r][c] == ' ' && s->text_fg[r][c] == HALTZ_COLOR_WHITE &&
           s->text_bg[r][c] == 0;
}

static void replay_palette_font_layers(const gpu_state_t *s, const out_t *o) {
    haltz_gpu_cmd_t *c = o->c;
    if (memcmp(s->palette, haltz_gpu_default_palette, sizeof(s->palette)) != 0) {
        for (int first = 0; first < HALTZ_GPU_PALETTE_SIZE; first += HALTZ_GPU_PALETTE_MAX) {
            int n = mini(HALTZ_GPU_PALETTE_MAX, HALTZ_GPU_PALETTE_SIZE - first);
            c->type = HALTZ_MSG_GPU_PALETTE;
            c->u.palette.first = (uint8_t)first;
            c->u.palette.count = (uint8_t)n;
            memcpy(c->u.palette.colors, &s->palette[first], (size_t)n * sizeof(uint16_t));
            put(o);
        }
    }
    for (int first = 0; first < HALTZ_GPU_FONT_GLYPHS; first += HALTZ_GPU_FONT_LOAD_MAX) {
        int n = mini(HALTZ_GPU_FONT_LOAD_MAX, HALTZ_GPU_FONT_GLYPHS - first);
        size_t bytes = (size_t)n * HALTZ_GPU_GLYPH_BYTES;
        if (memcmp(s->font[first], haltz_gpu_default_font[first], bytes) != 0) {
            c->type = HALTZ_MSG_GPU_FONT_LOAD;
            c->u.font_load.first = (uint8_t)first;
            c->u.font_load.count = (uint8_t)n;
            memcpy(c->u.font_load.glyphs, s->font[first], bytes);
            put(o);
        }
    }
    if (s->layers != HALTZ_GPU_LAYERS_DEFAULT) {
        c->type = HALTZ_MSG_GPU_LAYERS;
        c->u.layers.mask = s->layers;
        put(o);
    }
}

static void replay_text(const gpu_state_t *s, const out_t *o) {
    haltz_gpu_cmd_t *c = o->c;
    for (int r = 0; r < HALTZ_GPU_TEXT_ROWS; r++) {
        int col = 0;
        while (col < HALTZ_GPU_TEXT_COLS) {
            if (text_cell_default(s, r, col)) {
                col++;
                continue;
            }
            /* A run of cells with the same colours, without default cells at its end. */
            int c0 = col, last = col;
            uint8_t fg = s->text_fg[r][c0], bg = s->text_bg[r][c0];
            while (col < HALTZ_GPU_TEXT_COLS && s->text_fg[r][col] == fg &&
                   s->text_bg[r][col] == bg) {
                if (!text_cell_default(s, r, col)) {
                    last = col;
                }
                col++;
            }
            c->type = HALTZ_MSG_GPU_TEXT_PUT;
            haltz_gpu_text_put_t *m = &c->u.text_put;
            m->col = (uint8_t)c0;
            m->row = (uint8_t)r;
            m->fg = fg;
            m->bg = bg;
            m->count = (uint8_t)(last - c0 + 1);
            memcpy(m->chars, &s->text_ch[r][c0], m->count);
            put(o);
        }
    }
    if (s->cursor_style != HALTZ_GPU_CURSOR_OFF || s->cursor_col != 0 || s->cursor_row != 0) {
        c->type = HALTZ_MSG_GPU_TEXT_CURSOR;
        c->u.text_cursor =
            (haltz_gpu_text_cursor_t){s->cursor_col, s->cursor_row, s->cursor_style};
        put(o);
    }
}

static void replay_tiles_sprites(const gpu_state_t *s, const out_t *o) {
    haltz_gpu_cmd_t *c = o->c;
    for (int i = 0; i < HALTZ_GPU_PATTERNS; i++) {
        const uint8_t *d = s->patterns[i];
        bool empty = true;
        for (int k = 0; k < HALTZ_GPU_PATTERN_BYTES && empty; k++) {
            empty = d[k] == 0;
        }
        if (!empty) {
            c->type = HALTZ_MSG_GPU_PATTERN_LOAD;
            c->u.pattern_load.index = (uint8_t)i;
            memcpy(c->u.pattern_load.data, d, HALTZ_GPU_PATTERN_BYTES);
            put(o);
        }
    }
    for (int y = 0; y < HALTZ_GPU_MAP_H; y++) {
        int x0 = 0, x1 = HALTZ_GPU_MAP_W - 1;
        while (x0 < HALTZ_GPU_MAP_W && s->map[y][x0] == 0) {
            x0++;
        }
        if (x0 == HALTZ_GPU_MAP_W) {
            continue;
        }
        while (s->map[y][x1] == 0) {
            x1--;
        }
        c->type = HALTZ_MSG_GPU_TILE_PUT;
        c->u.tile_put.x = (uint8_t)x0;
        c->u.tile_put.y = (uint8_t)y;
        c->u.tile_put.count = (uint8_t)(x1 - x0 + 1);
        memcpy(c->u.tile_put.entries, &s->map[y][x0], (size_t)(x1 - x0 + 1) * sizeof(uint16_t));
        put(o);
    }
    if (s->scroll_x != 0 || s->scroll_y != 0) {
        c->type = HALTZ_MSG_GPU_TILE_SCROLL;
        c->u.tile_scroll = (haltz_gpu_tile_scroll_t){s->scroll_x, s->scroll_y};
        put(o);
    }
    for (int i = 0; i < HALTZ_GPU_SPRITES; i++) {
        const gpu_sprite_t *sp = &s->sprites[i];
        if (sp->x != 0 || sp->y != 0 || sp->pattern != 0 || sp->attr != 0) {
            c->type = HALTZ_MSG_GPU_SPRITE_SET;
            c->u.sprite_set =
                (haltz_gpu_sprite_set_t){(uint8_t)i, sp->x, sp->y, sp->pattern, sp->attr};
            put(o);
        }
    }
}

static void replay_bitmap(const gpu_state_t *s, const out_t *o) {
    haltz_gpu_cmd_t *c = o->c;
    /* Rows of one colour become BMP_FILLs, merged downwards; other rows BMP_PIXELS.
     * The loop runs one row past the end to flush the last pending fill. */
    haltz_gpu_bmp_fill_t fill = {0};
    for (int y = 0; y <= HALTZ_GPU_SCREEN_H; y++) {
        int x0 = 0, x1 = HALTZ_GPU_SCREEN_W - 1;
        bool uniform = false, empty = true;
        const uint8_t *row = NULL;
        if (y < HALTZ_GPU_SCREEN_H) {
            row = s->bitmap[y];
            while (x0 < HALTZ_GPU_SCREEN_W && row[x0] == 0) {
                x0++;
            }
            empty = x0 == HALTZ_GPU_SCREEN_W;
            if (!empty) {
                while (row[x1] == 0) {
                    x1--;
                }
                uniform = true;
                for (int x = x0; x <= x1 && uniform; x++) {
                    uniform = row[x] == row[x0];
                }
            }
        }
        if (uniform && fill.h > 0 && fill.x == x0 && fill.w == x1 - x0 + 1 &&
            fill.color == row[x0] && fill.y + fill.h == y) {
            fill.h++;
            continue;
        }
        if (fill.h > 0) {
            c->type = HALTZ_MSG_GPU_BMP_FILL;
            c->u.bmp_fill = fill;
            put(o);
            fill.h = 0;
        }
        if (empty) {
            continue;
        }
        if (uniform) {
            fill = (haltz_gpu_bmp_fill_t){(uint16_t)x0, (uint16_t)y, (uint16_t)(x1 - x0 + 1), 1,
                                          row[x0]};
            continue;
        }
        for (int x = x0; x <= x1; x += HALTZ_GPU_BMP_PIXELS_MAX) {
            c->type = HALTZ_MSG_GPU_BMP_PIXELS;
            c->u.bmp_pixels.x = (uint16_t)x;
            c->u.bmp_pixels.y = (uint16_t)y;
            c->u.bmp_pixels.count = (uint8_t)mini(HALTZ_GPU_BMP_PIXELS_MAX, x1 - x + 1);
            memcpy(c->u.bmp_pixels.pixels, &row[x], c->u.bmp_pixels.count);
            put(o);
        }
    }
}

static bool material_default(const haltz_gpu_3d_material_t *m, int i) {
    return m->id == i && m->kind_flags == HALTZ_GPU_3D_KIND_FLAT &&
           m->colour == HALTZ_GPU_3D_DEF_COLOUR && m->shades == HALTZ_GPU_3D_DEF_SHADES &&
           m->pattern == 0 && m->tex_size == 0;
}

static bool object_default(const haltz_gpu_3d_object_t *b, int i) {
    return b->id == i && b->mesh == 0 && b->flags == 0 && b->x == 0 && b->y == 0 &&
           b->z == 0 && b->yaw == 0 && b->pitch == 0 && b->roll == 0 &&
           b->scale == HALTZ_GPU_3D_SCALE_ONE;
}

static void replay_3d_meshes(const gpu_3d_state_t *g, const out_t *o) {
    haltz_gpu_cmd_t *c = o->c;
    /* Allocation order = order of vert0 (both pools are filled at the same GPU_3D_MESH). */
    bool done[HALTZ_GPU_3D_MESHES] = {false};
    for (;;) {
        int next = -1;
        for (int i = 0; i < HALTZ_GPU_3D_MESHES; i++) {
            if (!done[i] && g->meshes[i].verts != 0 &&
                (next < 0 || g->meshes[i].vert0 < g->meshes[next].vert0)) {
                next = i;
            }
        }
        if (next < 0) {
            return;
        }
        done[next] = true;
        const gpu_3d_mesh_t *m = &g->meshes[next];
        c->type = HALTZ_MSG_GPU_3D_MESH;
        if (m->vert_room != m->verts || m->tri_room != m->tris) {
            c->u.g3d_mesh = (haltz_gpu_3d_mesh_t){(uint8_t)next, m->vert_room, m->tri_room};
            put(o);
        }
        c->u.g3d_mesh = (haltz_gpu_3d_mesh_t){(uint8_t)next, m->verts, m->tris};
        put(o);
        for (int k = 0; k < m->verts; k += HALTZ_GPU_3D_VERTS_MAX) {
            int n = mini(HALTZ_GPU_3D_VERTS_MAX, m->verts - k);
            c->type = HALTZ_MSG_GPU_3D_VERTS;
            c->u.g3d_verts.mesh = (uint8_t)next;
            c->u.g3d_verts.first = (uint16_t)k;
            c->u.g3d_verts.count = (uint8_t)n;
            memcpy(c->u.g3d_verts.v, &g->vert_pool[m->vert0 + k], (size_t)n * sizeof(c->u.g3d_verts.v[0]));
            put(o);
        }
        for (int k = 0; k < m->tris; k += HALTZ_GPU_3D_TRIS_MAX) {
            int n = mini(HALTZ_GPU_3D_TRIS_MAX, m->tris - k);
            c->type = HALTZ_MSG_GPU_3D_TRIS;
            c->u.g3d_tris.mesh = (uint8_t)next;
            c->u.g3d_tris.first = (uint16_t)k;
            c->u.g3d_tris.count = (uint8_t)n;
            memcpy(c->u.g3d_tris.t, &g->tri_pool[m->tri0 + k], (size_t)n * sizeof(c->u.g3d_tris.t[0]));
            put(o);
        }
    }
}

static void replay_3d(const gpu_state_t *s, const out_t *o) {
    const gpu_3d_state_t *g = &s->g3d;
    haltz_gpu_cmd_t *c = o->c;
    const haltz_gpu_3d_viewport_t *v = &g->viewport;
    if (v->x != 0 || v->y != 0 || v->w != HALTZ_GPU_SCREEN_W || v->h != HALTZ_GPU_SCREEN_H) {
        c->type = HALTZ_MSG_GPU_3D_VIEWPORT;
        c->u.g3d_viewport = *v;
        put(o);
    }
    const haltz_gpu_3d_camera_t *cam = &g->camera;
    if (cam->x != 0 || cam->y != 0 || cam->z != 0 || cam->yaw != 0 || cam->pitch != 0 ||
        cam->roll != 0 || cam->fov != HALTZ_GPU_3D_DEF_FOV ||
        cam->near != HALTZ_GPU_3D_DEF_NEAR || cam->far != HALTZ_GPU_3D_DEF_FAR) {
        c->type = HALTZ_MSG_GPU_3D_CAMERA;
        c->u.g3d_camera = *cam;
        put(o);
    }
    const haltz_gpu_3d_light_t *l = &g->light;
    if (l->yaw != HALTZ_GPU_3D_DEF_LIGHT_YAW || l->pitch != HALTZ_GPU_3D_DEF_LIGHT_PITCH ||
        l->ambient != HALTZ_GPU_3D_DEF_AMBIENT || l->diffuse != HALTZ_GPU_3D_DEF_DIFFUSE) {
        c->type = HALTZ_MSG_GPU_3D_LIGHT;
        c->u.g3d_light = *l;
        put(o);
    }
    for (int i = 0; i < HALTZ_GPU_3D_MATERIALS; i++) {
        if (!material_default(&g->materials[i], i)) {
            c->type = HALTZ_MSG_GPU_3D_MATERIAL;
            c->u.g3d_material = g->materials[i];
            c->u.g3d_material.id = (uint8_t)i;
            put(o);
        }
    }
    replay_3d_meshes(g, o);
    for (int i = 0; i < HALTZ_GPU_3D_OBJECTS; i++) {
        if (!object_default(&g->objects[i], i)) {
            c->type = HALTZ_MSG_GPU_3D_OBJECT;
            c->u.g3d_object = g->objects[i];
            c->u.g3d_object.id = (uint8_t)i;
            put(o);
        }
    }
}

void gpu_replay(const gpu_state_t *s, haltz_gpu_cmd_t *scratch, gpu_replay_emit_fn emit,
                void *ctx) {
    out_t o = {scratch, emit, ctx};
    replay_palette_font_layers(s, &o);
    replay_text(s, &o);
    replay_tiles_sprites(s, &o);
    replay_bitmap(s, &o);
    replay_3d(s, &o);
}
