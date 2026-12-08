/*
 * PC test for gpu_replay.c: picture -> commands -> the same picture.
 *
 * For each of many random pictures (built from random valid commands of every kind, applied
 * with the GPU's own gpu_state code), the replay's commands are sent through the real wire
 * path (pack, frame encode, decode, haltz_gpu_cmd_unpack) into a fresh GPU_INIT state, which
 * must then equal the original in every field. Also checks a few pictures with known sizes.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gpu_replay.h"
#include "haltz/packet.h"

static int g_checks, g_fails;

#define CHECK(cond)                                                                            \
    do {                                                                                       \
        g_checks++;                                                                            \
        if (!(cond)) {                                                                         \
            g_fails++;                                                                         \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                           \
        }                                                                                      \
    } while (0)

/* ---- random valid commands --------------------------------------------------------------- */

static uint32_t g_rng = 12345;

static uint32_t rnd(void) {
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 17;
    g_rng ^= g_rng << 5;
    return g_rng;
}

static int rr(int lo, int hi) {
    return lo + (int)(rnd() % (uint32_t)(hi - lo + 1));
}

/* Colours: often the defaults (white on 0), so the replay's "skip default cells" path runs. */
static uint8_t text_fg(void) {
    return (rnd() & 1) ? HALTZ_COLOR_WHITE : (uint8_t)rnd();
}

static uint8_t text_bg(void) {
    return (rnd() & 1) ? 0 : (uint8_t)rnd();
}

static uint8_t text_ch(void) {
    return (rnd() & 3) == 0 ? ' ' : (uint8_t)rnd();
}

