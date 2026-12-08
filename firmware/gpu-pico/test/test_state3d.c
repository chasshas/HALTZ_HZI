/*
 * PC tests for the 3D messages applied to the GPU picture state (gpu_state.c): defaults,
 * every message's effect, pool allocation, redefinition, extent, gen, dirty marking and
 * gpu_state_check(). Exit code = number of failed checks.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "gpu_state.h"

static int g_checks;
static int g_fails;

#define CHECK(cond)                                                                            \
    do {                                                                                       \
        g_checks++;                                                                            \
        if (!(cond)) {                                                                         \
            g_fails++;                                                                         \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                           \
        }                                                                                      \
    } while (0)

#define W HALTZ_GPU_SCREEN_W
#define H HALTZ_GPU_SCREEN_H

static gpu_state_t g_s;
static gpu_state_t g_s2;
static haltz_gpu_cmd_t g_cmd;

/*
 * What the GPU does with a command (main.c): through the wire (pack, then unpack), then
 * gpu_state_check(), then gpu_state_apply(). Returns the error a NAK would carry, or
 * HALTZ_OK. g_cmd is left as unpacked.
 */
static haltz_err_t send_to(gpu_state_t *s) {
    uint8_t buf[HALTZ_MAX_PAYLOAD];
    size_t n = 0;
    haltz_err_t err = haltz_gpu_cmd_pack(&g_cmd, buf, sizeof(buf), &n);
    if (err != HALTZ_OK) {
        return err;
    }
    uint8_t type = g_cmd.type;
    memset(&g_cmd, 0, sizeof(g_cmd));
    err = haltz_gpu_cmd_unpack(&g_cmd, type, buf, n);
    if (err == HALTZ_OK) {
        err = gpu_state_check(s, &g_cmd);
    }
    if (err == HALTZ_OK) {
        gpu_state_apply(s, &g_cmd); /* false for PRESENT etc.: not picture state */
    }
    return err;
}

static haltz_err_t send(void) {
    return send_to(&g_s);
}

static void set(uint8_t type) {
    memset(&g_cmd, 0, sizeof(g_cmd));
    g_cmd.type = type;
}

static haltz_err_t reset_3d(void) {
    set(HALTZ_MSG_GPU_3D_RESET);
    return send();
}

static haltz_err_t init_gpu(void) {
    set(HALTZ_MSG_GPU_INIT);
    return send();
}

static haltz_err_t layers(uint8_t mask) {
    set(HALTZ_MSG_GPU_LAYERS);
    g_cmd.u.layers.mask = mask;
    return send();
}

static haltz_err_t viewport(int x, int y, int w, int h) {
    set(HALTZ_MSG_GPU_3D_VIEWPORT);
    g_cmd.u.g3d_viewport =
        (haltz_gpu_3d_viewport_t){(uint16_t)x, (uint16_t)y, (uint16_t)w, (uint16_t)h};
    return send();
}

static haltz_err_t mesh(int id, int verts, int tris) {
    set(HALTZ_MSG_GPU_3D_MESH);
    g_cmd.u.g3d_mesh = (haltz_gpu_3d_mesh_t){(uint8_t)id, (uint16_t)verts, (uint16_t)tris};
    return send();
}

/* count vertices from first, vertex i of the message at (base + i, -(base + i), 2 * i). */
static haltz_err_t verts(int id, int first, int count, int base) {
    set(HALTZ_MSG_GPU_3D_VERTS);
    haltz_gpu_3d_verts_t *m = &g_cmd.u.g3d_verts;
    m->mesh = (uint8_t)id;
    m->first = (uint16_t)first;
    m->count = (uint8_t)count;
    for (int i = 0; i < count; i++) {
        m->v[i] = (haltz_gpu_3d_vertex_t){(int16_t)(base + i), (int16_t)(-(base + i)),
                                          (int16_t)(2 * i), 127, 0, (int8_t)-127};
    }
    return send();
}

static haltz_err_t one_vertex(int id, int index, int16_t x, int16_t y, int16_t z) {
    set(HALTZ_MSG_GPU_3D_VERTS);
    haltz_gpu_3d_verts_t *m = &g_cmd.u.g3d_verts;
    m->mesh = (uint8_t)id;
    m->first = (uint16_t)index;
    m->count = 1;
    m->v[0] = (haltz_gpu_3d_vertex_t){x, y, z, 0, 127, 0};
    return send();
}

/* count triangles from first, triangle i of the message = (a + i, a + i + 1, a + i + 2). */
static haltz_err_t tris(int id, int first, int count, int a) {
    set(HALTZ_MSG_GPU_3D_TRIS);
    haltz_gpu_3d_tris_t *m = &g_cmd.u.g3d_tris;
    m->mesh = (uint8_t)id;
    m->first = (uint16_t)first;
    m->count = (uint8_t)count;
    for (int i = 0; i < count; i++) {
        haltz_gpu_3d_triangle_t *t = &m->t[i];
        t->a = (uint16_t)(a + i);
        t->b = (uint16_t)(a + i + 1);
        t->c = (uint16_t)(a + i + 2);
        t->material = (uint8_t)(i % HALTZ_GPU_3D_MATERIALS);
        for (int k = 0; k < 6; k++) {
            t->uv[k] = (uint8_t)(i * 6 + k);
        }
    }
    return send();
}

