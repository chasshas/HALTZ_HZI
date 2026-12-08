/*
 * PC tests for the 3D renderer (gpu_3d.c).
 *   ./gpu_3d_tests [png_dir]
 *
 * The 3D state is written directly (gpu_state_init, then s->g3d fields and a fresh gen), so these
 * tests don't depend on the 3D messages in gpu_state.c.
 *
 * The reference renderer below is independent of gpu_3d.c: double precision, the rotation
 * written out in closed form, and per pixel a ray from the eye through the pixel centre
 * intersected with every triangle (the hit's z is its depth; hits closer than near don't count,
 * which is what near-plane clipping does). It shares only the conventions of the spec
 * (docs/gpu-hdmi-3d-v1.md section 5) and the projection (focal length from the horizontal fov
 * and the viewport width, centre of the viewport).
 */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "gpu_3d.h"
#include "gpu_state.h"

#define W HALTZ_GPU_SCREEN_W
#define H HALTZ_GPU_SCREEN_H

static gpu_state_t g_s;
static uint8_t g_fb[H][W];
static uint8_t g_fb2[H][W];
static int g_fail;
static const char *g_png_dir;

#define CHECK(cond, ...)                                                                           \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            g_fail++;                                                                              \
            printf("  FAIL %s:%d: ", __FILE__, __LINE__);                                          \
            printf(__VA_ARGS__);                                                                   \
            printf("\n");                                                                          \
        }                                                                                          \
    } while (0)

/* ---- random numbers ---------------------------------------------------------------------- */

static uint32_t g_rng = 1;

static uint32_t rnd(void) {
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 17;
    g_rng ^= g_rng << 5;
    return g_rng;
}

static int rnd_range(int lo, int hi) { /* inclusive */
    return lo + (int)(rnd() % (uint32_t)(hi - lo + 1));
}

/* ---- scene building ---------------------------------------------------------------------- */

static uint32_t g_gen = 1000;

static void touch(void) {
    g_s.g3d.gen = ++g_gen;
}

static void scene_reset(void) {
    gpu_state_init(&g_s);
    gpu_3d_state_t *g = &g_s.g3d;
    g->viewport = (haltz_gpu_3d_viewport_t){0, 0, W, H};
    g->camera = (haltz_gpu_3d_camera_t){0, 0, 0, 0, 0, 0, HALTZ_GPU_3D_DEF_FOV,
                                        HALTZ_GPU_3D_DEF_NEAR, HALTZ_GPU_3D_DEF_FAR};
    g->light = (haltz_gpu_3d_light_t){HALTZ_GPU_3D_DEF_LIGHT_YAW, HALTZ_GPU_3D_DEF_LIGHT_PITCH,
                                      HALTZ_GPU_3D_DEF_AMBIENT, HALTZ_GPU_3D_DEF_DIFFUSE};
    for (int i = 0; i < HALTZ_GPU_3D_MATERIALS; i++) {
        g->materials[i] = (haltz_gpu_3d_material_t){(uint8_t)i, HALTZ_GPU_3D_KIND_FLAT,
                                                    HALTZ_GPU_3D_DEF_COLOUR,
                                                    HALTZ_GPU_3D_DEF_SHADES, 0, 0};
    }
    touch();
}

static void material(int id, uint8_t kind_flags, uint8_t colour, uint8_t shades, uint8_t pattern,
                     uint8_t tex_size) {
    g_s.g3d.materials[id] =
        (haltz_gpu_3d_material_t){(uint8_t)id, kind_flags, colour, shades, pattern, tex_size};
}

static void object(int id, int mesh, int x, int y, int z, int yaw, int pitch, int roll,
                   int scale) {
    g_s.g3d.objects[id] = (haltz_gpu_3d_object_t){
        (uint8_t)id, (uint8_t)mesh, HALTZ_GPU_3D_OBJ_VISIBLE, (int16_t)x, (int16_t)y, (int16_t)z,
        (uint16_t)yaw, (uint16_t)pitch, (uint16_t)roll, (uint16_t)scale};
}

static void camera(int x, int y, int z, int yaw, int pitch, int roll, int fov, int near,
                   int far) {
    g_s.g3d.camera = (haltz_gpu_3d_camera_t){(int16_t)x, (int16_t)y, (int16_t)z, (uint16_t)yaw,
                                             (uint16_t)pitch, (uint16_t)roll, (uint8_t)fov,
                                             (uint16_t)near, (uint16_t)far};
}

/* mesh builder */
static haltz_gpu_3d_vertex_t mb_v[HALTZ_GPU_3D_POOL_VERTS];
static haltz_gpu_3d_triangle_t mb_t[HALTZ_GPU_3D_POOL_TRIS];
static int mb_nv, mb_nt;

static void mb_begin(void) {
    mb_nv = mb_nt = 0;
}

static int mb_vert(int x, int y, int z, int nx, int ny, int nz) {
    mb_v[mb_nv] = (haltz_gpu_3d_vertex_t){(int16_t)x, (int16_t)y, (int16_t)z,
                                          (int8_t)nx, (int8_t)ny, (int8_t)nz};
    return mb_nv++;
}

static void mb_tri(int a, int b, int c, int mat, int ua, int va, int ub, int vb, int uc, int vc) {
    mb_t[mb_nt++] = (haltz_gpu_3d_triangle_t){
        (uint16_t)a, (uint16_t)b, (uint16_t)c, (uint8_t)mat,
        {(uint8_t)ua, (uint8_t)va, (uint8_t)ub, (uint8_t)vb, (uint8_t)uc, (uint8_t)vc}};
}

/* Orient every triangle so its front faces away from (out = true) or towards the origin. */
static void mb_orient(bool out) {
    for (int i = 0; i < mb_nt; i++) {
        haltz_gpu_3d_triangle_t *t = &mb_t[i];
        const haltz_gpu_3d_vertex_t *a = &mb_v[t->a], *b = &mb_v[t->b], *c = &mb_v[t->c];
        double e1[3] = {b->x - a->x, b->y - a->y, b->z - a->z};
        double e2[3] = {c->x - a->x, c->y - a->y, c->z - a->z};
        double n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2],
                       e1[0] * e2[1] - e1[1] * e2[0]};
        double m[3] = {a->x + b->x + c->x, a->y + b->y + c->y, a->z + b->z + c->z};
        double d = n[0] * m[0] + n[1] * m[1] + n[2] * m[2];
        if ((d < 0) == out) {
            uint16_t s = t->b;
            t->b = t->c;
            t->c = s;
            uint8_t u = t->uv[2], v = t->uv[3];
            t->uv[2] = t->uv[4];
            t->uv[3] = t->uv[5];
            t->uv[4] = u;
            t->uv[5] = v;
        }
    }
}

/* Put the built mesh into the pools as mesh id (bump allocation, like gpu_state.c). */
static void mb_commit(int id) {
    gpu_3d_state_t *g = &g_s.g3d;
    if (g->verts_used + mb_nv > HALTZ_GPU_3D_POOL_VERTS ||
        g->tris_used + mb_nt > HALTZ_GPU_3D_POOL_TRIS) {
        printf("  test bug: pools full\n");
        exit(2);
    }
    gpu_3d_mesh_t *m = &g->meshes[id];
    m->verts = (uint16_t)mb_nv;
    m->tris = (uint16_t)mb_nt;
    m->vert0 = g->verts_used;
    m->tri0 = g->tris_used;
    m->vert_room = (uint16_t)mb_nv;
    m->tri_room = (uint16_t)mb_nt;
    int ext = 0;
    for (int i = 0; i < mb_nv; i++) {
        int c[3] = {abs(mb_v[i].x), abs(mb_v[i].y), abs(mb_v[i].z)};
        for (int k = 0; k < 3; k++) {
            ext = c[k] > ext ? c[k] : ext;
        }
    }
    m->extent = (uint16_t)ext;
    memcpy(&g->vert_pool[m->vert0], mb_v, (size_t)mb_nv * sizeof(mb_v[0]));
    memcpy(&g->tri_pool[m->tri0], mb_t, (size_t)mb_nt * sizeof(mb_t[0]));
    g->verts_used = (uint16_t)(g->verts_used + mb_nv);
    g->tris_used = (uint16_t)(g->tris_used + mb_nt);
}

/* A quad a-b-c-d (clockwise from the front) as two triangles with uv corners. */
static void mb_quad(int a, int b, int c, int d, int mat, int u0, int v0, int u1, int v1) {
    mb_tri(a, b, c, mat, u0, v1, u0, v0, u1, v0);
    mb_tri(a, c, d, mat, u0, v1, u1, v0, u1, v1);
}

static void mb_cube(int r, int mat_base) {
    int v[8];
    for (int i = 0; i < 8; i++) {
        v[i] = mb_vert(i & 1 ? r : -r, i & 2 ? r : -r, i & 4 ? r : -r, 0, 0, 0);
    }
    static const int f[6][4] = {{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4},
                                {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}};
    for (int i = 0; i < 6; i++) {
        mb_quad(v[f[i][0]], v[f[i][1]], v[f[i][2]], v[f[i][3]], mat_base + i, 0, 0, 255, 255);
    }
}

static void mb_sphere(int r, int rings, int segs, int mat) {
    int top = mb_vert(0, r, 0, 0, 127, 0);
    int first = mb_nv;
    for (int i = 1; i < rings; i++) {
        double th = M_PI * i / rings;
        for (int j = 0; j < segs; j++) {
            double ph = 2 * M_PI * j / segs;
            double x = sin(th) * cos(ph), y = cos(th), z = sin(th) * sin(ph);
            mb_vert((int)lround(x * r), (int)lround(y * r), (int)lround(z * r),
                    (int)lround(x * 127), (int)lround(y * 127), (int)lround(z * 127));
        }
    }
    int bot = mb_vert(0, -r, 0, 0, -127, 0);
    for (int j = 0; j < segs; j++) {
        int j1 = (j + 1) % segs;
        mb_tri(top, first + j, first + j1, mat, 0, 0, 0, 0, 0, 0);
        int lb = first + (rings - 2) * segs;
        mb_tri(bot, lb + j1, lb + j, mat, 0, 0, 0, 0, 0, 0);
    }
    for (int i = 0; i < rings - 2; i++) {
        for (int j = 0; j < segs; j++) {
            int j1 = (j + 1) % segs;
            int a = first + i * segs + j, b = first + i * segs + j1;
            int c = first + (i + 1) * segs + j1, d = first + (i + 1) * segs + j;
            mb_tri(a, b, c, mat, 0, 0, 0, 0, 0, 0);
            mb_tri(a, c, d, mat, 0, 0, 0, 0, 0, 0);
        }
    }
    mb_orient(true);
}

