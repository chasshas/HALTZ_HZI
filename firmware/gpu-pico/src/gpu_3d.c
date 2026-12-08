/*
 * GPU 3D layer renderer (contract: gpu_3d.h; design: docs/gpu-hdmi-3d-v1.md sections 4 and 5).
 * Portable C, single-precision floats only (every constant has an f suffix), no malloc.
 *
 * Conventions (section 5): left-handed, x right, y up, z forward. Rotation = yaw * pitch * roll
 * (roll is applied first): yaw about y (positive turns right: +z towards +x), pitch about x
 * (positive = nose up: +z towards +y), roll about z (positive rolls right: +y towards +x).
 * Front faces are clockwise as seen from the front: in camera space, with corners a, b, c,
 * n = (b - a) x (c - a) points out of the front, and the face is front-facing if n . a < 0.
 *
 * PREPARE, once per (state pointer, s->g3d.gen), on the first draw:
 *   frame: viewport (clipped to the screen), focal length f = (w / 2) / tan(fov / 2), centre of
 *   the viewport, the light in camera space.
 *   per visible object with a defined mesh:
 *     1. matrix camera <- model (float), bounding sphere (extent x sqrt 3 x scale) against the
 *        near, far and four side planes; the object's vertices must fit the 2,048-vertex frame
 *        budget, else all its triangles are counted as drops.
 *     2. vertices into camera space, with an outcode (behind near, beyond far, outside each
 *        side of the view, outside the guard band) and N . L in object space (normals
 *        normalised here; a zero normal means "use the face normal").
 *     3. triangles: rejected if all corners are outside one plane (or all beyond far); back
 *        faces culled unless DOUBLE_SIDED (back faces of those are lit from behind); face light
 *        from the face normal (FLAT, and SMOOTH corners without a normal). A triangle with
 *        every corner in front of near and inside the guard band (+-16,384 pixels) becomes one
 *        record pointing at the object's vertices. Otherwise it is clipped in camera space
 *        against the near plane and, if needed, the guard band (Sutherland-Hodgman; an edge's
 *        cut point is computed the same way whichever triangle owns it, so neighbours stay
 *        watertight); the polygon's corners become extra vertices carrying their own u, v and
 *        light, and it is drawn as a fan. Budgets: plain records <= HALTZ_GPU_3D_POOL_TRIS;
 *        clipped pieces may also use the HALTZ_GPU_3D_CLIP_EXTRA reserve, extra vertices
 *        <= HALTZ_GPU_3D_CLIP_EXTRA. A source triangle that doesn't fit counts as one drop.
 *     4. the object's vertices are projected (1/16 pixel, 1/z), records get their bottom row,
 *        records covering no pixel centre of the viewport are removed.
 *   records sorted by top row (in-place counting sort), g_row0[r] = first record with top >= r.
 *
 * DRAW, per rectangle: clear the depth strip, then scan-convert every record with top < the
 * rectangle's bottom and bottom >= its top (the walk ends at g_row0[bottom]):
 *   - coverage: pixel centre (px + 0.5, py + 0.5) against edges between vertices snapped to
 *     1/16 pixel, top-left rule (rows Y0 <= Ys < Y2, columns xl <= Xs < xr), computed with an
 *     exact integer edge walk (quotient + remainder, int64 only at setup). The same edge gives
 *     the same column in every triangle and every row, so shared edges have no gaps or double
 *     pixels, and the result doesn't depend on how the screen is cut into rectangles.
 *   - attributes: plane equations set up in float from the snapped vertices; per row they are
 *     evaluated at an anchor that depends only on the triangle and the row (the span start
 *     inside the viewport) and stepped in fixed point from there, so pixel values are the same
 *     for any rectangle split.
 *   - depth: near / z in Q16.15 (65535 at the near plane), 16 bits stored; a pixel is written if
 *     its depth is larger than the stored one (depth cleared to 0).
 *   - FLAT: colour + light x shades / 256. SMOOTH: shade interpolated (8.16 ramp entries),
 *     4 x 4 ordered dither by screen position. TEXTURE: u / z, v / z, 1 / z planes; exact u, v
 *     at the span ends and at every screen column that is a multiple of 16, linear in between;
 *     texel 0 is transparent (no colour, no depth write).
 */
#include "gpu_3d.h"

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#define SCR_W  HALTZ_GPU_SCREEN_W
#define SCR_H  HALTZ_GPU_SCREEN_H
#define POOL_V HALTZ_GPU_3D_POOL_VERTS
#define POOL_T HALTZ_GPU_3D_POOL_TRIS
#define EXTRA  HALTZ_GPU_3D_CLIP_EXTRA
#define NV_MAX (POOL_V + EXTRA) /* transformed vertices: objects' then clipping's */
#define NT_MAX (POOL_T + EXTRA) /* visible triangle records */

#define GUARD_PX  16384.0f    /* vertices further from the viewport centre are clipped */
#define NO_NORMAL INT16_MIN   /* vertex normal (0, 0, 0): use the face normal */
#define DEPTH_ONE 2147450880.0f /* near / z = 1 in Q16.15 (65535 << 15) */
#define MAX_POLY  9           /* 3 corners + 1 per clip plane (5) + 1 spare */

#if defined(__GNUC__)
#define NOINLINE __attribute__((noinline))
#else
#define NOINLINE
#endif

/* The draw path runs from RAM on the Pico (as gpu_render.c), not through the flash cache. */
#if defined(GPU_RENDER_IN_RAM) && GPU_RENDER_IN_RAM
#define HOT __attribute__((section(".time_critical.gpu_3d")))
#else
#define HOT
#endif

_Static_assert(NV_MAX <= 4096, "record vertex indices are 12 bits");
_Static_assert(POOL_T <= 2048, "record source triangle index is 11 bits");
_Static_assert(SCR_H <= 256, "record bottom row is 8 bits");

/* ---- working memory ---------------------------------------------------------------------- */

enum { OC_NEAR = 1, OC_FAR = 2, OC_L = 4, OC_R = 8, OC_T = 16, OC_B = 32, OC_GUARD = 64 };
#define OC_REJECT (OC_NEAR | OC_FAR | OC_L | OC_R | OC_T | OC_B) /* all corners: invisible */
#define OC_CLIP   (OC_NEAR | OC_GUARD)                           /* any corner: clip */