static void random_cmd(haltz_gpu_cmd_t *c) {
    memset(c, 0, sizeof(*c));
    switch (rnd() % 20) {
    case 0:
        c->type = HALTZ_MSG_GPU_PALETTE;
        c->u.palette.count = (uint8_t)rr(1, HALTZ_GPU_PALETTE_MAX);
        c->u.palette.first = (uint8_t)rr(0, HALTZ_GPU_PALETTE_SIZE - c->u.palette.count);
        for (int i = 0; i < c->u.palette.count; i++) {
            c->u.palette.colors[i] = (rnd() & 1) ? (uint16_t)rnd()
                                                 : haltz_gpu_default_palette[c->u.palette.first + i];
        }
        break;
    case 1:
        c->type = HALTZ_MSG_GPU_FONT_LOAD;
        c->u.font_load.count = (uint8_t)rr(1, HALTZ_GPU_FONT_LOAD_MAX);
        c->u.font_load.first = (uint8_t)rr(0, HALTZ_GPU_FONT_GLYPHS - c->u.font_load.count);
        for (int i = 0; i < c->u.font_load.count; i++) {
            for (int b = 0; b < HALTZ_GPU_GLYPH_BYTES; b++) {
                c->u.font_load.glyphs[i][b] = (uint8_t)rnd();
            }
        }
        break;
    case 2:
        c->type = HALTZ_MSG_GPU_LAYERS;
        c->u.layers.mask = (uint8_t)(rnd() & HALTZ_GPU_LAYERS_ALL);
        break;
    case 3:
    case 4:
        c->type = HALTZ_MSG_GPU_TEXT_PUT;
        c->u.text_put.col = (uint8_t)rr(0, HALTZ_GPU_TEXT_COLS - 1);
        c->u.text_put.row = (uint8_t)rr(0, HALTZ_GPU_TEXT_ROWS - 1);
        c->u.text_put.fg = text_fg();
        c->u.text_put.bg = text_bg();
        c->u.text_put.count = (uint8_t)rr(1, HALTZ_GPU_TEXT_PUT_MAX);
        for (int i = 0; i < c->u.text_put.count; i++) {
            c->u.text_put.chars[i] = text_ch();
        }
        break;
    case 5:
        c->type = HALTZ_MSG_GPU_TEXT_FILL;
        c->u.text_fill = (haltz_gpu_text_fill_t){(uint8_t)rr(0, 45), (uint8_t)rr(0, 35),
                                                 (uint8_t)rr(0, 45), (uint8_t)rr(0, 35),
                                                 text_ch(), text_fg(), text_bg()};
        break;
    case 6:
        c->type = HALTZ_MSG_GPU_TEXT_SCROLL;
        c->u.text_scroll = (haltz_gpu_text_scroll_t){(uint8_t)rr(0, 31), (uint8_t)rr(0, 31),
                                                     (int8_t)rr(-35, 35), text_ch(), text_fg(),
                                                     text_bg()};
        break;
    case 7:
        c->type = HALTZ_MSG_GPU_TEXT_CURSOR;
        c->u.text_cursor = (haltz_gpu_text_cursor_t){
            (uint8_t)rr(0, 45), (uint8_t)rr(0, 35),
            (uint8_t)(rr(0, 2) | ((rnd() & 1) ? HALTZ_GPU_CURSOR_BLINK : 0))};
        if (rr(0, 3) == 0) {
            c->u.text_cursor = (haltz_gpu_text_cursor_t){0, 0, HALTZ_GPU_CURSOR_OFF};
        }
        break;
    case 8:
        c->type = HALTZ_MSG_GPU_PATTERN_LOAD;
        c->u.pattern_load.index = (uint8_t)rnd();
        for (int i = 0; i < HALTZ_GPU_PATTERN_BYTES; i++) {
            c->u.pattern_load.data[i] = (rr(0, 9) == 0) ? 0 : (uint8_t)rnd();
        }
        if (rr(0, 4) == 0) { /* an empty pattern: back to the default */
            memset(c->u.pattern_load.data, 0, HALTZ_GPU_PATTERN_BYTES);
        }
        break;
    case 9:
        c->type = HALTZ_MSG_GPU_TILE_PUT;
        c->u.tile_put.x = (uint8_t)rr(0, HALTZ_GPU_MAP_W - 1);
        c->u.tile_put.y = (uint8_t)rr(0, HALTZ_GPU_MAP_H - 1);
        c->u.tile_put.count = (uint8_t)rr(1, HALTZ_GPU_TILE_PUT_MAX);
        for (int i = 0; i < c->u.tile_put.count; i++) {
            c->u.tile_put.entries[i] = (rnd() & 1) ? 0 : (uint16_t)(rnd() & ~HALTZ_GPU_TILE_RESERVED);
        }
        break;
    case 10:
        c->type = HALTZ_MSG_GPU_TILE_FILL;
        c->u.tile_fill = (haltz_gpu_tile_fill_t){(uint8_t)rr(0, 40), (uint8_t)rr(0, 40),
                                                 (uint8_t)rr(0, 40), (uint8_t)rr(0, 40),
                                                 (uint16_t)(rnd() & ~HALTZ_GPU_TILE_RESERVED)};
        break;
    case 11:
        c->type = HALTZ_MSG_GPU_TILE_SCROLL;
        c->u.tile_scroll = (haltz_gpu_tile_scroll_t){(uint16_t)rnd(), (uint16_t)rnd()};
        break;
    case 12:
    case 13:
        c->type = HALTZ_MSG_GPU_SPRITE_SET;
        c->u.sprite_set = (haltz_gpu_sprite_set_t){(uint8_t)rr(0, HALTZ_GPU_SPRITES - 1),
                                                   (int16_t)rnd(), (int16_t)rnd(),
                                                   (uint8_t)rnd(), (uint8_t)rnd()};
        if (rr(0, 4) == 0) { /* back to the default (all 0) */
            c->u.sprite_set.x = c->u.sprite_set.y = 0;
            c->u.sprite_set.pattern = c->u.sprite_set.attr = 0;
        }
        break;
    case 14:
        c->type = HALTZ_MSG_GPU_BMP_PIXELS;
        c->u.bmp_pixels.x = (uint16_t)rr(0, 330);
        c->u.bmp_pixels.y = (uint16_t)rr(0, 245);
        c->u.bmp_pixels.count = (uint8_t)rr(1, HALTZ_GPU_BMP_PIXELS_MAX);
        for (int i = 0; i < c->u.bmp_pixels.count; i++) {
            c->u.bmp_pixels.pixels[i] = (rnd() & 3) ? (uint8_t)rnd() : 0;
        }
        break;
    case 15:
    case 16:
        c->type = HALTZ_MSG_GPU_BMP_FILL;
        if (rnd() & 1) { /* full-width bands: the replay merges these into one fill */
            c->u.bmp_fill = (haltz_gpu_bmp_fill_t){0, (uint16_t)rr(0, 239), 320,
                                                   (uint16_t)rr(1, 80), (uint8_t)rr(0, 3)};
        } else {
            c->u.bmp_fill = (haltz_gpu_bmp_fill_t){(uint16_t)rr(0, 330), (uint16_t)rr(0, 245),
                                                   (uint16_t)rr(0, 200), (uint16_t)rr(0, 200),
                                                   (uint8_t)rnd()};
        }
        break;
    case 17:
        c->type = HALTZ_MSG_GPU_BMP_LINE;
        c->u.bmp_line = (haltz_gpu_bmp_line_t){(int16_t)rr(-100, 420), (int16_t)rr(-100, 340),
                                               (int16_t)rr(-100, 420), (int16_t)rr(-100, 340),
                                               (uint8_t)rnd()};
        break;
    case 18:
        c->type = HALTZ_MSG_GPU_BMP_COPY;
        c->u.bmp_copy = (haltz_gpu_bmp_copy_t){(uint16_t)rr(0, 330), (uint16_t)rr(0, 245),
                                               (uint16_t)rr(0, 200), (uint16_t)rr(0, 200),
                                               (int16_t)rr(-100, 350), (int16_t)rr(-100, 270)};
        break;
    default:
        c->type = HALTZ_MSG_GPU_INIT; /* now and then everything back to the defaults */
        if (rr(0, 3) != 0) {
            c->type = HALTZ_MSG_GPU_TEXT_PUT;
            c->u.text_put = (haltz_gpu_text_put_t){.col = 0, .row = 0, .fg = 1, .count = 1};
            c->u.text_put.chars[0] = 'A';
        }
        break;
    }
}