/* ---- rendering --------------------------------------------------------------------------- */

static void fb_fill(uint8_t (*fb)[W], uint8_t c) {
    memset(fb, c, sizeof(g_fb));
}

/* The way the compositor will call it: one call per 16-row strip, the whole width. */
static void render(uint8_t (*fb)[W], uint8_t bg) {
    fb_fill(fb, bg);
    for (int y = 0; y < H; y += GPU_3D_STRIP_H) {
        gpu_3d_draw(&g_s, 0, y, W, GPU_3D_STRIP_H, &fb[y][0], W);
    }
}

/* Odd-sized pieces: bands of 1..16 rows, each cut into pieces of random widths. */
static void render_pieces(uint8_t (*fb)[W], uint8_t bg) {
    fb_fill(fb, bg);
    int y = 0;
    while (y < H) {
        int h = rnd_range(1, GPU_3D_STRIP_H);
        h = y + h > H ? H - y : h;
        int x = 0;
        while (x < W) {
            int w = rnd_range(1, 97);
            w = x + w > W ? W - x : w;
            gpu_3d_draw(&g_s, x, y, w, h, &fb[y][x], W);
            x += w;
        }
        y += h;
    }
}

static int fb_diff(uint8_t (*a)[W], uint8_t (*b)[W]) {
    int n = 0;
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            n += a[y][x] != b[y][x];
        }
    }
    return n;
}

static uint16_t stat_tris(void) {
    uint16_t t, d;
    gpu_3d_stats(&t, &d);
    return t;
}

static uint16_t stat_drops(void) {
    uint16_t t, d;
    gpu_3d_stats(&t, &d);
    return d;
}

/* ---- PNG writer (stored deflate blocks, no zlib needed; as in test_render.c) -------------- */

static uint32_t crc_table[256];

static uint32_t crc32_update(uint32_t c, const uint8_t *p, size_t n) {
    if (crc_table[1] == 0) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t v = i;
            for (int k = 0; k < 8; k++) {
                v = (v & 1) ? 0xEDB88320u ^ (v >> 1) : v >> 1;
            }
            crc_table[i] = v;
        }
    }
    c = ~c;
    for (size_t i = 0; i < n; i++) {
        c = crc_table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    }
    return ~c;
}

static void be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static void chunk(FILE *f, const char *type, const uint8_t *data, uint32_t len) {
    uint8_t hdr[8];
    be32(hdr, len);
    memcpy(hdr + 4, type, 4);
    fwrite(hdr, 1, 8, f);
    if (len) {
        fwrite(data, 1, len, f);
    }
    uint32_t c = crc32_update(0, (const uint8_t *)type, 4);
    c = crc32_update(c, data, len);
    uint8_t t[4];
    be32(t, c);
    fwrite(t, 1, 4, f);
}

/* Write fb (palette indices through g_s.palette) as an RGB PNG, scaled up. */
static void write_png(uint8_t (*fb)[W], const char *name, int scale) {
    if (g_png_dir == NULL) {
        return;
    }
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", g_png_dir, name);
    FILE *f = fopen(path, "wb");
    if (f == NULL) {
        printf("  cannot write %s\n", path);
        return;
    }
    const int pw = W * scale, ph = H * scale;
    const size_t row_bytes = 1 + (size_t)pw * 3;
    static uint8_t raw[(1 + W * 3 * 3) * H * 3];
    for (int y = 0; y < ph; y++) {
        uint8_t *r = &raw[(size_t)y * row_bytes];
        r[0] = 0;
        for (int x = 0; x < pw; x++) {
            uint16_t c = g_s.palette[fb[y / scale][x / scale]];
            r[1 + x * 3] = (uint8_t)(((c >> 11) & 31) * 255 / 31);
            r[2 + x * 3] = (uint8_t)(((c >> 5) & 63) * 255 / 63);
            r[3 + x * 3] = (uint8_t)((c & 31) * 255 / 31);
        }
    }
    size_t raw_len = row_bytes * (size_t)ph;
    static uint8_t z[sizeof(raw) + sizeof(raw) / 65535 * 5 + 64];
    size_t zn = 0;
    z[zn++] = 0x78;
    z[zn++] = 0x01;
    uint32_t a = 1, b = 0;
    for (size_t off = 0; off < raw_len;) {
        size_t n = raw_len - off > 65535 ? 65535 : raw_len - off;
        z[zn++] = (off + n == raw_len) ? 1 : 0;
        z[zn++] = (uint8_t)n;
        z[zn++] = (uint8_t)(n >> 8);
        z[zn++] = (uint8_t)~n;
        z[zn++] = (uint8_t)(~n >> 8);
        memcpy(&z[zn], &raw[off], n);
        for (size_t i = 0; i < n; i++) {
            a = (a + raw[off + i]) % 65521;
            b = (b + a) % 65521;
        }
        zn += n;
        off += n;
    }
    be32(&z[zn], (b << 16) | a);
    zn += 4;
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    fwrite(sig, 1, 8, f);
    uint8_t ihdr[13];
    be32(ihdr, (uint32_t)pw);
    be32(ihdr + 4, (uint32_t)ph);
    ihdr[8] = 8;
    ihdr[9] = 2;
    ihdr[10] = 0;
    ihdr[11] = 0;
    ihdr[12] = 0;
    chunk(f, "IHDR", ihdr, 13);
    chunk(f, "IDAT", z, (uint32_t)zn);
    chunk(f, "IEND", NULL, 0);
    fclose(f);
    printf("  wrote %s\n", path);
}

static uint16_t rgb565(int r, int g, int b) {
    return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

/* Palette entries first..first+n-1: a ramp from black-ish to (r, g, b) and a little beyond. */
static void palette_ramp(int first, int n, int r, int g, int b) {
    for (int i = 0; i < n; i++) {
        double t = 0.12 + 0.88 * i / (n - 1);
        double hi = t > 0.85 ? (t - 0.85) / 0.15 * 0.35 : 0; /* towards white at the top */
        int rr = (int)(r * t + (255 - r * t) * hi), gg = (int)(g * t + (255 - g * t) * hi),
            bb = (int)(b * t + (255 - b * t) * hi);
        g_s.palette[first + i] = rgb565(rr, gg, bb);
    }
}

/* ---- reference renderer (double, ray casting) -------------------------------------------- */

typedef struct {
    double p[3][3]; /* camera space corners */
    double u[3], v[3];
    int mat;
    bool front;
    int np;          /* the part in front of the near plane, projected: np corners (0: none) */
    double sp[4][2]; /* screen x, y */
} rtri_t;

static rtri_t g_rt[HALTZ_GPU_3D_POOL_TRIS * 2];
static int g_nrt;
static double R_cx, R_cy, R_f, R_near;
static int R_vx0, R_vy0, R_vx1, R_vy1;

static void ref_rot(double r[3][3], int yaw, int pitch, int roll) {
    const double k = 2 * M_PI / 65536.0;
    double sy = sin(yaw * k), cy = cos(yaw * k), sp = sin(pitch * k), cp = cos(pitch * k);
    double sr = sin(roll * k), cr = cos(roll * k);
    /* yaw * pitch * roll written out */
    double m[3][3] = {{cy * cr + sy * sp * sr, cy * sr - sy * sp * cr, sy * cp},
                      {-cp * sr, cp * cr, sp},
                      {-sy * cr + cy * sp * sr, -sy * sr - cy * sp * cr, cy * cp}};
    memcpy(r, m, sizeof(m));
}

static void ref_build(void) {
    const gpu_3d_state_t *g = &g_s.g3d;
    const haltz_gpu_3d_camera_t *cam = &g->camera;
    R_vx0 = g->viewport.x;
    R_vy0 = g->viewport.y;
    R_vx1 = g->viewport.x + g->viewport.w;
    R_vy1 = g->viewport.y + g->viewport.h;
    R_f = g->viewport.w / 2.0 / tan(cam->fov * M_PI / 360.0);
    R_cx = g->viewport.x + g->viewport.w / 2.0;
    R_cy = g->viewport.y + g->viewport.h / 2.0;
    R_near = cam->near;
    double rc[3][3];
    ref_rot(rc, cam->yaw, cam->pitch, cam->roll);
    g_nrt = 0;
    for (int i = 0; i < HALTZ_GPU_3D_OBJECTS; i++) {
        const haltz_gpu_3d_object_t *ob = &g->objects[i];
        const gpu_3d_mesh_t *m = &g->meshes[ob->mesh];
        if (!(ob->flags & HALTZ_GPU_3D_OBJ_VISIBLE) || m->verts == 0) {
            continue;
        }
        double ro[3][3];
        ref_rot(ro, ob->yaw, ob->pitch, ob->roll);
        double sc = ob->scale / 256.0;
        for (int j = 0; j < m->tris; j++) {
            const haltz_gpu_3d_triangle_t *t = &g->tri_pool[m->tri0 + j];
            rtri_t *r = &g_rt[g_nrt];
            const uint16_t idx[3] = {t->a, t->b, t->c};
            int far_n = 0;
            for (int k = 0; k < 3; k++) {
                const haltz_gpu_3d_vertex_t *v = &g->vert_pool[m->vert0 + idx[k]];
                double mv[3] = {v->x * sc, v->y * sc, v->z * sc}, w[3], d[3];
                for (int a = 0; a < 3; a++) {
                    w[a] = ro[a][0] * mv[0] + ro[a][1] * mv[1] + ro[a][2] * mv[2];
                }
                d[0] = w[0] + ob->x - cam->x;
                d[1] = w[1] + ob->y - cam->y;
                d[2] = w[2] + ob->z - cam->z;
                for (int a = 0; a < 3; a++) { /* camera <- world: transpose */
                    r->p[k][a] = rc[0][a] * d[0] + rc[1][a] * d[1] + rc[2][a] * d[2];
                }
                r->u[k] = t->uv[2 * k];
                r->v[k] = t->uv[2 * k + 1];
                far_n += r->p[k][2] > cam->far;
            }
            if (far_n == 3) {
                continue;
            }
            double e1[3], e2[3];
            for (int a = 0; a < 3; a++) {
                e1[a] = r->p[1][a] - r->p[0][a];
                e2[a] = r->p[2][a] - r->p[0][a];
            }
            double n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2],
                           e1[0] * e2[1] - e1[1] * e2[0]};
            double facing = n[0] * r->p[0][0] + n[1] * r->p[0][1] + n[2] * r->p[0][2];
            r->front = facing < 0;
            r->mat = t->material;
            /* clip against z >= near (Sutherland-Hodgman) and project, for edge distances */
            r->np = 0;
            for (int k = 0; k < 3; k++) {
                const double *a = r->p[k], *b = r->p[(k + 1) % 3];
                double da = a[2] - R_near, db = b[2] - R_near;
                if (da >= 0) {
                    r->sp[r->np][0] = R_cx + R_f * a[0] / a[2];
                    r->sp[r->np][1] = R_cy - R_f * a[1] / a[2];
                    r->np++;
                }
                if ((da >= 0) != (db >= 0)) {
                    double tt = da / (da - db), q[3];
                    for (int c = 0; c < 3; c++) {
                        q[c] = a[c] + tt * (b[c] - a[c]);
                    }
                    r->sp[r->np][0] = R_cx + R_f * q[0] / q[2];
                    r->sp[r->np][1] = R_cy - R_f * q[1] / q[2];
                    r->np++;
                }
            }
            if (facing == 0 ||
                (!r->front && !(g->materials[t->material].kind_flags & HALTZ_GPU_3D_DOUBLE_SIDED))) {
                continue;
            }
            g_nrt++;
        }
    }
}