/* A transformed vertex: camera space while its object is prepared, then screen space. */
typedef struct {
    union {
        struct {
            float x, y, z;
        } c;
        struct {
            int32_t X, Y; /* 1/16 pixel */
            float iz;     /* 1 / z */
        } s;
    } p;
    int16_t l;  /* object vertex: N . L, Q14, or NO_NORMAL. Clipping vertex: light x 64 */
    uint8_t oc; /* OC_* (object vertices) */
    uint8_t pad;
} xv_t;
_Static_assert(sizeof(xv_t) == 16, "16 bytes per transformed vertex (section 3)");

/*
 * A visible triangle, packed in 64 bits: corners (12 bits each, indices into g_v), source
 * triangle in the pool (11 bits: material and texture coordinates), CLIPPED (corners are
 * clipping vertices that carry their own u, v and light), FLIP (back face of a double-sided
 * material: vertex N . L is negated), face light / 2 (7 bits), bottom row.
 */
#define R_V(r, k)  ((unsigned)((r) >> (12 * (k))) & 0xFFFu)
#define R_SRC(r)   ((unsigned)((r) >> 36) & 0x7FFu)
#define R_CLIPPED  ((uint64_t)1 << 47)
#define R_FLIP     ((uint64_t)1 << 48)
#define R_LIGHT(r) ((int)(((r) >> 49) & 0x7Fu) * 2 + 1)
#define R_BOT(r)   ((int)((r) >> 56))

static uint64_t rec_make(unsigned a, unsigned b, unsigned c, unsigned src, uint64_t flags,
                         int light) {
    return (uint64_t)a | (uint64_t)b << 12 | (uint64_t)c << 24 | (uint64_t)src << 36 | flags |
           (uint64_t)((unsigned)light >> 1) << 49;
}

static uint64_t rec_set_bot(uint64_t r, int bot) {
    return (r & ~((uint64_t)0xFF << 56)) | (uint64_t)bot << 56;
}

typedef struct {
    int vx0, vy0, vx1, vy1; /* viewport, clipped to the screen; empty = nothing to draw */
    float cx, cy, f;        /* projection: centre and focal length, pixels */
    float tx, ty, gk;       /* half-width / f, half-height / f, guard / f */
    float near, far;
    float ambient, diffuse;
    float depth_k; /* near x 65535 x 32768: depth in Q16.15 = depth_k / z */
} frame_t;

static xv_t g_v[NV_MAX];
static uint16_t g_uv[EXTRA][2]; /* u, v of clipping vertices, 8.8 texels */
static uint64_t g_t[NT_MAX];
static int g_nt;                       /* records */
static uint16_t g_row0[SCR_H + 1];     /* first record whose top row is >= r */
static union {
    uint16_t z[GPU_3D_STRIP_H][SCR_W]; /* depth strip (draw) */
    uint16_t next[SCR_H];              /* counting sort (prepare) */
} g_zb;
static frame_t g_f;

static const gpu_state_t *g_key;
static uint32_t g_key_gen;
static bool g_valid;
static uint16_t g_stat_tris, g_stat_drops;

/* ---- small helpers ----------------------------------------------------------------------- */

static inline int mini(int a, int b) {
    return a < b ? a : b;
}
static inline int maxi(int a, int b) {
    return a > b ? a : b;
}
static inline float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}
/* Round half away from zero; v must fit an int32. */
static inline int32_t fround(float v) {
    return (int32_t)(v < 0.0f ? v - 0.5f : v + 0.5f);
}
/* ceil(a / 16) */
static inline int32_t ceil16(int32_t a) {
    return -((-a) >> 4);
}

/* ---- matrices ---------------------------------------------------------------------------- */

typedef struct {
    float m[3][3];
} m3_t;

static void m3_mul(m3_t *o, const m3_t *a, const m3_t *b) {
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            o->m[i][j] = a->m[i][0] * b->m[0][j] + a->m[i][1] * b->m[1][j] + a->m[i][2] * b->m[2][j];
        }
    }
}

static void m3_transpose(m3_t *o, const m3_t *a) {
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            o->m[i][j] = a->m[j][i];
        }
    }
}

static void m3_apply(float o[3], const m3_t *a, const float v[3]) {
    for (int i = 0; i < 3; i++) {
        o[i] = a->m[i][0] * v[0] + a->m[i][1] * v[1] + a->m[i][2] * v[2];
    }
}

/* World <- local rotation for binary angles: yaw * pitch * roll. */
static void m3_rot(m3_t *o, uint16_t yaw, uint16_t pitch, uint16_t roll) {
    const float k = 6.28318531f / 65536.0f;
    float sy = sinf((float)yaw * k), cy = cosf((float)yaw * k);
    float sp = sinf((float)pitch * k), cp = cosf((float)pitch * k);
    float sr = sinf((float)roll * k), cr = cosf((float)roll * k);
    const m3_t ry = {{{cy, 0.0f, sy}, {0.0f, 1.0f, 0.0f}, {-sy, 0.0f, cy}}};
    const m3_t rx = {{{1.0f, 0.0f, 0.0f}, {0.0f, cp, sp}, {0.0f, -sp, cp}}};
    const m3_t rz = {{{cr, sr, 0.0f}, {-sr, cr, 0.0f}, {0.0f, 0.0f, 1.0f}}};
    m3_t t;
    m3_mul(&t, &rx, &rz);
    m3_mul(o, &ry, &t);
}

/* ---- prepare ----------------------------------------------------------------------------- */

static uint8_t outcode(const frame_t *F, float x, float y, float z) {
    uint8_t oc = 0;
    if (z < F->near) {
        oc |= OC_NEAR;
    }
    if (z > F->far) {
        oc |= OC_FAR;
    }
    float hx = F->tx * z, hy = F->ty * z, g = F->gk * z;
    if (x < -hx) {
        oc |= OC_L;
    }
    if (x > hx) {
        oc |= OC_R;
    }
    if (y > hy) {
        oc |= OC_T;
    }
    if (y < -hy) {
        oc |= OC_B;
    }
    if (x < -g || x > g || y < -g || y > g) {
        oc |= OC_GUARD;
    }
    return oc;
}