static haltz_err_t object(int id, int mesh_id, uint8_t flags, int16_t x, int16_t y, int16_t z) {
    set(HALTZ_MSG_GPU_3D_OBJECT);
    g_cmd.u.g3d_object = (haltz_gpu_3d_object_t){(uint8_t)id, (uint8_t)mesh_id, flags, x, y, z,
                                                 1, 2, 3, HALTZ_GPU_3D_SCALE_ONE};
    return send();
}

static void clear_dirty(gpu_state_t *s) {
    memset(s->dirty, 0, sizeof(s->dirty));
}

/* Dirty cells exactly = the cells of pixel rectangle (x, y, w, h)? */
static bool dirty_is_rect(const gpu_state_t *s, int x, int y, int w, int h) {
    for (int r = 0; r < GPU_CELLS_Y; r++) {
        for (int c = 0; c < GPU_CELLS_X; c++) {
            bool want = c * GPU_CELL < x + w && (c + 1) * GPU_CELL > x && r * GPU_CELL < y + h &&
                        (r + 1) * GPU_CELL > y;
            bool got = (s->dirty[r] >> c) & 1u;
            if (want != got) {
                return false;
            }
        }
    }
    return true;
}

static bool all_dirty(const gpu_state_t *s) {
    return dirty_is_rect(s, 0, 0, W, H);
}

/* The 3D defaults of docs/gpu-hdmi-3d-v1.md section 6 (GPU_3D_RESET). */
static bool is_default_3d(const gpu_3d_state_t *g) {
    bool ok = true;
    ok &= g->viewport.x == 0 && g->viewport.y == 0 && g->viewport.w == W && g->viewport.h == H;
    ok &= g->camera.x == 0 && g->camera.y == 0 && g->camera.z == 0;
    ok &= g->camera.yaw == 0 && g->camera.pitch == 0 && g->camera.roll == 0;
    ok &= g->camera.fov == 90 && g->camera.near == 16 && g->camera.far == 4096;
    ok &= g->light.yaw == 57344 && g->light.pitch == 8192;
    ok &= g->light.ambient == 64 && g->light.diffuse == 191;
    for (int i = 0; i < HALTZ_GPU_3D_MATERIALS; i++) {
        const haltz_gpu_3d_material_t *m = &g->materials[i];
        ok &= m->id == i && m->kind_flags == HALTZ_GPU_3D_KIND_FLAT && m->colour == 232 &&
              m->shades == 24 && m->pattern == 0 && m->tex_size == 0;
    }
    for (int i = 0; i < HALTZ_GPU_3D_OBJECTS; i++) {
        const haltz_gpu_3d_object_t *o = &g->objects[i];
        ok &= o->id == i && o->flags == 0 && o->mesh == 0 && o->x == 0 && o->y == 0 &&
              o->z == 0 && o->yaw == 0 && o->pitch == 0 && o->roll == 0 && o->scale == 256;
    }
    for (int i = 0; i < HALTZ_GPU_3D_MESHES; i++) {
        const gpu_3d_mesh_t *m = &g->meshes[i];
        ok &= m->verts == 0 && m->tris == 0 && m->vert0 == 0 && m->tri0 == 0 &&
              m->vert_room == 0 && m->tri_room == 0 && m->extent == 0;
    }
    ok &= g->verts_used == 0 && g->tris_used == 0;
    static const haltz_gpu_3d_vertex_t zv;
    static const haltz_gpu_3d_triangle_t zt;
    for (int i = 0; i < HALTZ_GPU_3D_POOL_VERTS; i++) {
        ok &= memcmp(&g->vert_pool[i], &zv, sizeof(zv)) == 0;
    }
    for (int i = 0; i < HALTZ_GPU_3D_POOL_TRIS; i++) {
        ok &= memcmp(&g->tri_pool[i], &zt, sizeof(zt)) == 0;
    }
    ok &= g->gen != 0;
    return ok;
}

/* ---- tests ------------------------------------------------------------------------------- */