/* Ray through screen point (sx, sy) against triangle r: z of the hit, or -1. */
static double ref_ray(const rtri_t *r, double sx, double sy, double *b1, double *b2) {
    double d[3] = {(sx - R_cx) / R_f, -(sy - R_cy) / R_f, 1.0};
    double e1[3], e2[3], s[3];
    for (int a = 0; a < 3; a++) {
        e1[a] = r->p[1][a] - r->p[0][a];
        e2[a] = r->p[2][a] - r->p[0][a];
        s[a] = -r->p[0][a];
    }
    double pv[3] = {d[1] * e2[2] - d[2] * e2[1], d[2] * e2[0] - d[0] * e2[2],
                    d[0] * e2[1] - d[1] * e2[0]};
    double det = e1[0] * pv[0] + e1[1] * pv[1] + e1[2] * pv[2];
    if (fabs(det) < 1e-12) {
        return -1;
    }
    double u = (s[0] * pv[0] + s[1] * pv[1] + s[2] * pv[2]) / det;
    if (u < 0 || u > 1) {
        return -1;
    }
    double q[3] = {s[1] * e1[2] - s[2] * e1[1], s[2] * e1[0] - s[0] * e1[2],
                   s[0] * e1[1] - s[1] * e1[0]};
    double v = (d[0] * q[0] + d[1] * q[1] + d[2] * q[2]) / det;
    if (v < 0 || u + v > 1) {
        return -1;
    }
    double z = (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]) / det;
    if (z < R_near) {
        return -1;
    }
    *b1 = u;
    *b2 = v;
    return z;
}

/* Front-most triangle at a screen point (-1: none); depth gap to the next one, in 16-bit units. */
static int ref_hit(double sx, double sy, double *gap, double *b1, double *b2) {
    int best = -1;
    double bd = -1, sd = -1;
    for (int i = 0; i < g_nrt; i++) {
        double u, v;
        double z = ref_ray(&g_rt[i], sx, sy, &u, &v);
        if (z < 0) {
            continue;
        }
        double d = R_near / z * 65535.0;
        if (d > bd) {
            sd = bd;
            bd = d;
            best = i;
            *b1 = u;
            *b2 = v;
        } else if (d > sd) {
            sd = d;
        }
    }
    if (gap) {
        *gap = sd < 0 ? 1e9 : bd - sd;
    }
    return best;
}

/*
 * Edge-ambiguous pixel: its centre is within EPS pixels of a triangle's edge on screen (the part
 * in front of the near plane), or the front triangle changes within EPS of the centre (an
 * intersection line passes close by), or the two front triangles are within 2 depth units
 * (16-bit quantisation decides). EPS: the fast renderer snaps corners to 1/16 pixel, so a corner
 * moves at most 1/32 x sqrt 2 = 0.044 pixel and every point of the snapped triangle is within
 * that distance of the exact one; 0.075 adds a margin for float rounding.
 */
#define EPS 0.075

static double seg_dist(double px, double py, const double *a, const double *b) {
    double dx = b[0] - a[0], dy = b[1] - a[1], l2 = dx * dx + dy * dy;
    double t = l2 > 0 ? ((px - a[0]) * dx + (py - a[1]) * dy) / l2 : 0;
    t = t < 0 ? 0 : (t > 1 ? 1 : t);
    double ex = a[0] + t * dx - px, ey = a[1] + t * dy - py;
    return sqrt(ex * ex + ey * ey);
}

static bool ref_ambiguous(int px, int py) {
    double sx = px + 0.5, sy = py + 0.5, gap, u, v;
    for (int i = 0; i < g_nrt; i++) {
        const rtri_t *r = &g_rt[i];
        for (int k = 0; k < r->np; k++) {
            if (seg_dist(sx, sy, r->sp[k], r->sp[(k + 1) % r->np]) < EPS) {
                return true;
            }
        }
    }
    int c = ref_hit(sx, sy, &gap, &u, &v);
    if (c >= 0 && gap < 2.0) {
        return true;
    }
    static const double off[4][2] = {{EPS, 0}, {-EPS, 0}, {0, EPS}, {0, -EPS}};
    for (int k = 0; k < 4; k++) {
        if (ref_hit(sx + off[k][0], sy + off[k][1], NULL, &u, &v) != c) {
            return true;
        }
    }
    return false;
}

static uint8_t ref_colour_unlit(int tri) {
    const haltz_gpu_3d_material_t *m = &g_s.g3d.materials[g_rt[tri].mat];
    return (uint8_t)(m->colour + m->shades - 1);
}

typedef struct {
    int pixels, mismatches, unexplained, outside;
} cmp_t;

/* Compare g_fb (fast, drawn over bg) with the reference, UNLIT FLAT materials. */
static cmp_t compare_ref(uint8_t bg) {
    cmp_t c = {0, 0, 0, 0};
    ref_build();
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            bool in = x >= R_vx0 && x < R_vx1 && y >= R_vy0 && y < R_vy1;
            if (!in) {
                c.outside += g_fb[y][x] != bg;
                continue;
            }
            c.pixels++;
            double u, v;
            int t = ref_hit(x + 0.5, y + 0.5, NULL, &u, &v);
            uint8_t want = t < 0 ? bg : ref_colour_unlit(t);
            if (want != g_fb[y][x]) {
                c.mismatches++;
                if (!ref_ambiguous(x, y)) {
                    c.unexplained++;
                    if (c.unexplained <= 5) {
                        printf("    unexplained pixel (%d, %d): fast %d ref %d (tri %d)\n", x, y,
                               g_fb[y][x], want, t);
                    }
                }
            }
        }
    }
    return c;
}

/* ---- random scenes ----------------------------------------------------------------------- */

#define BG 1

static void random_scene(uint32_t seed) {
    g_rng = seed * 2654435761u + 12345u;
    if (g_rng == 0) {
        g_rng = 1;
    }
    scene_reset();
    gpu_3d_state_t *g = &g_s.g3d;
    if (rnd() % 2) {
        int w = rnd_range(40, W), h = rnd_range(30, H);
        g->viewport = (haltz_gpu_3d_viewport_t){(uint16_t)rnd_range(0, W - w),
                                                (uint16_t)rnd_range(0, H - h), (uint16_t)w,
                                                (uint16_t)h};
    }
    int cyaw = (int)(rnd() & 0xFFFF), cpitch = rnd_range(-6000, 6000);
    int croll = rnd() % 3 ? 0 : rnd_range(-8000, 8000);
    int near = rnd_range(1, 30);
    camera(rnd_range(-300, 300), rnd_range(-300, 300), rnd_range(-300, 300), cyaw, cpitch,
           croll, rnd_range(30, 140), near, rnd_range(near + 200, 4096));
    for (int i = 0; i < 60; i++) {
        material(i, (uint8_t)(HALTZ_GPU_3D_KIND_FLAT | HALTZ_GPU_3D_UNLIT |
                              (rnd() % 3 == 0 ? HALTZ_GPU_3D_DOUBLE_SIDED : 0)),
                 (uint8_t)(16 + i * 4), 1, 0, 0);
    }
    double rc[3][3];
    ref_rot(rc, cyaw, cpitch, croll);
    int nobj = rnd_range(1, 6);
    for (int o = 0; o < nobj; o++) {
        mb_begin();
        int nt = rnd_range(4, 40);
        int spread = rnd_range(20, 120);
        for (int t = 0; t < nt; t++) {
            int a = mb_vert(rnd_range(-spread, spread), rnd_range(-spread, spread),
                            rnd_range(-spread, spread), 0, 0, 0);
            int b = rnd() % 2 && mb_nv > 3 ? rnd_range(0, mb_nv - 1)
                                            : mb_vert(rnd_range(-spread, spread),
                                                      rnd_range(-spread, spread),
                                                      rnd_range(-spread, spread), 0, 0, 0);
            int c = mb_vert(rnd_range(-spread, spread), rnd_range(-spread, spread),
                            rnd_range(-spread, spread), 0, 0, 0);
            if (a == b || b == c) {
                continue;
            }
            mb_tri(a, b, c, rnd_range(0, 59), 0, 0, 0, 0, 0, 0);
        }
        if (mb_nt == 0) {
            continue;
        }
        mb_commit(o);
        /* in front of the camera, some very close (near-plane and guard-band clipping) */
        double lx = rnd_range(-200, 200), ly = rnd_range(-150, 150);
        double lz = rnd() % 4 == 0 ? rnd_range(-20, 60) : rnd_range(40, 600);
        int pos[3];
        const haltz_gpu_3d_camera_t *cam = &g->camera;
        int cpos[3] = {cam->x, cam->y, cam->z};
        for (int a = 0; a < 3; a++) {
            pos[a] = cpos[a] + (int)(rc[a][0] * lx + rc[a][1] * ly + rc[a][2] * lz);
        }
        object(o, o, pos[0], pos[1], pos[2], (int)(rnd() & 0xFFFF), (int)(rnd() & 0xFFFF),
               (int)(rnd() & 0xFFFF), rnd_range(64, 1024));
    }
    touch();
}