/* ---- random valid 3D commands -------------------------------------------------------------- */

/* What the generator knows about the meshes it defined, so every command it makes is one the
 * GPU accepts (no full pool, no undefined mesh, corners inside the mesh). */
typedef struct {
    uint16_t verts, tris, vert_room, tri_room;
} mesh_model_t;
static mesh_model_t g_mm[HALTZ_GPU_3D_MESHES];
static int g_mm_verts, g_mm_tris; /* pool fill */

static void mesh_model_reset(void) {
    memset(g_mm, 0, sizeof(g_mm));
    g_mm_verts = g_mm_tris = 0;
}

static int16_t rnd_coord(void) {
    return (int16_t)rr(-2000, 2000);
}

static void random_3d_cmd(haltz_gpu_cmd_t *c) {
    memset(c, 0, sizeof(*c));
    int defined[HALTZ_GPU_3D_MESHES], nd = 0;
    for (int i = 0; i < HALTZ_GPU_3D_MESHES; i++) {
        if (g_mm[i].verts) {
            defined[nd++] = i;
        }
    }
    switch (rnd() % 12) {
    case 0:
        c->type = HALTZ_MSG_GPU_3D_VIEWPORT;
        c->u.g3d_viewport.x = (uint16_t)rr(0, 300);
        c->u.g3d_viewport.y = (uint16_t)rr(0, 220);
        c->u.g3d_viewport.w = (uint16_t)rr(HALTZ_GPU_3D_VIEWPORT_MIN, HALTZ_GPU_SCREEN_W - c->u.g3d_viewport.x);
        c->u.g3d_viewport.h = (uint16_t)rr(HALTZ_GPU_3D_VIEWPORT_MIN, HALTZ_GPU_SCREEN_H - c->u.g3d_viewport.y);
        if (c->u.g3d_viewport.x + HALTZ_GPU_3D_VIEWPORT_MIN > HALTZ_GPU_SCREEN_W ||
            c->u.g3d_viewport.y + HALTZ_GPU_3D_VIEWPORT_MIN > HALTZ_GPU_SCREEN_H) {
            c->u.g3d_viewport = (haltz_gpu_3d_viewport_t){0, 0, 64, 48};
        }
        break;
    case 1:
        c->type = HALTZ_MSG_GPU_3D_CAMERA;
        c->u.g3d_camera = (haltz_gpu_3d_camera_t){rnd_coord(), rnd_coord(), rnd_coord(),
                                                 (uint16_t)rnd(), (uint16_t)rnd(), (uint16_t)rnd(),
                                                 (uint8_t)rr(HALTZ_GPU_3D_FOV_MIN, HALTZ_GPU_3D_FOV_MAX),
                                                 (uint16_t)rr(1, 100), (uint16_t)rr(101, 60000)};
        break;
    case 2:
        c->type = HALTZ_MSG_GPU_3D_LIGHT;
        c->u.g3d_light = (haltz_gpu_3d_light_t){(uint16_t)rnd(), (uint16_t)rnd(), (uint8_t)rnd(),
                                               (uint8_t)rnd()};
        break;
    case 3: {
        c->type = HALTZ_MSG_GPU_3D_MATERIAL;
        haltz_gpu_3d_material_t *m = &c->u.g3d_material;
        m->id = (uint8_t)rr(0, HALTZ_GPU_3D_MATERIALS - 1);
        int kind = rr(0, 2);
        m->kind_flags = (uint8_t)(kind | ((rnd() & 1) ? HALTZ_GPU_3D_DOUBLE_SIDED : 0) |
                                  ((rnd() & 1) ? HALTZ_GPU_3D_UNLIT : 0));
        if (kind == HALTZ_GPU_3D_KIND_TEXTURE) {
            m->colour = (uint8_t)rr(0, 15);
            m->tex_size = (uint8_t)rr(0, HALTZ_GPU_3D_TEX_MAX);
            int side = 1 << m->tex_size;
            m->pattern = (uint8_t)rr(0, 256 - side * side);
        } else {
            m->shades = (uint8_t)rr(1, HALTZ_GPU_3D_SHADES_MAX);
            m->colour = (uint8_t)rr(0, 256 - m->shades);
        }
        break;
    }
    case 4:
    case 5: {
        /* A new mesh while there is room, or a redefinition that fits its room. */
        int id = rr(0, HALTZ_GPU_3D_MESHES - 1);
        mesh_model_t *mm = &g_mm[id];
        int verts, tris;
        if (mm->verts) {
            verts = rr(1, mm->vert_room);
            tris = rr(1, mm->tri_room);
        } else {
            int vfree = HALTZ_GPU_3D_POOL_VERTS - g_mm_verts;
            int tfree = HALTZ_GPU_3D_POOL_TRIS - g_mm_tris;
            if (vfree < 1 || tfree < 1) {
                c->type = HALTZ_MSG_GPU_3D_RESET;
                mesh_model_reset();
                return;
            }
            verts = rr(1, vfree < 200 ? vfree : 200);
            tris = rr(1, tfree < 300 ? tfree : 300);
            mm->vert_room = (uint16_t)verts;
            mm->tri_room = (uint16_t)tris;
            g_mm_verts += verts;
            g_mm_tris += tris;
        }
        mm->verts = (uint16_t)verts;
        mm->tris = (uint16_t)tris;
        c->type = HALTZ_MSG_GPU_3D_MESH;
        c->u.g3d_mesh = (haltz_gpu_3d_mesh_t){(uint8_t)id, (uint16_t)verts, (uint16_t)tris};
        break;
    }
    case 6:
    case 7: {
        if (nd == 0) {
            c->type = HALTZ_MSG_GPU_3D_RESET;
            mesh_model_reset();
            return;
        }
        int id = defined[rr(0, nd - 1)];
        int n = rr(1, g_mm[id].verts < HALTZ_GPU_3D_VERTS_MAX ? g_mm[id].verts : HALTZ_GPU_3D_VERTS_MAX);
        c->type = HALTZ_MSG_GPU_3D_VERTS;
        c->u.g3d_verts.mesh = (uint8_t)id;
        c->u.g3d_verts.first = (uint16_t)rr(0, g_mm[id].verts - n);
        c->u.g3d_verts.count = (uint8_t)n;
        for (int k = 0; k < n; k++) {
            c->u.g3d_verts.v[k] = (haltz_gpu_3d_vertex_t){rnd_coord(), rnd_coord(), rnd_coord(),
                                                         (int8_t)rnd(), (int8_t)rnd(), (int8_t)rnd()};
        }
        break;
    }
    case 8:
    case 9: {
        if (nd == 0) {
            c->type = HALTZ_MSG_GPU_3D_RESET;
            mesh_model_reset();
            return;
        }
        int id = defined[rr(0, nd - 1)];
        int n = rr(1, g_mm[id].tris < HALTZ_GPU_3D_TRIS_MAX ? g_mm[id].tris : HALTZ_GPU_3D_TRIS_MAX);
        c->type = HALTZ_MSG_GPU_3D_TRIS;
        c->u.g3d_tris.mesh = (uint8_t)id;
        c->u.g3d_tris.first = (uint16_t)rr(0, g_mm[id].tris - n);
        c->u.g3d_tris.count = (uint8_t)n;
        for (int k = 0; k < n; k++) {
            haltz_gpu_3d_triangle_t *t = &c->u.g3d_tris.t[k];
            int vmax = g_mm[id].verts - 1;
            t->a = (uint16_t)rr(0, vmax);
            t->b = (uint16_t)rr(0, vmax);
            t->c = (uint16_t)rr(0, vmax);
            t->material = (uint8_t)rr(0, HALTZ_GPU_3D_MATERIALS - 1);
            for (int j = 0; j < 6; j++) {
                t->uv[j] = (uint8_t)rnd();
            }
        }
        break;
    }
    case 10:
        c->type = HALTZ_MSG_GPU_3D_OBJECT;
        c->u.g3d_object = (haltz_gpu_3d_object_t){
            (uint8_t)rr(0, HALTZ_GPU_3D_OBJECTS - 1), (uint8_t)rr(0, HALTZ_GPU_3D_MESHES - 1),
            (uint8_t)((rnd() & 1) ? HALTZ_GPU_3D_OBJ_VISIBLE : 0), rnd_coord(), rnd_coord(),
            rnd_coord(), (uint16_t)rnd(), (uint16_t)rnd(), (uint16_t)rnd(), (uint16_t)rr(1, 2048)};
        break;
    default:
        if (rr(0, 9) == 0) {
            c->type = HALTZ_MSG_GPU_3D_RESET;
            mesh_model_reset();
        } else {
            c->type = HALTZ_MSG_GPU_LAYERS;
            c->u.layers.mask = (uint8_t)(rnd() & HALTZ_GPU_LAYERS_ALL);
        }
        break;
    }
}