static void test_defaults(void) {
    gpu_state_init(&g_s);
    CHECK(is_default_3d(&g_s.g3d));
    CHECK((g_s.layers & HALTZ_GPU_LAYER_3D) == 0); /* the layer is off by default */
    CHECK(HALTZ_GPU_3D_DEF_FOV == 90 && HALTZ_GPU_3D_DEF_NEAR == 16 &&
          HALTZ_GPU_3D_DEF_FAR == 4096);

    /* change everything, then GPU_3D_RESET */
    CHECK(viewport(8, 8, 64, 64) == HALTZ_OK);
    set(HALTZ_MSG_GPU_3D_CAMERA);
    g_cmd.u.g3d_camera = (haltz_gpu_3d_camera_t){1, 2, 3, 4, 5, 6, 60, 2, 100};
    CHECK(send() == HALTZ_OK);
    set(HALTZ_MSG_GPU_3D_LIGHT);
    g_cmd.u.g3d_light = (haltz_gpu_3d_light_t){1, 2, 3, 4};
    CHECK(send() == HALTZ_OK);
    set(HALTZ_MSG_GPU_3D_MATERIAL);
    g_cmd.u.g3d_material = (haltz_gpu_3d_material_t){9, HALTZ_GPU_3D_KIND_SMOOTH, 16, 6, 0, 0};
    CHECK(send() == HALTZ_OK);
    CHECK(mesh(3, 100, 50) == HALTZ_OK);
    CHECK(verts(3, 0, 27, 5) == HALTZ_OK);
    CHECK(tris(3, 0, 19, 0) == HALTZ_OK);
    CHECK(object(4, 3, HALTZ_GPU_3D_OBJ_VISIBLE, 10, 20, 30) == HALTZ_OK);
    CHECK(!is_default_3d(&g_s.g3d));
    CHECK(reset_3d() == HALTZ_OK);
    CHECK(is_default_3d(&g_s.g3d)); /* pools freed and zeroed too */

    /* GPU_INIT does GPU_3D_RESET as well */
    CHECK(mesh(3, 100, 50) == HALTZ_OK);
    CHECK(object(4, 3, HALTZ_GPU_3D_OBJ_VISIBLE, 10, 20, 30) == HALTZ_OK);
    CHECK(init_gpu() == HALTZ_OK);
    CHECK(is_default_3d(&g_s.g3d));
}

static void test_simple_messages(void) {
    gpu_state_init(&g_s);

    CHECK(viewport(16, 24, 200, 100) == HALTZ_OK);
    CHECK(g_s.g3d.viewport.x == 16 && g_s.g3d.viewport.y == 24 && g_s.g3d.viewport.w == 200 &&
          g_s.g3d.viewport.h == 100);

    set(HALTZ_MSG_GPU_3D_CAMERA);
    haltz_gpu_3d_camera_t cam = {-100, 200, -300, 16384, 65000, 7, 120, 1, 65535};
    g_cmd.u.g3d_camera = cam;
    CHECK(send() == HALTZ_OK);
    CHECK(memcmp(&g_s.g3d.camera, &cam, sizeof(cam)) == 0);

    set(HALTZ_MSG_GPU_3D_LIGHT);
    haltz_gpu_3d_light_t li = {100, 200, 255, 255};
    g_cmd.u.g3d_light = li;
    CHECK(send() == HALTZ_OK);
    CHECK(memcmp(&g_s.g3d.light, &li, sizeof(li)) == 0);

    set(HALTZ_MSG_GPU_3D_MATERIAL);
    haltz_gpu_3d_material_t mat = {63, HALTZ_GPU_3D_KIND_TEXTURE | HALTZ_GPU_3D_DOUBLE_SIDED, 3,
                                   0, 16, 2};
    g_cmd.u.g3d_material = mat;
    CHECK(send() == HALTZ_OK);
    CHECK(memcmp(&g_s.g3d.materials[63], &mat, sizeof(mat)) == 0);
    CHECK(g_s.g3d.materials[62].colour == HALTZ_GPU_3D_DEF_COLOUR); /* others untouched */

    /* an object may name a mesh that isn't defined (it draws nothing) */
    CHECK(object(0, 63, HALTZ_GPU_3D_OBJ_VISIBLE, -5, 6, -7) == HALTZ_OK);
    const haltz_gpu_3d_object_t *o = &g_s.g3d.objects[0];
    CHECK(o->id == 0 && o->mesh == 63 && o->flags == HALTZ_GPU_3D_OBJ_VISIBLE && o->x == -5 &&
          o->y == 6 && o->z == -7 && o->yaw == 1 && o->pitch == 2 && o->roll == 3 &&
          o->scale == HALTZ_GPU_3D_SCALE_ONE);
    CHECK(object(0, 63, 0, -5, 6, -7) == HALTZ_OK); /* hide it */
    CHECK(g_s.g3d.objects[0].flags == 0);
    CHECK(g_s.g3d.objects[1].scale == HALTZ_GPU_3D_SCALE_ONE && g_s.g3d.objects[1].id == 1);

    /* values the protocol refuses never reach the state */
    set(HALTZ_MSG_GPU_3D_VIEWPORT);
    g_cmd.u.g3d_viewport = (haltz_gpu_3d_viewport_t){0, 0, 4, 4};
    CHECK(send() == HALTZ_ERR_BAD_VALUE);
    CHECK(g_s.g3d.viewport.w == 200);
}