static void test_reference(void) {
    printf("random scenes against the reference renderer\n");
    long pixels = 0, mism = 0, unexpl = 0;
    int worst_scene = -1;
    double worst = 0;
    const int scenes = 80;
    for (int sc = 0; sc < scenes; sc++) {
        random_scene((uint32_t)sc + 1);
        uint16_t d0 = stat_drops();
        render(g_fb, BG);
        CHECK(stat_drops() == d0, "scene %d: drops %d (test scenes stay in the limits)", sc,
              stat_drops() - d0);
        cmp_t c = compare_ref(BG);
        pixels += c.pixels;
        mism += c.mismatches;
        unexpl += c.unexplained;
        double share = c.pixels ? (double)c.mismatches / c.pixels : 0;
        if (share > worst) {
            worst = share;
            worst_scene = sc;
        }
        CHECK(c.unexplained == 0, "scene %d: %d mismatches away from edges", sc, c.unexplained);
        CHECK(c.outside == 0, "scene %d: %d pixels drawn outside the viewport", sc, c.outside);
        /* Threshold: only pixel centres within ~0.06 px of an edge can differ (see EPS), which
         * is about 0.12 x (total edge length) / (area): well under 1% for these scenes. */
        CHECK(share <= 0.01, "scene %d: %.3f%% pixels differ", sc, share * 100);
    }
    printf("  %d scenes, %ld pixels: %ld differ (%.4f%%), all on edges: %s; worst scene %d "
           "(%.4f%%)\n",
           scenes, pixels, mism, 100.0 * mism / pixels, unexpl == 0 ? "yes" : "NO", worst_scene,
           worst * 100);
}

/* ---- fixed scenes ------------------------------------------------------------------------ */

/* Camera at the origin looking along +z, one object at the origin: model = camera space. */
static void scene_plain(void) {
    scene_reset();
    object(0, 0, 0, 0, 0, 0, 0, 0, 256);
}

static void test_conventions(void) {
    printf("conventions: yaw right, pitch up, clockwise front\n");
    /* a small square 200 units away along +x; camera yaw +90 degrees must look at it */
    scene_reset();
    material(0, HALTZ_GPU_3D_KIND_FLAT | HALTZ_GPU_3D_UNLIT | HALTZ_GPU_3D_DOUBLE_SIDED, 100, 1,
             0, 0);
    mb_begin();
    int a = mb_vert(0, -10, -10, 0, 0, 0), b = mb_vert(0, 10, -10, 0, 0, 0),
        c = mb_vert(0, 10, 10, 0, 0, 0), d = mb_vert(0, -10, 10, 0, 0, 0);
    mb_quad(a, b, c, d, 0, 0, 0, 0, 0);
    mb_commit(0);
    object(0, 0, 200, 0, 0, 0, 0, 0, 256);
    camera(0, 0, 0, 16384, 0, 0, 90, 16, 4096);
    touch();
    render(g_fb, BG);
    CHECK(g_fb[H / 2][W / 2] == 100, "yaw +90 looks along +x");
    camera(0, 0, 0, 49152, 0, 0, 90, 16, 4096);
    touch();
    render(g_fb, BG);
    CHECK(g_fb[H / 2][W / 2] == BG, "yaw -90 looks away from +x");
    /* pitch up: a square in the x-z plane straight above */
    mb_begin();
    a = mb_vert(-10, 0, -10, 0, 0, 0);
    b = mb_vert(-10, 0, 10, 0, 0, 0);
    c = mb_vert(10, 0, 10, 0, 0, 0);
    d = mb_vert(10, 0, -10, 0, 0, 0);
    mb_quad(a, b, c, d, 0, 0, 0, 0, 0);
    mb_commit(1);
    g_s.g3d.objects[0].flags = 0;
    object(1, 1, 0, 200, 0, 0, 0, 0, 256);
    camera(0, 0, 0, 0, 16384, 0, 90, 16, 4096);
    touch();
    render(g_fb, BG);
    CHECK(g_fb[H / 2][W / 2] == 100, "pitch +90 looks up (+y)");

    /* object yaw +90 turns its +z side to +x: a marker at model (0, 0, 100) is seen by a
     * camera looking along +x */
    scene_reset();
    material(0, HALTZ_GPU_3D_KIND_FLAT | HALTZ_GPU_3D_UNLIT | HALTZ_GPU_3D_DOUBLE_SIDED, 100, 1,
             0, 0);
    mb_begin();
    a = mb_vert(-10, -10, 100, 0, 0, 0);
    b = mb_vert(-10, 10, 100, 0, 0, 0);
    c = mb_vert(10, 10, 100, 0, 0, 0);
    d = mb_vert(10, -10, 100, 0, 0, 0);
    mb_quad(a, b, c, d, 0, 0, 0, 0, 0);
    mb_commit(0);
    object(0, 0, 0, 0, 0, 16384, 0, 0, 256);
    camera(0, 0, 0, 16384, 0, 0, 90, 16, 4096);
    touch();
    render(g_fb, BG);
    CHECK(g_fb[H / 2][W / 2] == 100, "object yaw +90 turns +z to +x");

    /* roll: camera rolled +90 (right): world up appears pointing left on screen. */
    scene_reset();
    material(0, HALTZ_GPU_3D_KIND_FLAT | HALTZ_GPU_3D_UNLIT | HALTZ_GPU_3D_DOUBLE_SIDED, 100, 1,
             0, 0);
    mb_begin();
    a = mb_vert(-10, 40, 200, 0, 0, 0);
    b = mb_vert(-10, 60, 200, 0, 0, 0);
    c = mb_vert(10, 60, 200, 0, 0, 0);
    d = mb_vert(10, 40, 200, 0, 0, 0);
    mb_quad(a, b, c, d, 0, 0, 0, 0, 0);
    mb_commit(0);
    object(0, 0, 0, 0, 0, 0, 0, 0, 256);
    touch();
    render(g_fb, BG);
    CHECK(g_fb[H / 2 - 40][W / 2] == 100, "no roll: marker above the centre");
    camera(0, 0, 0, 0, 0, 16384, 90, 16, 4096);
    touch();
    render(g_fb, BG);
    CHECK(g_fb[H / 2][W / 2 - 40] == 100, "roll +90: world up shows to the left");
}

static void test_depth_crossing(void) {
    printf("depth: crossing triangles\n");
    scene_plain();
    material(0, HALTZ_GPU_3D_KIND_FLAT | HALTZ_GPU_3D_UNLIT, 100, 1, 0, 0);
    material(1, HALTZ_GPU_3D_KIND_FLAT | HALTZ_GPU_3D_UNLIT, 140, 1, 0, 0);
    mb_begin();
    /* A: z = 200 + x / 2 (far on the right), B: z = 200 - x / 2 (far on the left) */
    int a0 = mb_vert(-100, -100, 150, 0, 0, 0), a1 = mb_vert(-100, 100, 150, 0, 0, 0),
        a2 = mb_vert(100, 0, 250, 0, 0, 0);
    int b0 = mb_vert(100, -100, 150, 0, 0, 0), b1 = mb_vert(-100, 0, 250, 0, 0, 0),
        b2 = mb_vert(100, 100, 150, 0, 0, 0);
    mb_tri(a0, a1, a2, 0, 0, 0, 0, 0, 0, 0);
    mb_tri(b0, b1, b2, 1, 0, 0, 0, 0, 0, 0);
    mb_orient(false); /* face the camera (origin) */
    mb_commit(0);
    touch();
    render(g_fb, BG);
    CHECK(g_fb[H / 2][W / 2 - 30] == 100, "left of the crossing: A in front (got %d)",
          g_fb[H / 2][W / 2 - 30]);
    CHECK(g_fb[H / 2][W / 2 + 30] == 140, "right of the crossing: B in front (got %d)",
          g_fb[H / 2][W / 2 + 30]);
    cmp_t c = compare_ref(BG);
    CHECK(c.unexplained == 0, "crossing: %d pixels differ from the reference off edges",
          c.unexplained);
    write_png(g_fb, "crossing.png", 2);
}