/*
 * Camera space -> screen. One out-of-line copy, so a vertex shared by a plain and a clipped
 * triangle gets bit-identical coordinates (no call site may contract the maths differently).
 */
static NOINLINE void project(const frame_t *F, float x, float y, float z, xv_t *o) {
    if (z < 0.5f * F->near) {
        z = 0.5f * F->near; /* only reachable by rounding in clipping */
    }
    float r = 1.0f / z;
    float sx = clampf(F->cx + F->f * x * r, -32768.0f, 32768.0f);
    float sy = clampf(F->cy - F->f * y * r, -32768.0f, 32768.0f);
    o->p.s.X = fround(sx * 16.0f);
    o->p.s.Y = fround(sy * 16.0f);
    o->p.s.iz = r;
}

/* Light level 0..255 of a vertex: N . L in Q14 (or NO_NORMAL: the face light). */
HOT static float vertex_light(const frame_t *F, int16_t ndl, bool flip, bool unlit, float face) {
    if (unlit) {
        return 255.0f;
    }
    if (ndl == NO_NORMAL) {
        return face;
    }
    float d = (float)ndl * (1.0f / 16384.0f);
    if (flip) {
        d = -d;
    }
    float l = F->ambient + F->diffuse * (d > 0.0f ? d : 0.0f);
    return l > 255.0f ? 255.0f : l;
}

typedef struct {
    float x, y, z, u, v, l;
} cv_t;

/* Signed distance to clip plane p (inside >= 0): 0 near, 1-4 guard left, right, top, bottom. */
static float plane_dist(const frame_t *F, int p, const cv_t *v) {
    switch (p) {
    case 0:
        return v->z - F->near;
    case 1:
        return v->x + F->gk * v->z;
    case 2:
        return F->gk * v->z - v->x;
    case 3:
        return F->gk * v->z - v->y;
    default:
        return v->y + F->gk * v->z;
    }
}

static bool cv_before(const cv_t *a, const cv_t *b) {
    if (a->z != b->z) {
        return a->z < b->z;
    }
    if (a->x != b->x) {
        return a->x < b->x;
    }
    return a->y < b->y;
}

/* Point where edge a-b crosses the plane. Canonical: the same for a-b and b-a. */
static void cv_cut(cv_t *o, const cv_t *a, const cv_t *b, float da, float db) {
    if (cv_before(b, a)) {
        const cv_t *t = a;
        a = b;
        b = t;
        float td = da;
        da = db;
        db = td;
    }
    float t = da / (da - db);
    o->x = a->x + t * (b->x - a->x);
    o->y = a->y + t * (b->y - a->y);
    o->z = a->z + t * (b->z - a->z);
    o->u = a->u + t * (b->u - a->u);
    o->v = a->v + t * (b->v - a->v);
    o->l = a->l + t * (b->l - a->l);
}

static int clip_poly(const frame_t *F, int p, const cv_t *in, int n, cv_t *out) {
    int m = 0;
    for (int i = 0; i < n; i++) {
        const cv_t *a = &in[i], *b = &in[i + 1 == n ? 0 : i + 1];
        float da = plane_dist(F, p, a), db = plane_dist(F, p, b);
        if (da >= 0.0f) {
            out[m++] = *a;
        }
        if ((da >= 0.0f) != (db >= 0.0f)) {
            cv_cut(&out[m++], a, b, da, db);
        }
    }
    return m;
}

/* Rows and columns of the viewport a triangle covers; false if it covers no pixel centre. */
static bool rec_rows(const frame_t *F, uint64_t r, int *top, int *bot) {
    const xv_t *a = &g_v[R_V(r, 0)], *b = &g_v[R_V(r, 1)], *c = &g_v[R_V(r, 2)];
    int32_t y0 = a->p.s.Y, y1 = b->p.s.Y, y2 = c->p.s.Y;
    int32_t ymin = y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2);
    int32_t ymax = y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2);
    int32_t x0 = a->p.s.X, x1 = b->p.s.X, x2 = c->p.s.X;
    int32_t xmin = x0 < x1 ? (x0 < x2 ? x0 : x2) : (x1 < x2 ? x1 : x2);
    int32_t xmax = x0 > x1 ? (x0 > x2 ? x0 : x2) : (x1 > x2 ? x1 : x2);
    int t = maxi(ceil16(ymin - 8), F->vy0), e = mini(ceil16(ymax - 8), F->vy1);
    int l = maxi(ceil16(xmin - 8), F->vx0), rr = mini(ceil16(xmax - 8), F->vx1);
    *top = t;
    *bot = e - 1;
    return t < e && l < rr;
}

static int rec_top(const frame_t *F, uint64_t r) {
    int32_t y0 = g_v[R_V(r, 0)].p.s.Y, y1 = g_v[R_V(r, 1)].p.s.Y, y2 = g_v[R_V(r, 2)].p.s.Y;
    int32_t ymin = y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2);
    return maxi(ceil16(ymin - 8), F->vy0);
}

typedef struct {
    int nv;  /* object vertices used */
    int ncv; /* clipping vertices used */
    unsigned drops;
} budget_t;