static void test_mesh_data(void) {
    gpu_state_init(&g_s);
    const gpu_3d_state_t *g = &g_s.g3d;

    CHECK(mesh(5, 30, 20) == HALTZ_OK);
    CHECK(mesh(2, 40, 10) == HALTZ_OK);
    const gpu_3d_mesh_t *m5 = &g->meshes[5];
    const gpu_3d_mesh_t *m2 = &g->meshes[2];
    CHECK(m5->verts == 30 && m5->tris == 20 && m5->vert0 == 0 && m5->tri0 == 0);
    CHECK(m5->vert_room == 30 && m5->tri_room == 20);
    CHECK(m2->verts == 40 && m2->tris == 10 && m2->vert0 == 30 && m2->tri0 == 20);
    CHECK(g->verts_used == 70 && g->tris_used == 30);

    /* vertices land at vert0 + first + i */
    CHECK(verts(2, 13, 27, 1000) == HALTZ_OK); /* entries 13..39: the last ones */
    const haltz_gpu_3d_vertex_t *v = &g->vert_pool[30 + 13];
    CHECK(v->x == 1000 && v->y == -1000 && v->z == 0 && v->nx == 127 && v->ny == 0 &&
          v->nz == -127);
    v = &g->vert_pool[30 + 39];
    CHECK(v->x == 1026 && v->y == -1026 && v->z == 52);
    CHECK(g->vert_pool[30 + 12].x == 0);  /* before first: untouched */
    CHECK(g->vert_pool[70].x == 0);       /* after the mesh: untouched */
    CHECK(g->vert_pool[29].x == 0);       /* mesh 5's last entry: untouched */

    /* triangles land at tri0 + first + i */
    CHECK(tris(5, 1, 19, 7) == HALTZ_OK); /* entries 1..19; corners up to 7 + 18 + 2 = 27 */
    const haltz_gpu_3d_triangle_t *t = &g->tri_pool[0 + 1];
    CHECK(t->a == 7 && t->b == 8 && t->c == 9 && t->material == 0 && t->uv[0] == 0 &&
          t->uv[5] == 5);
    t = &g->tri_pool[19];
    CHECK(t->a == 25 && t->b == 26 && t->c == 27 && t->material == 18 && t->uv[5] == 113);
    CHECK(g->tri_pool[0].c == 0 && g->tri_pool[20].c == 0); /* mesh 2's first: untouched */

    /* a mesh may use the whole of what is left */
    CHECK(mesh(63, HALTZ_GPU_3D_POOL_VERTS - 70, HALTZ_GPU_3D_POOL_TRIS - 30) == HALTZ_OK);
    CHECK(g->verts_used == HALTZ_GPU_3D_POOL_VERTS && g->tris_used == HALTZ_GPU_3D_POOL_TRIS);
    CHECK(g->meshes[63].vert0 == 70 && g->meshes[63].tri0 == 30);
    CHECK(verts(63, HALTZ_GPU_3D_POOL_VERTS - 70 - 1, 1, 9) == HALTZ_OK); /* the very last */
    CHECK(g->vert_pool[HALTZ_GPU_3D_POOL_VERTS - 1].x == 9);
    CHECK(tris(63, HALTZ_GPU_3D_POOL_TRIS - 30 - 1, 1, 0) == HALTZ_OK);
    CHECK(g->tri_pool[HALTZ_GPU_3D_POOL_TRIS - 1].c == 2);
}

static void test_no_space(void) {
    gpu_state_init(&g_s);
    const gpu_3d_state_t *g = &g_s.g3d;

    /* vertex pool full */
    CHECK(mesh(0, HALTZ_GPU_3D_POOL_VERTS, 1) == HALTZ_OK);
    uint32_t gen = g->gen;
    CHECK(mesh(1, 1, 1) == HALTZ_ERR_NO_SPACE);
    CHECK(g->meshes[1].verts == 0 && g->meshes[1].vert_room == 0);
    CHECK(g->verts_used == HALTZ_GPU_3D_POOL_VERTS && g->tris_used == 1);
    CHECK(g->gen == gen);

    /* triangle pool full */
    CHECK(reset_3d() == HALTZ_OK);
    CHECK(mesh(0, 1, HALTZ_GPU_3D_POOL_TRIS - 1) == HALTZ_OK);
    CHECK(mesh(1, 1, 2) == HALTZ_ERR_NO_SPACE);
    CHECK(mesh(1, 1, 1) == HALTZ_OK); /* exactly full */
    CHECK(mesh(2, 1, 1) == HALTZ_ERR_NO_SPACE);
    CHECK(g->tris_used == HALTZ_GPU_3D_POOL_TRIS && g->verts_used == 2);

    /* GPU_3D_RESET frees everything */
    CHECK(reset_3d() == HALTZ_OK);
    CHECK(mesh(2, HALTZ_GPU_3D_POOL_VERTS, HALTZ_GPU_3D_POOL_TRIS) == HALTZ_OK);
    CHECK(g->meshes[2].vert0 == 0 && g->meshes[2].tri0 == 0);

    /* the check alone, without applying */
    set(HALTZ_MSG_GPU_3D_MESH);
    g_cmd.u.g3d_mesh = (haltz_gpu_3d_mesh_t){3, 1, 1};
    CHECK(gpu_state_check(&g_s, &g_cmd) == HALTZ_ERR_NO_SPACE);
    g_cmd.u.g3d_mesh = (haltz_gpu_3d_mesh_t){2, 5, 5}; /* mesh 2 again: fits its room */
    CHECK(gpu_state_check(&g_s, &g_cmd) == HALTZ_OK);
    CHECK(g->meshes[2].verts == HALTZ_GPU_3D_POOL_VERTS); /* check changes nothing */
}