static void test_backface(void) {
    printf("back faces and DOUBLE_SIDED\n");
    scene_plain();
    material(0, HALTZ_GPU_3D_KIND_FLAT | HALTZ_GPU_3D_UNLIT, 100, 1, 0, 0);
    mb_begin();
    /* clockwise on screen (front): bottom-left, top-left, top-right */
    int a = mb_vert(-50, -50, 200, 0, 0, 0), b = mb_vert(-50, 50, 200, 0, 0, 0),
        c = mb_vert(50, 50, 200, 0, 0, 0);
    mb_tri(a, b, c, 0, 0, 0, 0, 0, 0, 0);
    mb_commit(0);
    touch();
    render(g_fb, BG);
    CHECK(g_fb[H / 2 - 10][W / 2 - 10] == 100, "clockwise triangle is a front face");
    /* same triangle counter-clockwise */
    g_s.g3d.tri_pool[0].b = (uint16_t)c;
    g_s.g3d.tri_pool[0].c = (uint16_t)b;
    touch();
    render(g_fb, BG);
    CHECK(g_fb[H / 2 - 10][W / 2 - 10] == BG, "counter-clockwise triangle is culled");
    CHECK(stat_tris() == 0, "culled triangle not counted");
    g_s.g3d.materials[0].kind_flags |= HALTZ_GPU_3D_DOUBLE_SIDED;
    touch();
    render(g_fb, BG);
    CHECK(g_fb[H / 2 - 10][W / 2 - 10] == 100, "DOUBLE_SIDED draws the back face");

    /* lit DOUBLE_SIDED: the back face is lit as if its normal pointed at the viewer */
    material(0, HALTZ_GPU_3D_KIND_FLAT | HALTZ_GPU_3D_DOUBLE_SIDED, 232, 24, 0, 0);
    g_s.g3d.light = (haltz_gpu_3d_light_t){32768, 0, 64, 191}; /* light behind the camera */
    touch();
    render(g_fb, BG);
    CHECK(g_fb[H / 2 - 10][W / 2 - 10] == 255, "back face lit from the viewer side (got %d)",
          g_fb[H / 2 - 10][W / 2 - 10]);
}

/* Camera inside a closed box of walls facing inwards: every pixel must be covered once. */
static void test_inside_box(void) {
    printf("near-plane clipping: camera inside a box\n");
    struct {
        int cx, cy, cz, yaw, pitch, near;
    } cases[] = {{0, 0, -95, 0, 0, 16},       {0, 0, 0, 5000, 3000, 16},
                 {90, 90, -90, 8192, 4000, 1}, {-95, 20, 50, 40000, -3000, 2},
                 {0, -99, 0, 0, 16000, 1}};
    for (unsigned k = 0; k < sizeof(cases) / sizeof(cases[0]); k++) {
        scene_plain();
        for (int i = 0; i < 6; i++) {
            material(i, HALTZ_GPU_3D_KIND_FLAT | HALTZ_GPU_3D_UNLIT, (uint8_t)(100 + i * 10), 1, 0,
                     0);
        }
        mb_begin();
        /* each wall a 4 x 4 grid of quads, so the box has inner edges and T-free shared edges */
        for (int f = 0; f < 6; f++) {
            int axis = f / 2, sgn = f % 2 ? 1 : -1;
            int base = mb_nv;
            for (int i = 0; i <= 4; i++) {
                for (int j = 0; j <= 4; j++) {
                    int p[3];
                    p[axis] = sgn * 100;
                    p[(axis + 1) % 3] = -100 + 50 * i;
                    p[(axis + 2) % 3] = -100 + 50 * j;
                    mb_vert(p[0], p[1], p[2], 0, 0, 0);
                }
            }
            for (int i = 0; i < 4; i++) {
                for (int j = 0; j < 4; j++) {
                    int a = base + i * 5 + j, b = a + 1, c = a + 6, d = a + 5;
                    mb_tri(a, b, c, f, 0, 0, 0, 0, 0, 0);
                    mb_tri(a, c, d, f, 0, 0, 0, 0, 0, 0);
                }
            }
        }
        mb_orient(false);
        mb_commit(0);
        camera(cases[k].cx, cases[k].cy, cases[k].cz, cases[k].yaw, cases[k].pitch, 0, 90,
               cases[k].near, 4096);
        touch();
        uint16_t d0 = stat_drops();
        render(g_fb, BG);
        /* the box is a closed shell from inside: no hole anywhere */
        int holes = 0;
        for (int y = 0; y < H; y++) {
            for (int x = 0; x < W; x++) {
                holes += g_fb[y][x] == BG;
            }
        }
        CHECK(stat_drops() == d0, "box %u: drops", k);
        CHECK(holes == 0, "box %u: %d uncovered pixels", k, holes);
        cmp_t c = compare_ref(BG);
        CHECK(c.unexplained == 0, "box %u: %d pixels differ from the reference off edges", k,
              c.unexplained);
        printf("  case %u: %d tris, %d pixels differ from the reference (on edges)\n", k,
               stat_tris(), c.mismatches);
        if (k == 2) {
            write_png(g_fb, "inside_box.png", 2);
        }
    }
}

/* Watertightness: a fan of thin triangles around a centre, two colours; every pixel of the disc
 * once, with a depth-equal overdraw check (writing twice would show in the second pass). */
static void test_shared_edges(void) {
    printf("shared edges: no gaps, no double pixels\n");
    scene_plain();
    material(0, HALTZ_GPU_3D_KIND_FLAT | HALTZ_GPU_3D_UNLIT, 100, 1, 0, 0);
    material(1, HALTZ_GPU_3D_KIND_FLAT | HALTZ_GPU_3D_UNLIT, 140, 1, 0, 0);
    mb_begin();
    int centre = mb_vert(3, -2, 300, 0, 0, 0);
    const int n = 61;
    int ring[61];
    for (int i = 0; i < n; i++) {
        double a = 2 * M_PI * i / n;
        ring[i] = mb_vert((int)lround(cos(a) * 270), (int)lround(sin(a) * 190),
                          300 + (int)lround(sin(3 * a) * 120), 0, 0, 0);
    }
    for (int i = 0; i < n; i++) {
        mb_tri(centre, ring[i], ring[(i + 1) % n], i % 2, 0, 0, 0, 0, 0, 0);
    }
    mb_orient(false);
    mb_commit(0);
    touch();
    render(g_fb, BG);
    /* every pixel inside the polygon: compare with the reference (pixels not on an edge) */
    cmp_t c = compare_ref(BG);
    CHECK(c.unexplained == 0, "fan: %d pixels differ off edges", c.unexplained);
    /* count holes inside: a pixel that is BG but whose 4 neighbours are all drawn */
    int holes = 0;
    for (int y = 1; y < H - 1; y++) {
        for (int x = 1; x < W - 1; x++) {
            holes += g_fb[y][x] == BG && g_fb[y - 1][x] != BG && g_fb[y + 1][x] != BG &&
                     g_fb[y][x - 1] != BG && g_fb[y][x + 1] != BG;
        }
    }
    CHECK(holes == 0, "fan: %d pinholes", holes);
    /* one colour per triangle: every pixel off the edges belongs to the right triangle */
    for (int i = 0; i < n; i++) {
        g_s.g3d.tri_pool[g_s.g3d.meshes[0].tri0 + i].material = (uint8_t)(i % 60);
        material(i % 60, HALTZ_GPU_3D_KIND_FLAT | HALTZ_GPU_3D_UNLIT, (uint8_t)(16 + (i % 60) * 4),
                 1, 0, 0);
    }
    touch();
    render(g_fb, BG);
    c = compare_ref(BG);
    CHECK(c.unexplained == 0, "fan (one colour per triangle): %d pixels differ off edges",
          c.unexplained);
}

static void test_viewport(void) {
    printf("viewport clipping\n");
    scene_plain();
    g_s.g3d.viewport = (haltz_gpu_3d_viewport_t){37, 29, 201, 143};
    material(0, HALTZ_GPU_3D_KIND_FLAT | HALTZ_GPU_3D_UNLIT, 100, 1, 0, 0);
    mb_begin();
    int a = mb_vert(-3000, -3000, 100, 0, 0, 0), b = mb_vert(0, 3000, 100, 0, 0, 0),
        c = mb_vert(3000, -3000, 100, 0, 0, 0);
    mb_tri(a, b, c, 0, 0, 0, 0, 0, 0, 0);
    mb_commit(0);
    touch();
    render(g_fb, BG);
    int in_bad = 0, out_bad = 0;
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            bool in = x >= 37 && x < 37 + 201 && y >= 29 && y < 29 + 143;
            if (in) {
                in_bad += g_fb[y][x] != 100;
            } else {
                out_bad += g_fb[y][x] != BG;
            }
        }
    }
    CHECK(in_bad == 0, "viewport: %d pixels inside not drawn", in_bad);
    CHECK(out_bad == 0, "viewport: %d pixels outside drawn", out_bad);
    /* viewport projection: the centre of the viewport is the camera axis */
    mb_begin();
    a = mb_vert(-2, -2, 100, 0, 0, 0);
    b = mb_vert(-2, 2, 100, 0, 0, 0);
    c = mb_vert(2, 2, 100, 0, 0, 0);
    int d = mb_vert(2, -2, 100, 0, 0, 0);
    mb_quad(a, b, c, d, 0, 0, 0, 0, 0);
    g_s.g3d.verts_used = g_s.g3d.tris_used = 0;
    mb_commit(0);
    touch();
    render(g_fb, BG);
    CHECK(g_fb[29 + 71][37 + 100] == 100, "small quad at the viewport centre");
    CHECK(g_fb[H / 2][W / 2 + 15] == BG, "nothing at the screen centre");
}