static void prepare_object(const gpu_state_t *s, const haltz_gpu_3d_object_t *ob,
                           const m3_t *cam_t, const float lw[3], budget_t *bud) {
    const gpu_3d_state_t *g = &s->g3d;
    const frame_t *F = &g_f;
    const gpu_3d_mesh_t *m = &g->meshes[ob->mesh % HALTZ_GPU_3D_MESHES];
    if (m->verts == 0 || m->tris == 0 || m->vert0 + m->verts > POOL_V ||
        m->tri0 + m->tris > POOL_T || ob->scale == 0) {
        return;
    }
    float sc = (float)ob->scale * (1.0f / 256.0f);

    /* 1. matrix and bounding sphere */
    m3_t ro, rot, mm;
    m3_rot(&ro, ob->yaw, ob->pitch, ob->roll);
    m3_mul(&rot, cam_t, &ro);
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            mm.m[i][j] = rot.m[i][j] * sc;
        }
    }
    const haltz_gpu_3d_camera_t *cam = &g->camera;
    float rel[3] = {(float)ob->x - (float)cam->x, (float)ob->y - (float)cam->y,
                    (float)ob->z - (float)cam->z};
    float t[3];
    m3_apply(t, cam_t, rel);
    float rad = (float)m->extent * 1.7320509f * sc;
    float nx = 1.0f / sqrtf(1.0f + F->tx * F->tx), ny = 1.0f / sqrtf(1.0f + F->ty * F->ty);
    if (t[2] + rad < F->near || t[2] - rad > F->far || (t[0] + F->tx * t[2]) * nx < -rad ||
        (F->tx * t[2] - t[0]) * nx < -rad || (t[1] + F->ty * t[2]) * ny < -rad ||
        (F->ty * t[2] - t[1]) * ny < -rad) {
        return;
    }
    if (bud->nv + m->verts > POOL_V) {
        bud->drops += m->tris;
        return;
    }
    const int vb = bud->nv;
    bud->nv += m->verts;

    /* light in object space (rotation only: scale is uniform) */
    m3_t ro_t;
    m3_transpose(&ro_t, &ro);
    float lo[3];
    m3_apply(lo, &ro_t, lw);
    float lc[3];
    m3_apply(lc, cam_t, lw);

    /* 2. vertices into camera space */
    const haltz_gpu_3d_vertex_t *pv = &g->vert_pool[m->vert0];
    for (int k = 0; k < m->verts; k++) {
        float x = (float)pv[k].x, y = (float)pv[k].y, z = (float)pv[k].z;
        xv_t *o = &g_v[vb + k];
        float cx = mm.m[0][0] * x + mm.m[0][1] * y + mm.m[0][2] * z + t[0];
        float cy = mm.m[1][0] * x + mm.m[1][1] * y + mm.m[1][2] * z + t[1];
        float cz = mm.m[2][0] * x + mm.m[2][1] * y + mm.m[2][2] * z + t[2];
        o->p.c.x = cx;
        o->p.c.y = cy;
        o->p.c.z = cz;
        o->oc = outcode(F, cx, cy, cz);
        int n2 = pv[k].nx * pv[k].nx + pv[k].ny * pv[k].ny + pv[k].nz * pv[k].nz;
        if (n2 == 0) {
            o->l = NO_NORMAL;
        } else {
            float d = ((float)pv[k].nx * lo[0] + (float)pv[k].ny * lo[1] + (float)pv[k].nz * lo[2]) /
                      sqrtf((float)n2);
            o->l = (int16_t)fround(clampf(d, -1.0f, 1.0f) * 16384.0f);
        }
    }

    /* 3. triangles */
    const int r0 = g_nt;
    for (int j = 0; j < m->tris; j++) {
        const unsigned src = m->tri0 + (unsigned)j;
        const haltz_gpu_3d_triangle_t *tr = &g->tri_pool[src];
        if (tr->a >= m->verts || tr->b >= m->verts || tr->c >= m->verts) {
            continue;
        }
        const haltz_gpu_3d_material_t *mat = &g->materials[tr->material % HALTZ_GPU_3D_MATERIALS];
        const unsigned kind = mat->kind_flags & HALTZ_GPU_3D_KIND_MASK;
        if (kind > HALTZ_GPU_3D_KIND_TEXTURE) {
            continue; /* reserved kind: draws nothing */
        }
        const unsigned ia = (unsigned)vb + tr->a, ib = (unsigned)vb + tr->b,
                       ic = (unsigned)vb + tr->c;
        const xv_t *A = &g_v[ia], *B = &g_v[ib], *C = &g_v[ic];
        if (A->oc & B->oc & C->oc & OC_REJECT) {
            continue;
        }
        float e1x = B->p.c.x - A->p.c.x, e1y = B->p.c.y - A->p.c.y, e1z = B->p.c.z - A->p.c.z;
        float e2x = C->p.c.x - A->p.c.x, e2y = C->p.c.y - A->p.c.y, e2z = C->p.c.z - A->p.c.z;
        float fnx = e1y * e2z - e1z * e2y, fny = e1z * e2x - e1x * e2z, fnz = e1x * e2y - e1y * e2x;
        float facing = fnx * A->p.c.x + fny * A->p.c.y + fnz * A->p.c.z;
        bool front = facing < 0.0f;
        if (facing == 0.0f || (!front && !(mat->kind_flags & HALTZ_GPU_3D_DOUBLE_SIDED))) {
            continue;
        }
        const bool unlit = (mat->kind_flags & HALTZ_GPU_3D_UNLIT) != 0;
        float face = 255.0f;
        if (!unlit) {
            float len = sqrtf(fnx * fnx + fny * fny + fnz * fnz);
            float d = (fnx * lc[0] + fny * lc[1] + fnz * lc[2]) / len;
            if (!front) {
                d = -d;
            }
            face = F->ambient + F->diffuse * (d > 0.0f ? d : 0.0f);
            face = face > 255.0f ? 255.0f : face;
        }
        int face_i = (int)face; /* 0..255 */
        const uint64_t flip = front ? 0 : R_FLIP;

        if (!((A->oc | B->oc | C->oc) & OC_CLIP)) {
            if (g_nt >= POOL_T) {
                bud->drops++;
                continue;
            }
            g_t[g_nt++] = rec_make(ia, ib, ic, src, flip, face_i);
            continue;
        }

        /* clipped: corners carry u, v and light */
        cv_t pa[MAX_POLY], pb[MAX_POLY];
        const xv_t *cor[3] = {A, B, C};
        float facel = (float)((face_i >> 1) * 2 + 1); /* what R_LIGHT gives back */
        for (int k = 0; k < 3; k++) {
            pa[k].x = cor[k]->p.c.x;
            pa[k].y = cor[k]->p.c.y;
            pa[k].z = cor[k]->p.c.z;
            pa[k].u = (float)tr->uv[2 * k];
            pa[k].v = (float)tr->uv[2 * k + 1];
            pa[k].l = kind == HALTZ_GPU_3D_KIND_SMOOTH
                          ? vertex_light(F, cor[k]->l, !front, unlit, facel)
                          : facel;
        }
        int n = 3;
        cv_t *cur = pa, *oth = pb;
        if ((A->oc | B->oc | C->oc) & OC_NEAR) {
            n = clip_poly(F, 0, cur, n, oth);
            cv_t *sw = cur;
            cur = oth;
            oth = sw;
        }
        for (int p = 1; p <= 4 && n >= 3; p++) {
            bool out = false;
            for (int k = 0; k < n; k++) {
                out = out || plane_dist(F, p, &cur[k]) < 0.0f;
            }
            if (out) {
                n = clip_poly(F, p, cur, n, oth);
                cv_t *sw = cur;
                cur = oth;
                oth = sw;
            }
        }
        if (n < 3) {
            continue;
        }
        if (g_nt + (n - 2) > NT_MAX || bud->ncv + n > EXTRA) {
            bud->drops++;
            continue;
        }
        const unsigned base = (unsigned)(POOL_V + bud->ncv);
        for (int k = 0; k < n; k++) {
            xv_t *o = &g_v[base + (unsigned)k];
            project(F, cur[k].x, cur[k].y, cur[k].z, o);
            o->l = (int16_t)fround(clampf(cur[k].l, 0.0f, 255.0f) * 64.0f);
            o->oc = 0;
            g_uv[bud->ncv + k][0] = (uint16_t)fround(clampf(cur[k].u, 0.0f, 255.0f) * 256.0f);
            g_uv[bud->ncv + k][1] = (uint16_t)fround(clampf(cur[k].v, 0.0f, 255.0f) * 256.0f);
        }
        bud->ncv += n;
        for (int k = 1; k + 1 < n; k++) {
            g_t[g_nt++] =
                rec_make(base, base + (unsigned)k, base + (unsigned)k + 1, src, R_CLIPPED | flip, face_i);
        }
    }

    /* 4. project the object's vertices, then rows of its records */
    for (int k = 0; k < m->verts; k++) {
        xv_t *o = &g_v[vb + k];
        if (o->oc & OC_CLIP) {
            o->p.s.X = 0; /* only clipped triangles use it, through their own copies */
            o->p.s.Y = 0;
            o->p.s.iz = 0.0f;
            continue;
        }
        float x = o->p.c.x, y = o->p.c.y, z = o->p.c.z;
        project(F, x, y, z, o);
    }
    int w = r0;
    for (int i = r0; i < g_nt; i++) {
        int top, bot;
        if (rec_rows(F, g_t[i], &top, &bot)) {
            g_t[w++] = rec_set_bot(g_t[i], bot);
        }
    }
    g_nt = w;
}

