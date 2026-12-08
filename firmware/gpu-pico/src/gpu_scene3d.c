/*
 * The GPU's own 3D demo (docs/gpu-hdmi-3d-v1.md section 9, bring-up step 4): a field of 16
 * spinning cubes, 4 smooth balls circling above them, a checked floor and a sky in the
 * bitmap layer, with a text line on top. About 1,150 triangles before culling, so the
 * console's statistics show what the 3D renderer costs on the board. Started with console
 * key '3' (only before the CPU has said HELLO). Every change goes through gpu_state_apply(),
 * like the S3's commands.
 */
#include <math.h>
#include <string.h>

#include "gpu_scenes.h"
#include "gpu_scene3d_meshes.h"

#define N_CUBES 16
#define N_BALLS 4
#define OBJ_FLOOR 0
#define OBJ_CUBE0 1
#define OBJ_BALL0 (OBJ_CUBE0 + N_CUBES)
#define TWO_PI 6.28318531f

static haltz_gpu_cmd_t g_cmd;

static void apply(gpu_state_t *s) {
    gpu_state_apply(s, &g_cmd);
}

static uint16_t rgb(float r, float g, float b) {
    return HALTZ_GPU_RGB565((unsigned)(r > 255.0f ? 255.0f : r), (unsigned)(g > 255.0f ? 255.0f : g),
                            (unsigned)(b > 255.0f ? 255.0f : b));
}

/* Palette 64-127: four ramps of 16 (red, green, blue, yellow), dark to bright; 129-130 floor;
 * 132-143 sky. */
static void load_palette(gpu_state_t *s) {
    static const float base[4][3] = {{255, 60, 40}, {60, 220, 80}, {60, 120, 255}, {255, 220, 60}};
    uint16_t pal[80];
    for (int r = 0; r < 4; r++) {
        for (int i = 0; i < 16; i++) {
            float k = 0.12f + 0.88f * (float)i / 15.0f;
            pal[r * 16 + i] = rgb(base[r][0] * k, base[r][1] * k, base[r][2] * k);
        }
    }
    pal[64] = 0;
    pal[65] = rgb(40, 70, 50);
    pal[66] = rgb(150, 190, 140);
    pal[67] = 0;
    for (int i = 0; i < 12; i++) { /* sky, dark blue at the top to pale at the horizon */
        float k = (float)i / 11.0f;
        pal[68 + i] = rgb(20 + 120 * k, 40 + 150 * k, 90 + 150 * k);
    }
    g_cmd.type = HALTZ_MSG_GPU_PALETTE;
    g_cmd.u.palette.first = 64;
    g_cmd.u.palette.count = 80;
    memcpy(g_cmd.u.palette.colors, pal, sizeof(pal));
    apply(s);
}

static void material(gpu_state_t *s, uint8_t id, uint8_t kind, uint8_t colour, uint8_t shades,
                     uint8_t pattern) {
    g_cmd.type = HALTZ_MSG_GPU_3D_MATERIAL;
    g_cmd.u.g3d_material = (haltz_gpu_3d_material_t){id, kind, colour, shades, pattern, 0};
    apply(s);
}

static void mesh(gpu_state_t *s, uint8_t id, const haltz_gpu_3d_vertex_t *v, int nv,
                 const haltz_gpu_3d_triangle_t *t, int nt) {
    g_cmd.type = HALTZ_MSG_GPU_3D_MESH;
    g_cmd.u.g3d_mesh = (haltz_gpu_3d_mesh_t){id, (uint16_t)nv, (uint16_t)nt};
    apply(s);
    for (int i = 0; i < nv; i += HALTZ_GPU_3D_VERTS_MAX) {
        int n = nv - i < HALTZ_GPU_3D_VERTS_MAX ? nv - i : HALTZ_GPU_3D_VERTS_MAX;
        g_cmd.type = HALTZ_MSG_GPU_3D_VERTS;
        g_cmd.u.g3d_verts.mesh = id;
        g_cmd.u.g3d_verts.first = (uint16_t)i;
        g_cmd.u.g3d_verts.count = (uint8_t)n;
        memcpy(g_cmd.u.g3d_verts.v, &v[i], (size_t)n * sizeof(v[0]));
        apply(s);
    }
    for (int i = 0; i < nt; i += HALTZ_GPU_3D_TRIS_MAX) {
        int n = nt - i < HALTZ_GPU_3D_TRIS_MAX ? nt - i : HALTZ_GPU_3D_TRIS_MAX;
        g_cmd.type = HALTZ_MSG_GPU_3D_TRIS;
        g_cmd.u.g3d_tris.mesh = id;
        g_cmd.u.g3d_tris.first = (uint16_t)i;
        g_cmd.u.g3d_tris.count = (uint8_t)n;
        memcpy(g_cmd.u.g3d_tris.t, &t[i], (size_t)n * sizeof(t[0]));
        apply(s);
    }
}