static void test_flat_smooth(void) {
    printf("FLAT and SMOOTH ramps\n");
    scene_plain();
    g_s.g3d.light = (haltz_gpu_3d_light_t){32768, 0, 64, 191}; /* from behind the camera: -z */
    material(0, HALTZ_GPU_3D_KIND_FLAT, 232, 24, 0, 0);
    /* a square facing the camera, turned by angle th about y: N . L = cos th */
    const int angles[] = {0, 5461, 10923, 14000, 16000};
    for (unsigned k = 0; k < sizeof(angles) / sizeof(angles[0]); k++) {
        mb_begin();
        int a = mb_vert(-40, -40, 0, 0, 0, 0), b = mb_vert(-40, 40, 0, 0, 0, 0),
            c = mb_vert(40, 40, 0, 0, 0, 0), d = mb_vert(40, -40, 0, 0, 0, 0);
        mb_quad(a, b, c, d, 0, 0, 0, 0, 0);
        g_s.g3d.verts_used = g_s.g3d.tris_used = 0;
        mb_commit(0);
        object(0, 0, 0, 0, 200, angles[k], 0, 0, 256);
        touch();
        render(g_fb, BG);
        double ndl = cos(angles[k] * 2 * M_PI / 65536);
        int light = (int)(64 + 191 * ndl);
        int want = 232 + (((light >> 1) * 2 + 1) * 24 >> 8);
        CHECK(g_fb[H / 2][W / 2] == want, "FLAT at %d: got %d want %d", angles[k],
              g_fb[H / 2][W / 2], want);
    }
    /* turned away from the light: ambient only */
    g_s.g3d.light = (haltz_gpu_3d_light_t){0, 0, 64, 191};
    object(0, 0, 0, 0, 200, 0, 0, 0, 256);
    touch();
    render(g_fb, BG);
    CHECK(g_fb[H / 2][W / 2] == 232 + (65 * 24 >> 8), "FLAT ambient only: got %d",
          g_fb[H / 2][W / 2]);
    g_s.g3d.materials[0].kind_flags |= HALTZ_GPU_3D_UNLIT;
    touch();
    render(g_fb, BG);
    CHECK(g_fb[H / 2][W / 2] == 255, "UNLIT: brightest entry, got %d", g_fb[H / 2][W / 2]);

    /* SMOOTH: a wide quad, normals turning from the light (left) to away (right). Shade goes
     * from 24 x 255 / 256 to 24 x 64 / 256; check 4 x 4 block averages against the linear
     * value and that every pixel is in the ramp. */
    scene_plain();
    g_s.g3d.light = (haltz_gpu_3d_light_t){32768, 0, 64, 191};
    material(0, HALTZ_GPU_3D_KIND_SMOOTH, 232, 24, 0, 0);
    mb_begin();
    int a = mb_vert(-160, -100, 160, 0, 0, -127), b = mb_vert(-160, 100, 160, 0, 0, -127),
        c = mb_vert(160, 100, 160, 0, 0, 127), d = mb_vert(160, -100, 160, 0, 0, 127);
    mb_quad(a, b, c, d, 0, 0, 0, 0, 0);
    mb_commit(0);
    touch();
    render(g_fb, BG);
    int out_of_ramp = 0, bad_blocks = 0, blocks = 0;
    for (int by = 40; by < 200; by += 4) {
        for (int bx = 8; bx < 312; bx += 4) {
            double sum = 0;
            for (int y = by; y < by + 4; y++) {
                for (int x = bx; x < bx + 4; x++) {
                    out_of_ramp += g_fb[y][x] < 232;
                    sum += g_fb[y][x] - 232;
                }
            }
            /* x of the block centre in [0, 320) maps linearly from left to right corner (both
             * corners are at the screen edges: -160 / 160 at z 160 with f 160) */
            /* shades are clamped to [0.5, 23.5] entries at the corners, then interpolated */
            double t = (bx + 2) / 320.0;
            double sl = fmin(fmax(255 * 24 / 256.0, 0.5), 23.5), sr = 64 * 24 / 256.0;
            double want = sl * (1 - t) + sr * t - 0.5;
            blocks++;
            bad_blocks += fabs(sum / 16 - want) > 0.35;
        }
    }
    CHECK(out_of_ramp == 0, "SMOOTH: %d pixels outside the ramp", out_of_ramp);
    CHECK(bad_blocks == 0, "SMOOTH: %d of %d 4x4 blocks off the linear shade", bad_blocks, blocks);
    /* ordered dither: shade constant at 10.75 entries -> exactly 1/4 of each block at entry 9
     * (t - 0.5 = 10.25 -> 10 with 4 thresholds below .25... ) check mix of exactly two entries */
    for (int i = 0; i < 4; i++) {
        g_s.g3d.vert_pool[i].nz = -127;
    }
    g_s.g3d.light = (haltz_gpu_3d_light_t){32768, 0, 0, 120}; /* light 120 -> t = 11.25 */
    touch();
    render(g_fb, BG);
    int hist[256] = {0};
    for (int y = 100; y < 116; y++) {
        for (int x = 100; x < 132; x++) {
            hist[g_fb[y][x]]++;
        }
    }
    /* t - 0.5 = 10.75 (entry 10 + 0.75): thresholds (b + 0.5) / 16 > 0.25 give 11 -> 12 of 16 */
    CHECK(hist[232 + 11] == 512 * 12 / 16 && hist[232 + 10] == 512 * 4 / 16,
          "SMOOTH dither at 10.75: %d x 11, %d x 10", hist[232 + 11], hist[232 + 10]);
}

/* Texture: 16 x 16 pattern 5 as texture (bank 3), texel value = (tx + 2 ty) & 15, 0 = hole. */
static void texture_pattern(int pat, int kind) {
    for (int ty = 0; ty < 16; ty++) {
        for (int tx = 0; tx < 16; tx += 2) {
            int a, b;
            if (kind == 0) {
                a = (tx + 2 * ty) & 15;
                b = (tx + 1 + 2 * ty) & 15;
            } else { /* checker of 4x4 squares, two colours (kind, kind + 1) */
                a = ((tx / 4 + ty / 4) & 1) ? kind : kind + 1;
                b = (((tx + 1) / 4 + ty / 4) & 1) ? kind : kind + 1;
            }
            g_s.patterns[pat][ty * 8 + tx / 2] = (uint8_t)(a << 4 | b);
        }
    }
}

static void test_texture(void) {
    printf("textures: wrap, transparent texels, perspective\n");
    scene_plain();
    texture_pattern(5, 0);
    material(0, HALTZ_GPU_3D_KIND_TEXTURE, 3, 0, 5, 0);
    material(1, HALTZ_GPU_3D_KIND_FLAT | HALTZ_GPU_3D_UNLIT, 200, 1, 0, 0);
    mb_begin();
    /* a square facing the camera at z = 160: x, y = +-128 -> 256 screen pixels wide (f = 160),
     * uv 0..64: the 16-texel texture repeats 4 times, 1 texel = 4 pixels */
    int a = mb_vert(-128, -100, 160, 0, 0, 0), b = mb_vert(-128, 100, 160, 0, 0, 0),
        c = mb_vert(128, 100, 160, 0, 0, 0), d = mb_vert(128, -100, 160, 0, 0, 0);
    mb_tri(a, b, c, 0, 0, 50, 0, 0, 64, 0);
    mb_tri(a, c, d, 0, 0, 50, 64, 0, 64, 50);
    /* behind it, lower on the screen (so it is drawn later): a FLAT triangle */
    int e = mb_vert(-60, -100, 300, 0, 0, 0), f = mb_vert(0, 30, 300, 0, 0, 0),
        gg = mb_vert(60, -100, 300, 0, 0, 0);
    mb_tri(e, f, gg, 1, 0, 0, 0, 0, 0, 0);
    mb_commit(0);
    touch();
    render(g_fb, BG);
    int bad = 0, holes_ok = 0, holes_bad = 0, through = 0;
    for (int y = 21; y < 219; y++) {
        for (int x = 33; x < 287; x++) {
            /* exact texel at the pixel centre: u = (x + 0.5 - 32) / 4, v = (y + 0.5 - 20) / 4 */
            double u = (x + 0.5 - 32) / 4.0, v = (y + 0.5 - 20) / 4.0;
            if (fabs(u - floor(u + 0.5)) < 0.02 || fabs(v - floor(v + 0.5)) < 0.02) {
                continue; /* on a texel boundary */
            }
            int tx = (int)floor(u) & 15, ty = (int)floor(v) & 15;
            int texel = (tx + 2 * ty) & 15;
            if (texel == 0) {
                /* hole: the triangle behind shows where it is, else the background */
                double bx = (x + 0.5 - 160) * 300 / 160.0, by = -(y + 0.5 - 120) * 300 / 160.0;
                bool behind = by > -100 && by < 30 && fabs(bx) < 60 * (30 - by) / 130.0;
                uint8_t want = behind ? 200 : BG;
                through += behind && g_fb[y][x] == 200;
                if (g_fb[y][x] == want) {
                    holes_ok++;
                } else {
                    holes_bad++;
                }
            } else {
                bad += g_fb[y][x] != 3 * 16 + texel;
            }
        }
    }
    CHECK(bad == 0, "texture: %d texels wrong", bad);
    CHECK(holes_bad == 0 && holes_ok > 100, "transparent texels: %d ok, %d wrong", holes_ok,
          holes_bad);
    CHECK(through > 20, "transparent texels write no depth: %d pixels of the triangle behind",
          through);
    write_png(g_fb, "texture_holes.png", 2);

    /* 4 x 4 patterns (64 texels): texel (tx, ty) comes from pattern p0 + (ty/16)*4 + tx/16 */
    for (int p = 0; p < 16; p++) {
        memset(g_s.patterns[40 + p], (p % 15 + 1) * 0x11, 128);
    }
    material(0, HALTZ_GPU_3D_KIND_TEXTURE, 2, 0, 40, 2);
    g_s.g3d.objects[0].z = 0;
    touch();
    render(g_fb, BG);
    bad = 0;
    for (int y = 21; y < 219; y += 3) {
        for (int x = 33; x < 287; x += 3) {
            double u = (x + 0.5 - 32) / 4.0, v = (y + 0.5 - 20) / 4.0;
            if (fabs(u - floor(u + 0.5)) < 0.02 || fabs(v - floor(v + 0.5)) < 0.02) {
                continue;
            }
            int tx = (int)floor(u) & 63, ty = (int)floor(v) & 63;
            int p = (ty / 16) * 4 + tx / 16;
            bad += g_fb[y][x] != 2 * 16 + p % 15 + 1;
        }
    }
    CHECK(bad == 0, "4x4 pattern texture: %d texels wrong", bad);
}