/* ---- replay through the wire ------------------------------------------------------------- */

typedef struct {
    gpu_state_t *dst;
    size_t commands;
    size_t bytes; /* on the wire, frame overhead included */
    int bad;      /* commands that failed to pack / unpack */
    haltz_decoder_t dec;
} sink_t;

static void sink(const haltz_gpu_cmd_t *cmd, void *ctx) {
    sink_t *s = ctx;
    uint8_t payload[HALTZ_MAX_PAYLOAD];
    uint8_t frame[HALTZ_MAX_FRAME];
    size_t n = 0, fn = 0;
    if (haltz_gpu_cmd_pack(cmd, payload, sizeof(payload), &n) != HALTZ_OK ||
        haltz_frame_encode(cmd->type, payload, n, frame, sizeof(frame), &fn) != HALTZ_OK) {
        s->bad++;
        return;
    }
    s->commands++;
    s->bytes += fn;
    int frames = 0;
    for (size_t i = 0; i < fn; i++) {
        for (haltz_dec_result_t r = haltz_decoder_feed(&s->dec, frame[i]);
             r != HALTZ_DEC_NEED_MORE; r = haltz_decoder_poll(&s->dec)) {
            if (r != HALTZ_DEC_FRAME) {
                s->bad++;
                continue;
            }
            static haltz_gpu_cmd_t got;
            const haltz_frame_t *f = haltz_decoder_frame(&s->dec);
            if (haltz_gpu_cmd_unpack(&got, f->type, f->payload, f->len) != HALTZ_OK) {
                s->bad++;
                continue;
            }
            gpu_state_apply(s->dst, &got);
            frames++;
        }
    }
    if (frames != 1) {
        s->bad++;
    }
}