static void sort_by_top(void) {
    const frame_t *F = &g_f;
    uint16_t *next = g_zb.next;
    memset(g_row0, 0, sizeof(g_row0));
    for (int i = 0; i < g_nt; i++) {
        g_row0[rec_top(F, g_t[i]) + 1]++;
    }
    for (int r = 1; r <= SCR_H; r++) {
        g_row0[r] = (uint16_t)(g_row0[r] + g_row0[r - 1]);
    }
    memcpy(next, g_row0, SCR_H * sizeof(uint16_t));
    for (int b = 0; b < SCR_H; b++) {
        while (next[b] < g_row0[b + 1]) {
            uint64_t r = g_t[next[b]];
            int k = rec_top(F, r);
            if (k == b) {
                next[b]++;
            } else {
                g_t[next[b]] = g_t[next[k]];
                g_t[next[k]++] = r;
            }
        }
    }
}

static void prepare(const gpu_state_t *s) {
    const gpu_3d_state_t *g = &s->g3d;
    frame_t *F = &g_f;
    budget_t bud = {0, 0, 0};
    g_nt = 0;

    const haltz_gpu_3d_viewport_t *vp = &g->viewport;
    F->vx0 = mini(vp->x, SCR_W);
    F->vy0 = mini(vp->y, SCR_H);
    F->vx1 = mini(vp->x + vp->w, SCR_W);
    F->vy1 = mini(vp->y + vp->h, SCR_H);
    if (F->vx1 > F->vx0 && F->vy1 > F->vy0) {
        const haltz_gpu_3d_camera_t *cam = &g->camera;
        int fov = cam->fov < HALTZ_GPU_3D_FOV_MIN   ? HALTZ_GPU_3D_FOV_MIN
                  : cam->fov > HALTZ_GPU_3D_FOV_MAX ? HALTZ_GPU_3D_FOV_MAX
                                                    : cam->fov;
        F->near = cam->near < 1 ? 1.0f : (float)cam->near;
        F->far = cam->far > cam->near ? (float)cam->far : F->near + 1.0f;
        F->tx = tanf((float)fov * (3.14159265f / 360.0f));
        F->f = 0.5f * (float)vp->w / F->tx;
        F->ty = 0.5f * (float)vp->h / F->f;
        F->gk = GUARD_PX / F->f;
        F->cx = (float)vp->x + 0.5f * (float)vp->w;
        F->cy = (float)vp->y + 0.5f * (float)vp->h;
        F->ambient = (float)g->light.ambient;
        F->diffuse = (float)g->light.diffuse;
        F->depth_k = F->near * 65535.0f * 32768.0f;

        m3_t rc, rc_t, rl;
        m3_rot(&rc, cam->yaw, cam->pitch, cam->roll);
        m3_transpose(&rc_t, &rc);
        m3_rot(&rl, g->light.yaw, g->light.pitch, 0);
        const float lw[3] = {rl.m[0][2], rl.m[1][2], rl.m[2][2]}; /* towards the light */

        for (int i = 0; i < HALTZ_GPU_3D_OBJECTS; i++) {
            const haltz_gpu_3d_object_t *ob = &g->objects[i];
            if (ob->flags & HALTZ_GPU_3D_OBJ_VISIBLE) {
                prepare_object(s, ob, &rc_t, lw, &bud);
            }
        }
    } else {
        F->vx0 = F->vx1 = F->vy0 = F->vy1 = 0;
    }
    sort_by_top();
    g_stat_tris = (uint16_t)g_nt;
    g_stat_drops = (uint16_t)(g_stat_drops + bud.drops);
}

/* ---- draw -------------------------------------------------------------------------------- */