/* Textured floor seen at a slant: texels against the exact perspective mapping. */
static void floor_scene(int cam_y, int pitch, int near) {
    scene_reset();
    texture_pattern(8, 1); /* checker 1/2 */
    texture_pattern(9, 3);
    texture_pattern(10, 5);
    texture_pattern(11, 7);
    material(0, HALTZ_GPU_3D_KIND_TEXTURE, 1, 0, 8, 1); /* 2 x 2 patterns, bank 1 */
    mb_begin();
    const int n = 8, sz = 160;
    for (int i = 0; i <= n; i++) {
        for (int j = 0; j <= n; j++) {
            mb_vert(-n * sz / 2 + i * sz, 0, -n * sz / 2 + j * sz, 0, 127, 0);
        }
    }
    for (int i = 0; i < n; i++) {
        for (int j = 0; j < n; j++) {
            int a = i * (n + 1) + j, b = a + 1, c = a + n + 2, d = a + n + 1;
            /* uv 0..64 per tile: the 32-texel texture twice each way */
            mb_tri(a, b, c, 0, 0, 0, 0, 64, 64, 64);
            mb_tri(a, c, d, 0, 0, 0, 64, 64, 64, 0);
        }
    }
    /* front faces up: (b - a) x (c - a) along +y */
    for (int t = 0; t < mb_nt; t++) {
        haltz_gpu_3d_triangle_t *tr = &mb_t[t];
        const haltz_gpu_3d_vertex_t *A = &mb_v[tr->a], *B = &mb_v[tr->b], *C = &mb_v[tr->c];
        double ny = (double)(B->z - A->z) * (C->x - A->x) - (double)(B->x - A->x) * (C->z - A->z);
        if (ny < 0) {
            uint16_t s = tr->b;
            tr->b = tr->c;
            tr->c = s;
            uint8_t u = tr->uv[2], v = tr->uv[3];
            tr->uv[2] = tr->uv[4];
            tr->uv[3] = tr->uv[5];
            tr->uv[4] = u;
            tr->uv[5] = v;
        }
    }
    mb_commit(0);
    object(0, 0, 0, -40, 0, 0, 0, 0, 256);
    camera(30, cam_y, -300, 3000, pitch, 0, 90, near, 4096);
    for (int i = 0; i < 16; i++) {
        g_s.palette[16 + i] = (i & 1) ? rgb565(70, 120, 60) : rgb565(170, 190, 120);
    }
    g_s.palette[BG] = rgb565(120, 170, 230);
    touch();
}

static void test_floor_perspective(void) {
    printf("textured floor against the exact perspective mapping\n");
    floor_scene(0, 63000, 8);
    render(g_fb, BG);
    write_png(g_fb, "floor.png", 2);
    ref_build();
    int textured = 0, mism = 0, unexplained = 0;
    const gpu_3d_state_t *g = &g_s.g3d;
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            double u, v, gap;
            int t = ref_hit(x + 0.5, y + 0.5, &gap, &u, &v);
            if (t < 0) {
                continue;
            }
            textured++;
            /* Expected: the texel at the exact (perspective) u, v of the pixel centre. Allowed:
             * any texel within half a texel of the exact u, v anywhere in the pixel (centre and
             * the four half-pixel points): the mapping is exact only every 16 pixels and linear
             * in between, which moves u, v by a fraction of the pixel's own footprint. */
            bool ok = false;
            int exact = -1;
            static const double off[5][2] = {{0, 0}, {-0.5, 0}, {0.5, 0}, {0, -0.5}, {0, 0.5}};
            for (int o = 0; o < 5; o++) {
                double b1, b2;
                int to = ref_hit(x + 0.5 + off[o][0], y + 0.5 + off[o][1], NULL, &b1, &b2);
                if (to < 0) {
                    continue;
                }
                const rtri_t *r = &g_rt[to];
                double tu = (1 - b1 - b2) * r->u[0] + b1 * r->u[1] + b2 * r->u[2];
                double tv = (1 - b1 - b2) * r->v[0] + b1 * r->v[1] + b2 * r->v[2];
                const haltz_gpu_3d_material_t *m = &g->materials[r->mat];
                for (int k = 0; k < 9; k++) {
                    double du = (k % 3 - 1) * 0.5, dv = (k / 3 - 1) * 0.5;
                    int tx = (int)floor(tu + du) & 31, ty = (int)floor(tv + dv) & 31;
                    int p = m->pattern + (ty / 16) * 2 + tx / 16;
                    uint8_t byte = g_s.patterns[p][(ty & 15) * 8 + (tx & 15) / 2];
                    int texel = (tx & 1) ? byte & 15 : byte >> 4;
                    int want = (m->colour & 15) * 16 + texel;
                    if (o == 0 && k == 4) {
                        exact = want;
                    }
                    ok = ok || g_fb[y][x] == want;
                }
            }
            if (g_fb[y][x] != exact) {
                mism++;
            }
            if (!ok && !ref_ambiguous(x, y)) {
                unexplained++;
            }
        }
    }
    printf("  %d textured pixels, %d (%.2f%%) differ from the exact texel, %d beyond the pixel's "
           "footprint\n",
           textured, mism, 100.0 * mism / textured, unexplained);
    CHECK(textured > 30000, "floor covers the lower screen (%d)", textured);
    CHECK(unexplained == 0, "floor: %d texels outside the pixel's footprint", unexplained);
    CHECK(mism <= textured / 50, "floor: %.2f%% texels differ (limit 2%%)", 100.0 * mism / textured);
    /* camera low over the floor: big triangles cross the near plane and the guard band */
    floor_scene(-38, 64500, 1);
    uint16_t d0 = stat_drops();
    render(g_fb, BG);
    CHECK(stat_drops() == d0, "low floor: drops");
    write_png(g_fb, "floor_low.png", 2);
    int holes = 0;
    for (int y = 130; y < H; y++) {
        for (int x = 0; x < W; x++) {
            holes += g_fb[y][x] == BG;
        }
    }
    CHECK(holes == 0, "low floor: %d pixels of the lower half not covered", holes);
}

static void test_limits(void) {
    printf("pool and frame limits, drop counter\n");
    /* (a) triangles: a 25 x 25 grid (625 vertices, 1152 triangles), two objects = 2304 */
    scene_reset();
    material(0, HALTZ_GPU_3D_KIND_FLAT | HALTZ_GPU_3D_UNLIT, 100, 1, 0, 0);
    mb_begin();
    for (int i = 0; i < 25; i++) {
        for (int j = 0; j < 25; j++) {
            mb_vert(i * 4 - 48, j * 4 - 48, 0, 0, 0, 0);
        }
    }
    for (int i = 0; i < 24; i++) {
        for (int j = 0; j < 24; j++) {
            int a = i * 25 + j, b = a + 1, c = a + 26, d = a + 25;
            mb_tri(a, b, c, 0, 0, 0, 0, 0, 0, 0);
            mb_tri(a, c, d, 0, 0, 0, 0, 0, 0, 0);
        }
    }
    /* face the camera: front normal along -z */
    for (int t = 0; t < mb_nt; t++) {
        haltz_gpu_3d_triangle_t *tr = &mb_t[t];
        const haltz_gpu_3d_vertex_t *A = &mb_v[tr->a], *B = &mb_v[tr->b], *C = &mb_v[tr->c];
        double nz = (double)(B->x - A->x) * (C->y - A->y) - (double)(B->y - A->y) * (C->x - A->x);
        if (nz > 0) {
            uint16_t s = tr->b;
            tr->b = tr->c;
            tr->c = s;
        }
    }
    mb_commit(0);
    object(0, 0, -60, 0, 120, 0, 0, 0, 256);
    object(1, 0, 60, 0, 120, 0, 0, 0, 256);
    touch();
    uint16_t d0 = stat_drops();
    render(g_fb, BG);
    CHECK(stat_tris() == HALTZ_GPU_3D_POOL_TRIS, "tris %d, want %d", stat_tris(),
          HALTZ_GPU_3D_POOL_TRIS);
    CHECK((uint16_t)(stat_drops() - d0) == 2304 - HALTZ_GPU_3D_POOL_TRIS, "drops %d, want %d",
          stat_drops() - d0, 2304 - HALTZ_GPU_3D_POOL_TRIS);
    /* drops accumulate over prepared frames; the same frame drawn again doesn't add */
    render(g_fb, BG);
    CHECK((uint16_t)(stat_drops() - d0) == 256, "same gen: no new drops");
    touch();
    render(g_fb, BG);
    CHECK((uint16_t)(stat_drops() - d0) == 512, "new gen: drops counted again (%d)",
          stat_drops() - d0);
    write_png(g_fb, "limits.png", 2);

    /* (b) vertices: 4 objects of a 625-vertex mesh with 48 triangles: the 4th doesn't fit */
    scene_reset();
    material(0, HALTZ_GPU_3D_KIND_FLAT | HALTZ_GPU_3D_UNLIT, 100, 1, 0, 0);
    int keep_nt = 48; /* the grid built above, only its first 48 triangles */
    mb_nt = keep_nt;
    mb_commit(0);
    for (int o = 0; o < 4; o++) {
        object(o, 0, -120 + o * 80, 0, 200, 0, 0, 0, 256);
    }
    touch();
    d0 = stat_drops();
    render(g_fb, BG);
    CHECK(stat_tris() == 3 * keep_nt, "vertex budget: tris %d want %d", stat_tris(), 3 * keep_nt);
    CHECK((uint16_t)(stat_drops() - d0) == keep_nt, "vertex budget: drops %d want %d",
          stat_drops() - d0, keep_nt);

    /* (c) clipping reserve: 300 triangles each with one corner behind the near plane -> a
     * quad (4 extra vertices, 2 pieces) each; 512 extra vertices fit 128 of them */
    scene_reset();
    material(0, HALTZ_GPU_3D_KIND_FLAT | HALTZ_GPU_3D_UNLIT | HALTZ_GPU_3D_DOUBLE_SIDED, 100, 1,
             0, 0);
    mb_begin();
    for (int t = 0; t < 300; t++) {
        int x = -150 + t, y = (t % 7) * 10 - 35; /* y != 0: no plane through the eye */
        int a = mb_vert(x, y, 0, 0, 0, 0), b = mb_vert(x, y + 6, 200, 0, 0, 0),
            c = mb_vert(x + 3, y, 200, 0, 0, 0);
        mb_tri(a, b, c, 0, 0, 0, 0, 0, 0, 0);
    }
    mb_commit(0);
    object(0, 0, 0, 0, 0, 0, 0, 0, 256);
    touch();
    d0 = stat_drops();
    render(g_fb, BG);
    int clipped_fit = HALTZ_GPU_3D_CLIP_EXTRA / 4;
    CHECK((uint16_t)(stat_drops() - d0) == 300 - clipped_fit, "clip reserve: drops %d want %d",
          stat_drops() - d0, 300 - clipped_fit);
    CHECK(stat_tris() <= 2 * clipped_fit && stat_tris() > clipped_fit,
          "clip reserve: tris %d (at most %d)", stat_tris(), 2 * clipped_fit);
}