static void test_redefine(void) {
    gpu_state_init(&g_s);
    const gpu_3d_state_t *g = &g_s.g3d;
    const gpu_3d_mesh_t *m = &g->meshes[7];

    CHECK(mesh(1, 10, 10) == HALTZ_OK);
    CHECK(mesh(7, 50, 40) == HALTZ_OK);
    CHECK(mesh(9, 10, 10) == HALTZ_OK);
    CHECK(verts(7, 0, 27, 100) == HALTZ_OK);
    CHECK(verts(7, 27, 23, 200) == HALTZ_OK);
    CHECK(tris(7, 0, 19, 0) == HALTZ_OK);
    CHECK(verts(9, 0, 1, 77) == HALTZ_OK);
    CHECK(m->extent == 222);

    /* smaller: same room, contents back to 0, extent back to 0, pools not used further */
    CHECK(mesh(7, 20, 5) == HALTZ_OK);
    CHECK(m->verts == 20 && m->tris == 5 && m->vert0 == 10 && m->tri0 == 10);
    CHECK(m->vert_room == 50 && m->tri_room == 40);
    CHECK(g->verts_used == 70 && g->tris_used == 60);
    CHECK(m->extent == 0);
    bool zero = true;
    for (int i = 0; i < 50; i++) {
        zero &= g->vert_pool[10 + i].x == 0 && g->vert_pool[10 + i].nx == 0;
    }
    for (int i = 0; i < 40; i++) {
        zero &= g->tri_pool[10 + i].c == 0 && g->tri_pool[10 + i].uv[5] == 0;
    }
    CHECK(zero);
    CHECK(g->vert_pool[60].x == 77); /* the next mesh is untouched */

    /* the smaller sizes are what VERTS / TRIS may write now */
    CHECK(verts(7, 20, 1, 0) == HALTZ_ERR_BAD_VALUE);
    CHECK(tris(7, 5, 1, 0) == HALTZ_ERR_BAD_VALUE);
    CHECK(tris(7, 0, 1, 18) == HALTZ_ERR_BAD_VALUE); /* corner 20 >= 20 vertices */
    CHECK(tris(7, 0, 1, 17) == HALTZ_OK);

    /* back to the full room: fits */
    CHECK(mesh(7, 50, 40) == HALTZ_OK);
    CHECK(m->vert0 == 10 && m->verts == 50 && g->verts_used == 70);

    /* bigger than its room: NO_SPACE even though the pools have space, nothing changes */
    CHECK(verts(7, 0, 1, 5) == HALTZ_OK);
    uint32_t gen = g->gen;
    CHECK(mesh(7, 51, 40) == HALTZ_ERR_NO_SPACE);
    CHECK(mesh(7, 50, 41) == HALTZ_ERR_NO_SPACE);
    CHECK(m->verts == 50 && m->tris == 40 && m->vert_room == 50 && m->extent == 5);
    CHECK(g->vert_pool[10].x == 5);
    CHECK(g->verts_used == 70 && g->tris_used == 60 && g->gen == gen);
}

static void test_extent(void) {
    gpu_state_init(&g_s);
    const gpu_3d_mesh_t *m = &g_s.g3d.meshes[0];
    CHECK(mesh(0, 8, 1) == HALTZ_OK);
    CHECK(m->extent == 0);
    CHECK(one_vertex(0, 0, 3, -4, 2) == HALTZ_OK);
    CHECK(m->extent == 4); /* largest |x|, |y|, |z| */
    CHECK(one_vertex(0, 1, 0, 0, -9) == HALTZ_OK);
    CHECK(m->extent == 9);
    CHECK(one_vertex(0, 1, 1, 1, 1) == HALTZ_OK); /* overwrite: never shrinks */
    CHECK(m->extent == 9);
    CHECK(one_vertex(0, 2, 32767, 0, 0) == HALTZ_OK);
    CHECK(m->extent == 32767);
    CHECK(one_vertex(0, 3, 0, -32768, 0) == HALTZ_OK);
    CHECK(m->extent == 32768);
    CHECK(g_s.g3d.meshes[1].extent == 0);
    CHECK(mesh(0, 8, 1) == HALTZ_OK); /* defined again: starts over */
    CHECK(m->extent == 0);
}