/* Thresholds of the 4 x 4 ordered dither in 8.16 ramp entries, minus one half: (b + 0.5) / 16 - 0.5 */
static const int32_t k_dither[4][4] = {
    {0 * 4096 - 30720, 8 * 4096 - 30720, 2 * 4096 - 30720, 10 * 4096 - 30720},
    {12 * 4096 - 30720, 4 * 4096 - 30720, 14 * 4096 - 30720, 6 * 4096 - 30720},
    {3 * 4096 - 30720, 11 * 4096 - 30720, 1 * 4096 - 30720, 9 * 4096 - 30720},
    {15 * 4096 - 30720, 7 * 4096 - 30720, 13 * 4096 - 30720, 5 * 4096 - 30720},
};

/*
 * Texel addresses. A texture is 1x1, 2x2 or 4x4 patterns laid out row by row; a pattern is
 * 16 rows of 8 bytes, high nibble = left texel. Byte of texel (tx, ty) from the first pattern:
 * k_tex_x[tx] + k_tex_y[size][ty].
 */
#define TX(t)     ((((t) >> 4) << 7) + (((t)&15) >> 1))
#define TY(s, t)  ((((t) >> 4) << (7 + (s))) + (((t)&15) << 3))
#define TX8(t)    TX(t), TX(t + 1), TX(t + 2), TX(t + 3), TX(t + 4), TX(t + 5), TX(t + 6), TX(t + 7)
#define TY8(s, t) TY(s, t), TY(s, t + 1), TY(s, t + 2), TY(s, t + 3), TY(s, t + 4), TY(s, t + 5), \
                  TY(s, t + 6), TY(s, t + 7)
#define TY64(s)   {TY8(s, 0), TY8(s, 8), TY8(s, 16), TY8(s, 24), TY8(s, 32), TY8(s, 40), \
                   TY8(s, 48), TY8(s, 56)}
static const uint16_t k_tex_x[64] = {TX8(0),  TX8(8),  TX8(16), TX8(24),
                                     TX8(32), TX8(40), TX8(48), TX8(56)};
static const uint16_t k_tex_y[HALTZ_GPU_3D_TEX_MAX + 1][64] = {TY64(0), TY64(1), TY64(2)};

/*
 * Exact edge walk. For an edge from (x0, y0) to (x1, y1), y0 < y1 (1/16 pixel), the first pixel
 * column whose centre is at or right of the edge on row py is ceil(N / D) with
 * N = (x0 - 8) dy + (16 py + 8 - y0) dx, D = 16 dy. Kept as q + r / D, 0 <= r < D.
 */
typedef struct {
    int32_t q, r, sq, sr, d;
} edge_t;

HOT static void fdiv(int64_t n, int32_t d, int32_t *q, int32_t *r) {
    if (n >= INT32_MIN && n <= INT32_MAX) {
        int32_t n32 = (int32_t)n, q32 = n32 / d, r32 = n32 - q32 * d;
        if (r32 < 0) {
            q32--;
            r32 += d;
        }
        *q = q32;
        *r = r32;
    } else {
        int64_t q64 = n / d, r64 = n - q64 * d;
        if (r64 < 0) {
            q64--;
            r64 += d;
        }
        *q = (int32_t)q64;
        *r = (int32_t)r64;
    }
}

HOT static void edge_init(edge_t *e, int32_t x0, int32_t y0, int32_t x1, int32_t y1, int py) {
    int32_t dy = y1 - y0, dx = x1 - x0;
    e->d = dy * 16;
    fdiv((int64_t)(x0 - 8) * dy + (int64_t)(py * 16 + 8 - y0) * dx, e->d, &e->q, &e->r);
    fdiv((int64_t)dx * 16, e->d, &e->sq, &e->sr);
}

static inline int edge_x(const edge_t *e) {
    return e->q + (e->r != 0);
}

static inline void edge_step(edge_t *e) {
    e->q += e->sq;
    e->r += e->sr;
    if (e->r >= e->d) {
        e->r -= e->d;
        e->q++;
    }
}

/* value at pixel centre (px, py) = a + gx (px + 0.5 - x0) + gy (py + 0.5 - y0) */
typedef struct {
    float a, gx, gy;
} plane_t;

typedef struct {
    float x0, y0;
    float e1x, e1y, e2x, e2y, idet;
} tri_geo_t;

HOT static plane_t plane(const tri_geo_t *t, float a0, float a1, float a2) {
    plane_t p;
    float d1 = a1 - a0, d2 = a2 - a0;
    p.a = a0;
    p.gx = (d1 * t->e2y - d2 * t->e1y) * t->idet;
    p.gy = (d2 * t->e1x - d1 * t->e2x) * t->idet;
    return p;
}

typedef struct {
    plane_t u, v, w;
    float x0, y0, wmin;
} tex_planes_t;

/* Exact (perspective-correct) u, v at a pixel centre, 16.16 texels. One out-of-line copy. */
HOT static NOINLINE void tex_eval(const tex_planes_t *t, int px, int py, int32_t *u, int32_t *v) {
    float fx = (float)px + 0.5f - t->x0, fy = (float)py + 0.5f - t->y0;
    float w = t->w.a + t->w.gx * fx + t->w.gy * fy;
    if (w < t->wmin) {
        w = t->wmin;
    }
    float r = 65536.0f / w;
    *u = fround(clampf((t->u.a + t->u.gx * fx + t->u.gy * fy) * r, -536870912.0f, 536870912.0f));
    *v = fround(clampf((t->v.a + t->v.gx * fx + t->v.gy * fy) * r, -536870912.0f, 536870912.0f));
}