static void mixed_scene(void);

static void test_caching(void) {
    printf("caching by (state, gen)\n");
    mixed_scene();
    render(g_fb, BG);
    /* change geometry without a new gen: the cached frame is drawn */
    g_s.g3d.camera.yaw = (uint16_t)(g_s.g3d.camera.yaw + 3000);
    render(g_fb2, BG);
    CHECK(fb_diff(g_fb, g_fb2) == 0, "same gen: the frame is not prepared again");
    touch();
    render(g_fb2, BG);
    CHECK(fb_diff(g_fb, g_fb2) != 0, "new gen: prepared again");
    /* invalidate also forces it */
    g_s.g3d.camera.yaw = (uint16_t)(g_s.g3d.camera.yaw - 3000);
    render(g_fb2, BG);
    CHECK(fb_diff(g_fb, g_fb2) != 0, "still cached until invalidated");
    gpu_3d_invalidate();
    render(g_fb2, BG);
    CHECK(fb_diff(g_fb, g_fb2) == 0, "invalidate: prepared again");
    /* another state object with the same gen is a different key */
    static gpu_state_t other;
    memcpy(&other, &g_s, sizeof(other));
    other.g3d.camera.yaw = (uint16_t)(other.g3d.camera.yaw + 3000);
    fb_fill(g_fb2, BG);
    for (int y = 0; y < H; y += GPU_3D_STRIP_H) {
        gpu_3d_draw(&other, 0, y, W, GPU_3D_STRIP_H, &g_fb2[y][0], W);
    }
    CHECK(fb_diff(g_fb, g_fb2) != 0, "another state pointer: prepared again");
    /* textures are read live */
    floor_scene(0, 63000, 8);
    render(g_fb, BG);
    g_s.patterns[8][0] ^= 0xFF;
    render(g_fb2, BG);
    CHECK(fb_diff(g_fb, g_fb2) != 0, "patterns are read live (no gen needed)");
}

/* A scene with everything: sphere (SMOOTH), cube (FLAT), floor (TEXTURE), random clutter. */
static void mixed_scene(void) {
    floor_scene(40, 63500, 8);
    gpu_3d_state_t *g = &g_s.g3d;
    g->light = (haltz_gpu_3d_light_t){40960, 9000, 50, 205};
    palette_ramp(160, 16, 255, 140, 40);
    palette_ramp(64, 32, 90, 150, 255);
    material(1, HALTZ_GPU_3D_KIND_SMOOTH, 160, 16, 0, 0);
    material(2, HALTZ_GPU_3D_KIND_FLAT, 64, 32, 0, 0);
    mb_begin();
    mb_sphere(60, 12, 18, 1);
    mb_commit(1);
    object(1, 1, -70, 30, 120, 0, 0, 0, 256);
    mb_begin();
    mb_cube(40, 2);
    for (int i = 0; i < mb_nt; i++) {
        mb_t[i].material = 2;
    }
    mb_orient(true);
    mb_commit(2);
    object(2, 2, 110, 10, 60, 6000, 3000, 1000, 256);
    touch();
}

static void test_pieces(void) {
    printf("strips vs odd-sized pieces\n");
    for (int k = 0; k < 12; k++) {
        if (k == 0) {
            mixed_scene();
        } else if (k == 1) {
            floor_scene(-38, 64500, 1);
        } else {
            random_scene(100 + (uint32_t)k);
            /* mix in SMOOTH and TEXTURE materials */
            for (int i = 0; i < 60; i += 3) {
                material(i, HALTZ_GPU_3D_KIND_SMOOTH, 232, 24, 0, 0);
                material(i + 1, HALTZ_GPU_3D_KIND_TEXTURE, 2, 0, 5, 0);
            }
            texture_pattern(5, 0);
            touch();
        }
        render(g_fb, BG);
        uint32_t save = g_rng;
        g_rng = 777 + (uint32_t)k;
        render_pieces(g_fb2, BG);
        g_rng = save;
        int d = fb_diff(g_fb, g_fb2);
        CHECK(d == 0, "scene %d: %d pixels differ between strips and pieces", k, d);
    }
}

/* Garbage in the 3D state (beyond what the protocol allows) must not crash or write outside. */
static void test_garbage(void) {
    printf("robustness: random bytes in the 3D state\n");
    for (int k = 0; k < 40; k++) {
        g_rng = 9000u + (uint32_t)k;
        scene_reset();
        uint8_t *p = (uint8_t *)&g_s.g3d;
        for (size_t i = 0; i < sizeof(g_s.g3d); i++) {
            p[i] = (uint8_t)rnd();
        }
        if (k % 2) { /* half of them with sane pools, so meshes get drawn */
            for (int m = 0; m < HALTZ_GPU_3D_MESHES; m++) {
                gpu_3d_mesh_t *mm = &g_s.g3d.meshes[m];
                mm->vert0 = (uint16_t)(rnd() % 1024);
                mm->verts = (uint16_t)(rnd() % 1024 + 1);
                mm->tri0 = (uint16_t)(rnd() % 1024);
                mm->tris = (uint16_t)(rnd() % 1024 + 1);
            }
            g_s.g3d.viewport = (haltz_gpu_3d_viewport_t){0, 0, W, H};
            g_s.g3d.camera.near = (uint16_t)(rnd() % 64);
        }
        for (int i = 0; i < HALTZ_GPU_PATTERNS; i++) {
            g_s.patterns[i][rnd() % 128] = (uint8_t)rnd();
        }
        touch();
        /* the output rectangle sits inside a larger buffer: nothing outside it may change */
        static uint8_t buf[H + 2][W + 2];
        memset(buf, 7, sizeof(buf));
        for (int y = 0; y < H; y += GPU_3D_STRIP_H) {
            gpu_3d_draw(&g_s, 0, y, W, GPU_3D_STRIP_H, &buf[y + 1][1], W + 2);
        }
        int outside = 0;
        for (int y = 0; y < H + 2; y++) {
            for (int x = 0; x < W + 2; x++) {
                outside += (y == 0 || y == H + 1 || x == 0 || x == W + 1) && buf[y][x] != 7;
            }
        }
        CHECK(outside == 0, "garbage %d: %d pixels written outside the rectangle", k, outside);
    }
}

static void test_pngs(void) {
    printf("pictures\n");
    /* lit cube on the greys */
    scene_reset();
    g_s.g3d.light = (haltz_gpu_3d_light_t){40960, 9000, 48, 207};
    mb_begin();
    mb_cube(50, 0);
    mb_orient(true);
    mb_commit(0);
    object(0, 0, 0, 0, 220, 5000, 3500, 0, 256);
    g_s.palette[BG] = rgb565(30, 30, 60);
    touch();
    render(g_fb, BG);
    write_png(g_fb, "cube.png", 2);

    /* SMOOTH sphere */
    scene_reset();
    g_s.g3d.light = (haltz_gpu_3d_light_t){40960, 9000, 40, 215};
    palette_ramp(160, 16, 255, 140, 40);
    material(0, HALTZ_GPU_3D_KIND_SMOOTH, 160, 16, 0, 0);
    mb_begin();
    mb_sphere(80, 16, 24, 0);
    mb_commit(0);
    object(0, 0, 0, 0, 230, 0, 0, 0, 256);
    g_s.palette[BG] = rgb565(30, 30, 60);
    touch();
    render(g_fb, BG);
    write_png(g_fb, "sphere.png", 2);

    mixed_scene();
    render(g_fb, BG);
    write_png(g_fb, "mixed.png", 2);
    uint16_t t, d;
    gpu_3d_stats(&t, &d);
    printf("  mixed scene: %d triangles\n", t);

    /* timing on this PC, for a rough idea */
    clock_t c0 = clock();
    int frames = 0;
    while (clock() - c0 < CLOCKS_PER_SEC / 2) {
        touch();
        render(g_fb, BG);
        frames++;
    }
    printf("  mixed scene on this PC: %.2f ms per frame (prepare + draw)\n",
           1000.0 * (double)(clock() - c0) / CLOCKS_PER_SEC / frames);
}

int main(int argc, char **argv) {
    g_png_dir = argc > 1 ? argv[1] : NULL;
    test_conventions();
    test_depth_crossing();
    test_backface();
    test_shared_edges();
    test_inside_box();
    test_viewport();
    test_flat_smooth();
    test_texture();
    test_floor_perspective();
    test_limits();
    test_caching();
    test_pieces();
    test_reference();
    test_garbage();
    test_pngs();
    if (g_fail) {
        printf("test_3d: %d FAILED\n", g_fail);
        return 1;
    }
    printf("test_3d: all passed\n");
    return 0;
}