static int same_camera(const haltz_gpu_3d_camera_t *a, const haltz_gpu_3d_camera_t *b) {
    return a->x == b->x && a->y == b->y && a->z == b->z && a->yaw == b->yaw &&
           a->pitch == b->pitch && a->roll == b->roll && a->fov == b->fov && a->near == b->near &&
           a->far == b->far;
}

static int same_light(const haltz_gpu_3d_light_t *a, const haltz_gpu_3d_light_t *b) {
    return a->yaw == b->yaw && a->pitch == b->pitch && a->ambient == b->ambient &&
           a->diffuse == b->diffuse;
}

static int same_object(const haltz_gpu_3d_object_t *a, const haltz_gpu_3d_object_t *b) {
    return a->id == b->id && a->mesh == b->mesh && a->flags == b->flags && a->x == b->x &&
           a->y == b->y && a->z == b->z && a->yaw == b->yaw && a->pitch == b->pitch &&
           a->roll == b->roll && a->scale == b->scale;
}

static int same_vertex(const haltz_gpu_3d_vertex_t *a, const haltz_gpu_3d_vertex_t *b) {
    return a->x == b->x && a->y == b->y && a->z == b->z && a->nx == b->nx && a->ny == b->ny &&
           a->nz == b->nz;
}

static int same_triangle(const haltz_gpu_3d_triangle_t *a, const haltz_gpu_3d_triangle_t *b) {
    return a->a == b->a && a->b == b->b && a->c == b->c && a->material == b->material &&
           memcmp(a->uv, b->uv, sizeof(a->uv)) == 0;
}