HOT static void raster(const gpu_state_t *s, uint64_t rec, int cx0, int cy0, int cx1, int cy1,
                   int ox, int oy, uint8_t *out, int stride) {
    const frame_t *F = &g_f;
    const xv_t *v[3] = {&g_v[R_V(rec, 0)], &g_v[R_V(rec, 1)], &g_v[R_V(rec, 2)]};
    const int32_t X[3] = {v[0]->p.s.X, v[1]->p.s.X, v[2]->p.s.X};
    const int32_t Y[3] = {v[0]->p.s.Y, v[1]->p.s.Y, v[2]->p.s.Y};

    /* rows and columns inside the rectangle */
    int i0 = 0, i1 = 1, i2 = 2, t;
    if (Y[i1] < Y[i0]) {
        t = i0, i0 = i1, i1 = t;
    }
    if (Y[i2] < Y[i1]) {
        t = i1, i1 = i2, i2 = t;
    }
    if (Y[i1] < Y[i0]) {
        t = i0, i0 = i1, i1 = t;
    }
    const int row0 = maxi(ceil16(Y[i0] - 8), cy0), row1 = mini(ceil16(Y[i2] - 8), cy1);
    if (row0 >= row1) {
        return;
    }
    int32_t xmin = X[0] < X[1] ? X[0] : X[1], xmax = X[0] > X[1] ? X[0] : X[1];
    xmin = xmin < X[2] ? xmin : X[2];
    xmax = xmax > X[2] ? xmax : X[2];
    if (maxi(ceil16(xmin - 8), cx0) >= mini(ceil16(xmax - 8), cx1)) {
        return;
    }
    const int64_t side = (int64_t)(X[i2] - X[i0]) * (Y[i1] - Y[i0]) -
                         (int64_t)(Y[i2] - Y[i0]) * (X[i1] - X[i0]);
    if (side == 0) {
        return;
    }
    const bool long_left = side < 0; /* middle corner right of the long edge */

    const gpu_3d_state_t *g = &s->g3d;
    const haltz_gpu_3d_triangle_t *tr = &g->tri_pool[R_SRC(rec)];
    const haltz_gpu_3d_material_t *mat = &g->materials[tr->material % HALTZ_GPU_3D_MATERIALS];
    const unsigned kind = mat->kind_flags & HALTZ_GPU_3D_KIND_MASK;
    const bool clipped = (rec & R_CLIPPED) != 0;

    tri_geo_t geo;
    geo.x0 = (float)X[0] * 0.0625f;
    geo.y0 = (float)Y[0] * 0.0625f;
    geo.e1x = (float)(X[1] - X[0]) * 0.0625f;
    geo.e1y = (float)(Y[1] - Y[0]) * 0.0625f;
    geo.e2x = (float)(X[2] - X[0]) * 0.0625f;
    geo.e2y = (float)(Y[2] - Y[0]) * 0.0625f;
    geo.idet = 1.0f / (geo.e1x * geo.e2y - geo.e1y * geo.e2x);

    const plane_t dp = plane(&geo, v[0]->p.s.iz * F->depth_k, v[1]->p.s.iz * F->depth_k,
                             v[2]->p.s.iz * F->depth_k);
    const int32_t ddx = fround(clampf(dp.gx, -1.0e9f, 1.0e9f));

    /* material */
    int shades = mat->shades ? mat->shades : 1;
    uint8_t colour = mat->colour;
    plane_t sp = {0.0f, 0.0f, 0.0f};
    int32_t dsx = 0;
    tex_planes_t tp;
    int tmask = 0;
    const uint8_t *tex = NULL;
    const uint16_t *tey = NULL;
    uint8_t tbank = 0;
    if (kind == HALTZ_GPU_3D_KIND_FLAT) {
        int idx = (R_LIGHT(rec) * shades) >> 8;
        colour = (uint8_t)(colour + (idx < shades ? idx : shades - 1));
    } else if (kind == HALTZ_GPU_3D_KIND_SMOOTH) {
        const bool unlit = (mat->kind_flags & HALTZ_GPU_3D_UNLIT) != 0;
        const bool flip = (rec & R_FLIP) != 0;
        const float face = (float)R_LIGHT(rec);
        float sh[3];
        for (int k = 0; k < 3; k++) {
            float l = clipped ? (float)v[k]->l * (1.0f / 64.0f)
                              : vertex_light(F, v[k]->l, flip, unlit, face);
            sh[k] = clampf(l * (float)shades * (1.0f / 256.0f), 0.5f, (float)shades - 0.5f) *
                    65536.0f;
        }
        sp = plane(&geo, sh[0], sh[1], sh[2]);
        dsx = fround(clampf(sp.gx, -1.0e8f, 1.0e8f));
    } else {
        float u[3], w[3], iz[3];
        for (int k = 0; k < 3; k++) {
            unsigned vi = R_V(rec, k);
            if (clipped) {
                u[k] = (float)g_uv[vi - POOL_V][0] * (1.0f / 256.0f);
                w[k] = (float)g_uv[vi - POOL_V][1] * (1.0f / 256.0f);
            } else {
                u[k] = (float)tr->uv[2 * k];
                w[k] = (float)tr->uv[2 * k + 1];
            }
            iz[k] = v[k]->p.s.iz;
        }
        tp.u = plane(&geo, u[0] * iz[0], u[1] * iz[1], u[2] * iz[2]);
        tp.v = plane(&geo, w[0] * iz[0], w[1] * iz[1], w[2] * iz[2]);
        tp.w = plane(&geo, iz[0], iz[1], iz[2]);
        tp.x0 = geo.x0;
        tp.y0 = geo.y0;
        float wmin = iz[0] < iz[1] ? iz[0] : iz[1];
        tp.wmin = 0.5f * (wmin < iz[2] ? wmin : iz[2]);
        int ts = mat->tex_size > HALTZ_GPU_3D_TEX_MAX ? HALTZ_GPU_3D_TEX_MAX : mat->tex_size;
        if (mat->pattern + (1 << (2 * ts)) > HALTZ_GPU_PATTERNS) {
            return; /* not a valid material (the protocol refuses it): draw nothing */
        }
        tmask = (16 << ts) - 1;
        tey = k_tex_y[ts];
        tex = s->patterns[mat->pattern];
        tbank = (uint8_t)((mat->colour & 0x0Fu) << 4);
    }

    /* edges */
    const int rm = ceil16(Y[i1] - 8); /* first row of the lower short edge */
    edge_t el, es;
    edge_init(&el, X[i0], Y[i0], X[i2], Y[i2], row0);
    if (row0 < rm) {
        edge_init(&es, X[i0], Y[i0], X[i1], Y[i1], row0);
    } else {
        edge_init(&es, X[i1], Y[i1], X[i2], Y[i2], row0);
    }

    for (int py = row0; py < row1; py++) {
        if (py == rm && py != row0) {
            edge_init(&es, X[i1], Y[i1], X[i2], Y[i2], py);
        }
        const int xl = long_left ? edge_x(&el) : edge_x(&es);
        const int xr = long_left ? edge_x(&es) : edge_x(&el);
        edge_step(&el);
        edge_step(&es);
        /* span in the viewport (the anchor: independent of the rectangle), then the rectangle */
        const int xa = maxi(xl, F->vx0), xb = mini(xr, F->vx1);
        const int xs = maxi(xa, cx0), xe = mini(xb, cx1);
        if (xs >= xe) {
            continue;
        }
        const float fy = (float)py + 0.5f - geo.y0;
        const float fxa = (float)xa + 0.5f - geo.x0;
        uint32_t d = (uint32_t)fround(clampf(dp.a + dp.gx * fxa + dp.gy * fy, 0.0f, DEPTH_ONE));
        d += (uint32_t)(xs - xa) * (uint32_t)ddx;
        uint16_t *z = &g_zb.z[py - cy0][xs - cx0];
        uint8_t *o = &out[(py - oy) * stride + (xs - ox)];
        const int n = xe - xs;

        if (kind == HALTZ_GPU_3D_KIND_FLAT) {
            for (int i = 0; i < n; i++) {
                int32_t dz = (int32_t)d >> 15;
                if (dz > z[i]) {
                    z[i] = (uint16_t)dz;
                    o[i] = colour;
                }
                d += (uint32_t)ddx;
            }
        } else if (kind == HALTZ_GPU_3D_KIND_SMOOTH) {
            uint32_t sv = (uint32_t)fround(
                clampf(sp.a + sp.gx * fxa + sp.gy * fy, 0.0f, (float)shades * 65536.0f));
            sv += (uint32_t)(xs - xa) * (uint32_t)dsx;
            int32_t thr[4]; /* dither thresholds of this row plus the ramp start */
            for (int k = 0; k < 4; k++) {
                thr[k] = k_dither[py & 3][k] + ((int32_t)colour << 16);
            }
            unsigned ph = (unsigned)xs & 3u;
            for (int i = 0; i < n; i++) {
                int32_t dz = (int32_t)d >> 15;
                if (dz > z[i]) {
                    z[i] = (uint16_t)dz;
                    o[i] = (uint8_t)((int32_t)(sv + (uint32_t)thr[ph]) >> 16);
                }
                d += (uint32_t)ddx;
                sv += (uint32_t)dsx;
                ph = (ph + 1) & 3u;
            }
        } else {
            int px = xs, cache_px = INT32_MIN;
            int32_t cu = 0, cv = 0;
            while (px < xe) {
                const int seg = px & ~15;
                const int a = maxi(seg, xa), b = mini(seg + 16, xb - 1);
                int32_t ua, va, ub, vb;
                if (a == cache_px) {
                    ua = cu;
                    va = cv;
                } else {
                    tex_eval(&tp, a, py, &ua, &va);
                }
                tex_eval(&tp, b, py, &ub, &vb);
                cache_px = b;
                cu = ub;
                cv = vb;
                const int len = b - a;
                const int32_t du = len > 0 ? (ub - ua) / len : 0;
                const int32_t dv = len > 0 ? (vb - va) / len : 0;
                uint32_t u = (uint32_t)ua + (uint32_t)(px - a) * (uint32_t)du;
                uint32_t w = (uint32_t)va + (uint32_t)(px - a) * (uint32_t)dv;
                const int stop = mini(seg + 16, xe);
                for (; px < stop; px++) {
                    const int i = px - xs;
                    int32_t dz = (int32_t)d >> 15;
                    if (dz > z[i]) {
                        const int tx = ((int32_t)u >> 16) & tmask, ty = ((int32_t)w >> 16) & tmask;
                        const unsigned byte = tex[k_tex_x[tx] + tey[ty]];
                        const unsigned texel = (tx & 1) ? (byte & 0x0Fu) : (byte >> 4);
                        if (texel) {
                            z[i] = (uint16_t)dz;
                            o[i] = (uint8_t)(tbank | texel);
                        }
                    }
                    d += (uint32_t)ddx;
                    u += (uint32_t)du;
                    w += (uint32_t)dv;
                }
            }
        }
    }
}