static void test_check(void) {
    gpu_state_init(&g_s);
    const gpu_3d_state_t *g = &g_s.g3d;

    /* VERTS / TRIS to a mesh that isn't defined */
    CHECK(verts(4, 0, 1, 0) == HALTZ_ERR_BAD_VALUE);
    CHECK(tris(4, 0, 1, 0) == HALTZ_ERR_BAD_VALUE);
    CHECK(mesh(4, 10, 3) == HALTZ_OK);
    CHECK(verts(4, 0, 10, 0) == HALTZ_OK);
    CHECK(verts(4, 9, 1, 0) == HALTZ_OK);
    CHECK(verts(4, 9, 2, 0) == HALTZ_ERR_BAD_VALUE); /* past the end */
    CHECK(verts(4, 10, 1, 0) == HALTZ_ERR_BAD_VALUE);
    CHECK(tris(4, 0, 3, 0) == HALTZ_OK);              /* corners 0..4 */
    CHECK(tris(4, 2, 2, 0) == HALTZ_ERR_BAD_VALUE);   /* past the end */
    CHECK(tris(4, 0, 1, 7) == HALTZ_OK);              /* corners 7, 8, 9 */
    CHECK(tris(4, 0, 1, 8) == HALTZ_ERR_BAD_VALUE);   /* corner 10 */

    /* each corner on its own */
    for (int k = 0; k < 3; k++) {
        set(HALTZ_MSG_GPU_3D_TRIS);
        g_cmd.u.g3d_tris.mesh = 4;
        g_cmd.u.g3d_tris.count = 1;
        uint16_t *corner[3] = {&g_cmd.u.g3d_tris.t[0].a, &g_cmd.u.g3d_tris.t[0].b,
                               &g_cmd.u.g3d_tris.t[0].c};
        *corner[k] = 10;
        CHECK(gpu_state_check(&g_s, &g_cmd) == HALTZ_ERR_BAD_VALUE);
        *corner[k] = 9;
        CHECK(gpu_state_check(&g_s, &g_cmd) == HALTZ_OK);
    }

    /* a rejected command changes nothing: pools, gen, dirty */
    uint32_t gen = g->gen;
    CHECK(layers(HALTZ_GPU_LAYERS_DEFAULT | HALTZ_GPU_LAYER_3D) == HALTZ_OK);
    clear_dirty(&g_s);
    CHECK(verts(4, 9, 2, 555) == HALTZ_ERR_BAD_VALUE);
    CHECK(g->vert_pool[9].x == 0 && g->gen == gen && !gpu_state_is_dirty(&g_s));

    /* gpu_state_apply() without the check (a shadow copy) ignores it the same way */
    set(HALTZ_MSG_GPU_3D_VERTS);
    g_cmd.u.g3d_verts.mesh = 4;
    g_cmd.u.g3d_verts.first = 9;
    g_cmd.u.g3d_verts.count = 2;
    g_cmd.u.g3d_verts.v[0].x = 555;
    CHECK(gpu_state_apply(&g_s, &g_cmd));
    CHECK(g->vert_pool[9].x == 0 && g->vert_pool[10].x == 0 && g->gen == gen);
    CHECK(!gpu_state_is_dirty(&g_s));
    set(HALTZ_MSG_GPU_3D_MESH);
    g_cmd.u.g3d_mesh = (haltz_gpu_3d_mesh_t){5, HALTZ_GPU_3D_POOL_VERTS, 1};
    CHECK(gpu_state_apply(&g_s, &g_cmd));
    CHECK(g->meshes[5].verts == 0 && g->verts_used == 10 && g->gen == gen);

    /* everything that isn't 3D passes */
    set(HALTZ_MSG_GPU_TEXT_PUT);
    g_cmd.u.text_put.count = 1;
    CHECK(gpu_state_check(&g_s, &g_cmd) == HALTZ_OK);
    set(HALTZ_MSG_GPU_PRESENT);
    CHECK(gpu_state_check(&g_s, &g_cmd) == HALTZ_OK);
    set(HALTZ_MSG_GPU_3D_OBJECT);
    g_cmd.u.g3d_object.mesh = 40; /* not defined: allowed */
    CHECK(gpu_state_check(&g_s, &g_cmd) == HALTZ_OK);
    set(HALTZ_MSG_GPU_3D_RESET);
    CHECK(gpu_state_check(&g_s, &g_cmd) == HALTZ_OK);
}