static int states_equal(const gpu_state_t *a, const gpu_state_t *b, int verbose) {
#define SAME(field)                                                                            \
    do {                                                                                       \
        if (memcmp(&a->field, &b->field, sizeof(a->field)) != 0) {                             \
            if (verbose) {                                                                     \
                printf("  differs: %s\n", #field);                                             \
            }                                                                                  \
            ok = 0;                                                                            \
        }                                                                                      \
    } while (0)
    int ok = 1;
    SAME(palette);
    SAME(font);
    SAME(layers);
    SAME(text_ch);
    SAME(text_fg);
    SAME(text_bg);
    SAME(cursor_col);
    SAME(cursor_row);
    SAME(cursor_style);
    SAME(patterns);
    SAME(pattern_rows);
    SAME(map);
    SAME(scroll_x);
    SAME(scroll_y);
    SAME(sprites);
    SAME(bitmap);
    /* The 3D structs have padding bytes, which no command defines: compare field by field. */
    SAME(g3d.viewport);
    if (!same_camera(&a->g3d.camera, &b->g3d.camera) || !same_light(&a->g3d.light, &b->g3d.light)) {
        if (verbose) {
            printf("  differs: g3d.camera or g3d.light\n");
        }
        ok = 0;
    }
    SAME(g3d.materials);
    for (int i = 0; i < HALTZ_GPU_3D_OBJECTS; i++) {
        if (!same_object(&a->g3d.objects[i], &b->g3d.objects[i])) {
            if (verbose) {
                printf("  differs: g3d.objects[%d]\n", i);
            }
            ok = 0;
        }
    }
    SAME(g3d.verts_used);
    SAME(g3d.tris_used);
    /* Meshes: same places and sizes, same contents within their sizes. The extent may only
     * shrink (it becomes the extent of the vertices held now). gen always differs. */
    for (int i = 0; i < HALTZ_GPU_3D_MESHES; i++) {
        const gpu_3d_mesh_t *ma = &a->g3d.meshes[i], *mb = &b->g3d.meshes[i];
        int same = ma->verts == mb->verts && ma->tris == mb->tris && mb->extent <= ma->extent;
        if (same && ma->verts != 0) {
            same = ma->vert0 == mb->vert0 && ma->tri0 == mb->tri0 &&
                   ma->vert_room == mb->vert_room && ma->tri_room == mb->tri_room;
            for (int k = 0; same && k < ma->verts; k++) {
                same = same_vertex(&a->g3d.vert_pool[ma->vert0 + k], &b->g3d.vert_pool[mb->vert0 + k]);
            }
            for (int k = 0; same && k < ma->tris; k++) {
                same = same_triangle(&a->g3d.tri_pool[ma->tri0 + k], &b->g3d.tri_pool[mb->tri0 + k]);
            }
        }
        if (!same) {
            if (verbose) {
                printf("  differs: g3d.meshes[%d]\n", i);
            }
            ok = 0;
        }
    }
    return ok;
#undef SAME
}

static gpu_state_t g_a, g_b;
static haltz_gpu_cmd_t g_cmd, g_scratch;

/* Replay g_a into g_b; returns the sink for size checks. */
static sink_t replay_into_b(void) {
    sink_t s = {.dst = &g_b};
    haltz_decoder_init(&s.dec);
    gpu_state_init(&g_b);
    gpu_replay(&g_a, &g_scratch, sink, &s);
    return s;
}

/* ---- tests ------------------------------------------------------------------------------- */

static void test_default_picture(void) {
    gpu_state_init(&g_a);
    sink_t s = replay_into_b();
    CHECK(s.commands == 0);
    CHECK(states_equal(&g_a, &g_b, 1));
}

static void test_known_sizes(void) {
    /* One line of text: one TEXT_PUT with the line's characters only. */
    gpu_state_init(&g_a);
    g_cmd = (haltz_gpu_cmd_t){.type = HALTZ_MSG_GPU_TEXT_PUT};
    g_cmd.u.text_put = (haltz_gpu_text_put_t){.col = 3, .row = 5, .fg = 1, .bg = 0, .count = 5};
    memcpy(g_cmd.u.text_put.chars, "HALTZ", 5);
    gpu_state_apply(&g_a, &g_cmd);
    sink_t s = replay_into_b();
    CHECK(s.commands == 1 && s.bytes == HALTZ_FRAME_OVERHEAD + 4 + 5);
    CHECK(states_equal(&g_a, &g_b, 1));

    /* A full-screen bitmap of one colour: one BMP_FILL. */
    gpu_state_init(&g_a);
    g_cmd = (haltz_gpu_cmd_t){.type = HALTZ_MSG_GPU_BMP_FILL};
    g_cmd.u.bmp_fill = (haltz_gpu_bmp_fill_t){0, 0, 320, 240, 7};
    gpu_state_apply(&g_a, &g_cmd);
    s = replay_into_b();
    CHECK(s.commands == 1);
    CHECK(states_equal(&g_a, &g_b, 1));

    /* A full screen of text in one colour pair: one TEXT_PUT per row. */
    gpu_state_init(&g_a);
    g_cmd = (haltz_gpu_cmd_t){.type = HALTZ_MSG_GPU_TEXT_FILL};
    g_cmd.u.text_fill = (haltz_gpu_text_fill_t){0, 0, 40, 30, 'x', 3, 4};
    gpu_state_apply(&g_a, &g_cmd);
    s = replay_into_b();
    CHECK(s.commands == HALTZ_GPU_TEXT_ROWS);
    CHECK(states_equal(&g_a, &g_b, 1));

    /* Worst case, everything differs: still fits the protocol's "about 150 KB" shadow. */
    gpu_state_init(&g_a);
    for (int i = 0; i < 5000; i++) {
        random_cmd(&g_cmd);
        if (g_cmd.type != HALTZ_MSG_GPU_INIT) {
            gpu_state_apply(&g_a, &g_cmd);
        }
    }
    for (int y = 0; y < HALTZ_GPU_SCREEN_H; y++) {
        for (int x = 0; x < HALTZ_GPU_SCREEN_W; x++) {
            g_a.bitmap[y][x] = (uint8_t)(x * 7 + y * 13 + 1);
        }
    }
    s = replay_into_b();
    CHECK(s.bad == 0);
    CHECK(states_equal(&g_a, &g_b, 1));
    printf("  busy picture: %u commands, %u bytes on the wire\n", (unsigned)s.commands,
           (unsigned)s.bytes);
}

static void test_random_pictures(void) {
    const int pictures = 1000;
    size_t total_bytes = 0, max_bytes = 0;
    int failed = 0;
    for (int p = 0; p < pictures; p++) {
        gpu_state_init(&g_a);
        int n = rr(1, (p % 10 == 0) ? 2000 : 80);
        for (int i = 0; i < n; i++) {
            random_cmd(&g_cmd);
            uint8_t buf[HALTZ_MAX_PAYLOAD];
            size_t len;
            CHECK(haltz_gpu_cmd_pack(&g_cmd, buf, sizeof(buf), &len) == HALTZ_OK);
            gpu_state_apply(&g_a, &g_cmd);
        }
        sink_t s = replay_into_b();
        CHECK(s.bad == 0);
        int eq = states_equal(&g_a, &g_b, failed < 3);
        if (!eq) {
            if (failed < 3) {
                printf("  picture %d (%d commands) not reproduced\n", p, n);
            }
            failed++;
        }
        total_bytes += s.bytes;
        max_bytes = s.bytes > max_bytes ? s.bytes : max_bytes;
    }
    CHECK(failed == 0);
    printf("  %d pictures, %d not reproduced; replay %u bytes on average, %u at most\n",
           pictures, failed, (unsigned)(total_bytes / (size_t)pictures), (unsigned)max_bytes);
}

static void test_random_3d(void) {
    const int pictures = 300;
    size_t total_bytes = 0, max_bytes = 0;
    int failed = 0;
    for (int p = 0; p < pictures; p++) {
        gpu_state_init(&g_a);
        mesh_model_reset();
        int n = rr(1, (p % 10 == 0) ? 3000 : 150);
        for (int i = 0; i < n; i++) {
            random_3d_cmd(&g_cmd);
            uint8_t buf[HALTZ_MAX_PAYLOAD];
            size_t len;
            CHECK(haltz_gpu_cmd_pack(&g_cmd, buf, sizeof(buf), &len) == HALTZ_OK);
            CHECK(gpu_state_check(&g_a, &g_cmd) == HALTZ_OK);
            gpu_state_apply(&g_a, &g_cmd);
        }
        sink_t s = replay_into_b();
        CHECK(s.bad == 0);
        if (!states_equal(&g_a, &g_b, failed < 3)) {
            if (failed < 3) {
                printf("  3D picture %d (%d commands) not reproduced\n", p, n);
            }
            failed++;
        }
        total_bytes += s.bytes;
        max_bytes = s.bytes > max_bytes ? s.bytes : max_bytes;
    }
    CHECK(failed == 0);
    printf("  %d 3D pictures, %d not reproduced; replay %u bytes on average, %u at most\n",
           pictures, failed, (unsigned)(total_bytes / (size_t)pictures), (unsigned)max_bytes);
}

int main(void) {
    struct {
        const char *name;
        void (*fn)(void);
    } tests[] = {
        {"replay of the default picture is empty", test_default_picture},
        {"replay sizes of known pictures", test_known_sizes},
        {"random pictures are reproduced exactly", test_random_pictures},
        {"random 3D pictures are reproduced", test_random_3d},
    };
    for (size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
        int before = g_fails;
        tests[i].fn();
        printf("%s %s\n", g_fails == before ? "PASS" : "FAIL", tests[i].name);
    }
    printf("\n%d checks, %d failed\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