HOT void gpu_3d_draw(const gpu_state_t *s, int x, int y, int w, int h, uint8_t *out, int stride) {
    if (s == NULL || out == NULL || w <= 0 || h <= 0) {
        return;
    }
    if (h > GPU_3D_STRIP_H) { /* outside the contract: draw it in pieces anyway */
        for (int r = 0; r < h; r += GPU_3D_STRIP_H) {
            gpu_3d_draw(s, x, y + r, w, mini(GPU_3D_STRIP_H, h - r), out + r * stride, stride);
        }
        return;
    }
    if (!g_valid || g_key != s || g_key_gen != s->g3d.gen) {
        prepare(s);
        g_key = s;
        g_key_gen = s->g3d.gen;
        g_valid = true;
    }
    const frame_t *F = &g_f;
    const int cx0 = maxi(x, F->vx0), cx1 = mini(x + w, F->vx1);
    const int cy0 = maxi(y, F->vy0), cy1 = mini(y + h, F->vy1);
    if (cx0 >= cx1 || cy0 >= cy1) {
        return;
    }
    for (int r = 0; r < cy1 - cy0; r++) {
        memset(g_zb.z[r], 0, (size_t)(cx1 - cx0) * sizeof(uint16_t));
    }
    const int end = g_row0[cy1];
    for (int i = 0; i < end; i++) {
        const uint64_t r = g_t[i];
        if (R_BOT(r) >= cy0) {
            raster(s, r, cx0, cy0, cx1, cy1, x, y, out, stride);
        }
    }
}

void gpu_3d_stats(uint16_t *tris, uint16_t *drops) {
    if (tris) {
        *tris = g_stat_tris;
    }
    if (drops) {
        *drops = g_stat_drops;
    }
}

void gpu_3d_invalidate(void) {
    g_valid = false;
    g_key = NULL;
}