static void test_gen(void) {
    gpu_state_init(&g_s);
    uint32_t last = g_s.g3d.gen;
    CHECK(last != 0);

/* The command just sent changed gen to a value not seen before in this test. */
#define CHECK_NEW_GEN()                                                                        \
    do {                                                                                       \
        CHECK(g_s.g3d.gen != 0 && g_s.g3d.gen != last);                                        \
        last = g_s.g3d.gen;                                                                    \
    } while (0)
#define CHECK_SAME_GEN() CHECK(g_s.g3d.gen == last)

    /* every 3D command, even one that changes nothing */
    CHECK(viewport(0, 0, 100, 100) == HALTZ_OK);
    CHECK_NEW_GEN();
    CHECK(viewport(0, 0, 100, 100) == HALTZ_OK);
    CHECK_NEW_GEN();
    set(HALTZ_MSG_GPU_3D_CAMERA);
    g_cmd.u.g3d_camera = (haltz_gpu_3d_camera_t){0, 0, 0, 0, 0, 0, 90, 16, 4096};
    CHECK(send() == HALTZ_OK);
    CHECK_NEW_GEN();
    set(HALTZ_MSG_GPU_3D_LIGHT);
    CHECK(send() == HALTZ_OK);
    CHECK_NEW_GEN();
    set(HALTZ_MSG_GPU_3D_MATERIAL);
    g_cmd.u.g3d_material = (haltz_gpu_3d_material_t){1, 0, 0, 1, 0, 0};
    CHECK(send() == HALTZ_OK);
    CHECK_NEW_GEN();
    CHECK(mesh(0, 4, 2) == HALTZ_OK);
    CHECK_NEW_GEN();
    CHECK(verts(0, 0, 4, 0) == HALTZ_OK);
    CHECK_NEW_GEN();
    CHECK(tris(0, 0, 2, 0) == HALTZ_OK);
    CHECK_NEW_GEN();
    CHECK(object(0, 0, HALTZ_GPU_3D_OBJ_VISIBLE, 0, 0, 100) == HALTZ_OK);
    CHECK_NEW_GEN();
    CHECK(reset_3d() == HALTZ_OK);
    CHECK_NEW_GEN();
    CHECK(init_gpu() == HALTZ_OK);
    CHECK_NEW_GEN();

    /* commands that don't touch the 3D picture keep gen */
    CHECK(layers(HALTZ_GPU_LAYERS_ALL) == HALTZ_OK);
    CHECK_SAME_GEN();
    set(HALTZ_MSG_GPU_PALETTE);
    g_cmd.u.palette.first = 232;
    g_cmd.u.palette.count = 1;
    CHECK(send() == HALTZ_OK);
    CHECK_SAME_GEN();
    set(HALTZ_MSG_GPU_PATTERN_LOAD); /* textures are read live */
    memset(g_cmd.u.pattern_load.data, 0x11, HALTZ_GPU_PATTERN_BYTES);
    CHECK(send() == HALTZ_OK);
    CHECK_SAME_GEN();
    set(HALTZ_MSG_GPU_TEXT_PUT);
    g_cmd.u.text_put.count = 1;
    g_cmd.u.text_put.chars[0] = 'A';
    CHECK(send() == HALTZ_OK);
    CHECK_SAME_GEN();
    set(HALTZ_MSG_GPU_SPRITE_SET);
    g_cmd.u.sprite_set.attr = HALTZ_GPU_SPR_VISIBLE;
    CHECK(send() == HALTZ_OK);
    CHECK_SAME_GEN();
    set(HALTZ_MSG_GPU_BMP_FILL);
    g_cmd.u.bmp_fill = (haltz_gpu_bmp_fill_t){0, 0, 10, 10, 3};
    CHECK(send() == HALTZ_OK);
    CHECK_SAME_GEN();
    set(HALTZ_MSG_GPU_TILE_SCROLL);
    g_cmd.u.tile_scroll.sx = 5;
    CHECK(send() == HALTZ_OK);
    CHECK_SAME_GEN();
    set(HALTZ_MSG_GPU_PRESENT);
    CHECK(send() == HALTZ_OK);
    CHECK_SAME_GEN();

    /* commands NAKed for the state keep gen */
    CHECK(verts(9, 0, 1, 0) == HALTZ_ERR_BAD_VALUE);
    CHECK_SAME_GEN();

    /* process-wide: another state never gets the same gen, nor the same address again */
    gpu_state_init(&g_s2);
    CHECK(g_s2.g3d.gen != g_s.g3d.gen && g_s2.g3d.gen != 0);
    uint32_t other = g_s2.g3d.gen;
    CHECK(mesh(0, 1, 1) == HALTZ_OK);
    CHECK(g_s.g3d.gen != other);
    uint32_t before = g_s.g3d.gen;
    gpu_state_init(&g_s);
    CHECK(g_s.g3d.gen != before && g_s.g3d.gen != other);

#undef CHECK_NEW_GEN
#undef CHECK_SAME_GEN
}