static void object(gpu_state_t *s, uint8_t id, uint8_t mesh_id, int x, int y, int z,
                   uint16_t yaw, uint16_t pitch) {
    g_cmd.type = HALTZ_MSG_GPU_3D_OBJECT;
    g_cmd.u.g3d_object = (haltz_gpu_3d_object_t){id, mesh_id, HALTZ_GPU_3D_OBJ_VISIBLE,
                                                 (int16_t)x, (int16_t)y, (int16_t)z, yaw, pitch,
                                                 0, HALTZ_GPU_3D_SCALE_ONE};
    apply(s);
}

static void text(gpu_state_t *s, int col, int row, const char *str) {
    g_cmd.type = HALTZ_MSG_GPU_TEXT_PUT;
    haltz_gpu_text_put_t *m = &g_cmd.u.text_put;
    m->col = (uint8_t)col;
    m->row = (uint8_t)row;
    m->fg = HALTZ_COLOR_WHITE;
    m->bg = 0;
    m->count = (uint8_t)strlen(str);
    memcpy(m->chars, str, m->count);
    apply(s);
}

void gpu_scene_3d_init(gpu_state_t *s) {
    g_cmd.type = HALTZ_MSG_GPU_INIT;
    apply(s);
    load_palette(s);

    /* Floor texture: pattern 1, 8 x 8 checks of colours 1 and 2 (bank 8: 129, 130). */
    g_cmd.type = HALTZ_MSG_GPU_PATTERN_LOAD;
    g_cmd.u.pattern_load.index = 1;
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 8; x++) {
            int c = (((2 * x) / 8) ^ (y / 8)) ? 2 : 1;
            g_cmd.u.pattern_load.data[y * 8 + x] = (uint8_t)(c << 4 | c);
        }
    }
    apply(s);

    /* Sky: 12 bands in the bitmap layer, the top 120 rows. */
    for (int i = 0; i < 12; i++) {
        g_cmd.type = HALTZ_MSG_GPU_BMP_FILL;
        g_cmd.u.bmp_fill = (haltz_gpu_bmp_fill_t){0, (uint16_t)(i * 10), HALTZ_GPU_SCREEN_W, 10,
                                                  (uint8_t)(132 + i)};
        apply(s);
    }

    material(s, 0, HALTZ_GPU_3D_KIND_FLAT, 64, 16, 0);
    material(s, 1, HALTZ_GPU_3D_KIND_FLAT, 80, 16, 0);
    material(s, 2, HALTZ_GPU_3D_KIND_FLAT, 96, 16, 0);
    material(s, 3, HALTZ_GPU_3D_KIND_SMOOTH, 112, 16, 0);
    material(s, 4, HALTZ_GPU_3D_KIND_TEXTURE, 8, 0, 1);
    mesh(s, 0, demo_cube_verts, 24, demo_cube_tris, 12);
    mesh(s, 1, demo_ball_verts, 86, demo_ball_tris, 168);
    mesh(s, 2, demo_floor_verts, 169, demo_floor_tris, 288);

    g_cmd.type = HALTZ_MSG_GPU_3D_CAMERA;
    g_cmd.u.g3d_camera = (haltz_gpu_3d_camera_t){0, 110, -120, 0, (uint16_t)-2600, 0, 75, 16, 4000};
    apply(s);
    object(s, OBJ_FLOOR, 2, 0, -60, 420, 0, 0);
    gpu_scene_3d_step(s, 0);

    g_cmd.type = HALTZ_MSG_GPU_LAYERS;
    g_cmd.u.layers.mask = HALTZ_GPU_LAYER_BITMAP | HALTZ_GPU_LAYER_3D | HALTZ_GPU_LAYER_TEXT;
    apply(s);
    text(s, 1, 1, "HALTZ GPU 3D DEMO");
    text(s, 1, 28, "16 cubes, 4 balls, floor: 1152 triangles");
}

void gpu_scene_3d_step(gpu_state_t *s, uint32_t frame) {
    for (int i = 0; i < N_CUBES; i++) {
        int gx = i % 4, gz = i / 4;
        uint16_t yaw = (uint16_t)(frame * (uint32_t)(250 + 90 * (i % 3)) + (uint32_t)i * 4000u);
        uint16_t pitch = (uint16_t)(frame * (uint32_t)(120 + 60 * (i % 2)));
        object(s, (uint8_t)(OBJ_CUBE0 + i), 0, -240 + 160 * gx, -20, 240 + 160 * gz, yaw, pitch);
    }
    for (int i = 0; i < N_BALLS; i++) {
        float a = TWO_PI * ((float)frame / 240.0f + (float)i / (float)N_BALLS);
        int x = (int)(260.0f * cosf(a));
        int z = 480 + (int)(200.0f * sinf(a));
        int y = 70 + (int)(30.0f * sinf(3.0f * a));
        object(s, (uint8_t)(OBJ_BALL0 + i), 1, x, y, z, 0, 0);
    }
}