static void test_dirty(void) {
    gpu_state_init(&g_s);
    CHECK(all_dirty(&g_s)); /* init marks everything */

    /* layer off: 3D changes mark nothing */
    clear_dirty(&g_s);
    CHECK(viewport(40, 32, 80, 64) == HALTZ_OK);
    CHECK(mesh(0, 3, 1) == HALTZ_OK);
    CHECK(object(0, 0, HALTZ_GPU_3D_OBJ_VISIBLE, 0, 0, 50) == HALTZ_OK);
    CHECK(reset_3d() == HALTZ_OK);
    CHECK(!gpu_state_is_dirty(&g_s));

    /* turning the layer on marks everything */
    CHECK(layers(HALTZ_GPU_LAYERS_DEFAULT | HALTZ_GPU_LAYER_3D) == HALTZ_OK);
    CHECK(all_dirty(&g_s));

    /* layer on: a 3D change marks exactly the viewport */
    CHECK(viewport(40, 32, 80, 64) == HALTZ_OK);
    clear_dirty(&g_s);
    set(HALTZ_MSG_GPU_3D_CAMERA);
    g_cmd.u.g3d_camera = (haltz_gpu_3d_camera_t){0, 0, -10, 0, 0, 0, 70, 16, 4096};
    CHECK(send() == HALTZ_OK);
    CHECK(dirty_is_rect(&g_s, 40, 32, 80, 64));

    clear_dirty(&g_s);
    set(HALTZ_MSG_GPU_3D_LIGHT);
    CHECK(send() == HALTZ_OK);
    CHECK(dirty_is_rect(&g_s, 40, 32, 80, 64));
    clear_dirty(&g_s);
    set(HALTZ_MSG_GPU_3D_MATERIAL);
    g_cmd.u.g3d_material = (haltz_gpu_3d_material_t){3, 1, 16, 8, 0, 0};
    CHECK(send() == HALTZ_OK);
    CHECK(dirty_is_rect(&g_s, 40, 32, 80, 64));
    clear_dirty(&g_s);
    CHECK(mesh(1, 3, 1) == HALTZ_OK);
    CHECK(dirty_is_rect(&g_s, 40, 32, 80, 64));
    clear_dirty(&g_s);
    CHECK(verts(1, 0, 3, 0) == HALTZ_OK);
    CHECK(dirty_is_rect(&g_s, 40, 32, 80, 64));
    clear_dirty(&g_s);
    CHECK(tris(1, 0, 1, 0) == HALTZ_OK);
    CHECK(dirty_is_rect(&g_s, 40, 32, 80, 64));
    clear_dirty(&g_s);
    CHECK(object(1, 1, HALTZ_GPU_3D_OBJ_VISIBLE, 0, 0, 50) == HALTZ_OK);
    CHECK(dirty_is_rect(&g_s, 40, 32, 80, 64));

    /* a viewport not on cell bounds marks every cell it touches */
    CHECK(viewport(3, 5, 8, 8) == HALTZ_OK);
    clear_dirty(&g_s);
    CHECK(object(1, 1, 0, 0, 0, 50) == HALTZ_OK);
    CHECK(dirty_is_rect(&g_s, 0, 0, 16, 16));

    /* a new viewport marks the old one and the new one */
    CHECK(viewport(40, 32, 80, 64) == HALTZ_OK);
    clear_dirty(&g_s);
    CHECK(viewport(200, 160, 16, 16) == HALTZ_OK);
    bool both = true;
    for (int r = 0; r < GPU_CELLS_Y; r++) {
        for (int c = 0; c < GPU_CELLS_X; c++) {
            int x = c * GPU_CELL;
            int y = r * GPU_CELL;
            bool want = (x >= 40 && x < 120 && y >= 32 && y < 96) ||
                        (x >= 200 && x < 216 && y >= 160 && y < 176);
            both &= want == (bool)((g_s.dirty[r] >> c) & 1u);
        }
    }
    CHECK(both);

    /* GPU_3D_RESET: the viewport becomes the whole screen */
    clear_dirty(&g_s);
    CHECK(reset_3d() == HALTZ_OK);
    CHECK(all_dirty(&g_s));

    /* 2D commands mark only their own cells, as before */
    clear_dirty(&g_s);
    set(HALTZ_MSG_GPU_TEXT_PUT);
    g_cmd.u.text_put.count = 1;
    g_cmd.u.text_put.chars[0] = 'x';
    CHECK(send() == HALTZ_OK);
    CHECK(dirty_is_rect(&g_s, 0, 0, 8, 8));

    /* turning the layer off marks everything; then 3D changes are quiet again */
    CHECK(layers(HALTZ_GPU_LAYERS_DEFAULT) == HALTZ_OK);
    CHECK(all_dirty(&g_s));
    clear_dirty(&g_s);
    CHECK(object(2, 0, HALTZ_GPU_3D_OBJ_VISIBLE, 1, 2, 3) == HALTZ_OK);
    CHECK(!gpu_state_is_dirty(&g_s));
}

int main(void) {
    struct {
        const char *name;
        void (*fn)(void);
    } tests[] = {
        {"3D defaults after init, GPU_3D_RESET and GPU_INIT", test_defaults},
        {"viewport, camera, light, material, object", test_simple_messages},
        {"mesh allocation, vertices and triangles in the pools", test_mesh_data},
        {"pools full: NO_SPACE", test_no_space},
        {"mesh defined again: reuses its room", test_redefine},
        {"mesh extent", test_extent},
        {"gpu_state_check and rejected commands", test_check},
        {"gen: new on every 3D change, only then", test_gen},
        {"dirty marking with the 3D layer on and off", test_dirty},
    };
    for (size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
        int before = g_fails;
        tests[i].fn();
        printf("%s %s\n", g_fails == before ? "PASS" : "FAIL", tests[i].name);
    }
    printf("\n%d checks, %d failed\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
