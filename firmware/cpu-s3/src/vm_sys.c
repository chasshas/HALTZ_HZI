/*
 * HALTZ CPU: the VM's system calls (docs/vm-v1.md section 6), on top of the GPU and I/O
 * drivers. Runs in the VM task (core 1). The drivers check every value with the shared pack
 * rules; here only the register values are narrowed to the field sizes: a value that doesn't
 * fit its field (300 for a u8, a buffer past 0xFFFF) is HALTZ_ERR_BAD_VALUE, never cut.
 */
#include <stdio.h>
#include <string.h>

#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "cart_slot.h"
#include "gpu.h"
#include "haltz/cart.h"
#include "io.h"
#include "save_store.h"
#include "vm_host.h"

#define R(i) (vm->r[(i)])

static void con_emit(const haltz_gpu_cmd_t *cmd, void *ctx) {
    (void)ctx;
    gpu_cmd(cmd);
}

void vm_host_console_init(vm_host_t *h) {
    con_term_init(&h->con, 0, CON_ROWS, con_emit, NULL);
    h->con_dirty = true;
}

static void con_out(vm_host_t *h, const uint8_t *data, size_t n) {
    con_term_feed(&h->con, data, n);
    h->con_dirty = true;
}

/* Result of a command: the error code in r0. */
static haltz_vm_sys_result_t done(haltz_vm_t *vm, haltz_err_t err) {
    R(0) = (uint16_t)err;
    return HALTZ_VM_SYS_OK;
}

static bool fits_u8(uint16_t v) { return v <= 0xFFu; }
static bool fits_i8(uint16_t v) { return (int16_t)v >= -128 && (int16_t)v <= 127; }

/* Every listed argument register fits a u8. */
static bool u8_args(const haltz_vm_t *vm, unsigned mask) {
    for (unsigned i = 0; i < 6; i++) {
        if ((mask & (1u << i)) && !fits_u8(vm->r[i])) {
            return false;
        }
    }
    return true;
}

static bool key_held(uint8_t usage) {
    io_input_t in;
    io_get_input(&in);
    if (usage >= 0xE0 && usage <= 0xE7) {
        return (in.keys.modifiers & (1u << (usage - 0xE0))) != 0;
    }
    for (unsigned i = 0; i < in.keys.count; i++) {
        if (in.keys.usages[i] == usage) {
            return true;
        }
    }
    return false;
}

/* ---- 3D (docs/gpu-hdmi-3d-v1.md section 7) ----------------------------------------------- */

static haltz_gpu_cmd_t s_g3d_cmd; /* VM task only; too big for its stack */

/* G3D_CAMERA / G3D_OBJECT: r0 = address of a record laid out exactly like the message
 * payload, so the shared unpack rules check it. */
static haltz_err_t g3d_record(haltz_vm_t *vm, uint8_t num) {
    size_t len = num == HALTZ_SYS_G3D_CAMERA ? HALTZ_MSG_GPU_3D_CAMERA_LEN
                                             : HALTZ_MSG_GPU_3D_OBJECT_LEN;
    if (!haltz_vm_buf_ok(R(0), len)) {
        return HALTZ_ERR_BAD_VALUE;
    }
    haltz_err_t err = haltz_gpu_cmd_unpack(&s_g3d_cmd, num, &vm->mem[R(0)], len);
    return err == HALTZ_OK ? gpu_cmd(&s_g3d_cmd) : err;
}

/* G3D_VERTS / G3D_TRIS: mesh, first, addr, n. n entries of 9 / 13 bytes (the message's entry
 * layout) from addr, sent as as many messages as needed. Stops at the first refused one. */
static haltz_err_t g3d_entries(haltz_vm_t *vm, uint8_t num) {
    bool verts = num == HALTZ_SYS_G3D_VERTS;
    unsigned size = verts ? 9u : 13u;
    unsigned per = verts ? HALTZ_GPU_3D_VERTS_MAX : HALTZ_GPU_3D_TRIS_MAX;
    uint16_t first = R(1), addr = R(2), n = R(3);
    if (!fits_u8(R(0)) || !haltz_vm_buf_ok(addr, (uint32_t)n * size) ||
        (uint32_t)first + n > 0xFFFFu) {
        return HALTZ_ERR_BAD_VALUE;
    }
    uint8_t payload[HALTZ_MAX_PAYLOAD];
    while (n > 0) {
        unsigned k = n < per ? n : per;
        payload[0] = (uint8_t)R(0);
        payload[1] = (uint8_t)first;
        payload[2] = (uint8_t)(first >> 8);
        memcpy(&payload[3], &vm->mem[addr], k * size);
        haltz_err_t err = haltz_gpu_cmd_unpack(&s_g3d_cmd, num, payload, 3u + k * size);
        if (err == HALTZ_OK) {
            err = gpu_cmd(&s_g3d_cmd);
        }
        if (err != HALTZ_OK) {
            return err;
        }
        first = (uint16_t)(first + k);
        addr = (uint16_t)(addr + k * size);
        n = (uint16_t)(n - k);
    }
    return HALTZ_OK;
}

static haltz_vm_sys_result_t sys_video(haltz_vm_t *vm, uint8_t num) {
    static uint16_t words[HALTZ_GPU_MAP_W * HALTZ_GPU_MAP_H]; /* VM task only */
    uint8_t *mem = vm->mem;
    switch (num) {
    case HALTZ_SYS_GFX_INIT: {
        haltz_err_t err = gpu_init_picture();
        vm_host_console_init((vm_host_t *)vm->user); /* GPU_INIT cleared the text layer */
        return done(vm, err);
    }
    case HALTZ_SYS_BACKLIGHT:
        return done(vm, u8_args(vm, 0x01) ? gpu_backlight((uint8_t)R(0)) : HALTZ_ERR_BAD_VALUE);
    case HALTZ_SYS_LAYERS:
        return done(vm, u8_args(vm, 0x01) ? gpu_layers((uint8_t)R(0)) : HALTZ_ERR_BAD_VALUE);
    case HALTZ_SYS_PALETTE: {
        uint16_t n = R(2);
        if (!u8_args(vm, 0x01) || n > HALTZ_GPU_PALETTE_SIZE || !haltz_vm_buf_ok(R(1), 2u * n)) {
            return done(vm, HALTZ_ERR_BAD_VALUE);
        }
        for (unsigned i = 0; i < n; i++) {
            words[i] = haltz_vm_rd16(vm, (uint16_t)(R(1) + 2u * i)); /* unaligned in VM memory */
        }
        return done(vm, gpu_palette((uint8_t)R(0), words, n));
    }
    case HALTZ_SYS_TEXT_PUT:
        if (!u8_args(vm, 0x03) || !haltz_vm_buf_ok(R(3), R(4))) {
            return done(vm, HALTZ_ERR_BAD_VALUE);
        }
        return done(vm, gpu_text_put((uint8_t)R(0), (uint8_t)R(1), (uint8_t)R(2),
                                     (uint8_t)(R(2) >> 8), &mem[R(3)], R(4)));
    case HALTZ_SYS_TEXT_FILL:
        if (!u8_args(vm, 0x1F)) {
            return done(vm, HALTZ_ERR_BAD_VALUE);
        }
        return done(vm, gpu_text_fill((uint8_t)R(0), (uint8_t)R(1), (uint8_t)R(2), (uint8_t)R(3),
                                      (uint8_t)R(4), (uint8_t)R(5), (uint8_t)(R(5) >> 8)));
    case HALTZ_SYS_TEXT_SCROLL:
        if (!u8_args(vm, 0x0B) || !fits_i8(R(2))) {
            return done(vm, HALTZ_ERR_BAD_VALUE);
        }
        return done(vm, gpu_text_scroll((uint8_t)R(0), (uint8_t)R(1), (int8_t)(int16_t)R(2),
                                        (uint8_t)R(3), (uint8_t)R(4), (uint8_t)(R(4) >> 8)));
    case HALTZ_SYS_TEXT_CURSOR:
        if (!u8_args(vm, 0x07)) {
            return done(vm, HALTZ_ERR_BAD_VALUE);
        }
        return done(vm, gpu_text_cursor((uint8_t)R(0), (uint8_t)R(1), (uint8_t)R(2)));
    case HALTZ_SYS_FONT_LOAD:
        if (!u8_args(vm, 0x01) ||
            !haltz_vm_buf_ok(R(1), (uint32_t)R(2) * HALTZ_GPU_GLYPH_BYTES)) {
            return done(vm, HALTZ_ERR_BAD_VALUE);
        }
        return done(vm, gpu_font_load((uint8_t)R(0),
                                      (const uint8_t(*)[HALTZ_GPU_GLYPH_BYTES]) & mem[R(1)], R(2)));
    case HALTZ_SYS_PATTERN_LOAD:
        if (!u8_args(vm, 0x01) || !haltz_vm_buf_ok(R(1), HALTZ_GPU_PATTERN_BYTES)) {
            return done(vm, HALTZ_ERR_BAD_VALUE);
        }
        return done(vm, gpu_pattern_load((uint8_t)R(0), &mem[R(1)]));
    case HALTZ_SYS_TILE_PUT: {
        uint16_t n = R(3);
        if (!u8_args(vm, 0x03) || n > sizeof words / sizeof words[0] ||
            !haltz_vm_buf_ok(R(2), 2u * n)) {
            return done(vm, HALTZ_ERR_BAD_VALUE);
        }
        for (unsigned i = 0; i < n; i++) {
            words[i] = haltz_vm_rd16(vm, (uint16_t)(R(2) + 2u * i));
        }
        return done(vm, gpu_tile_put((uint8_t)R(0), (uint8_t)R(1), words, n));
    }
    case HALTZ_SYS_TILE_FILL:
        if (!u8_args(vm, 0x0F)) {
            return done(vm, HALTZ_ERR_BAD_VALUE);
        }
        return done(vm, gpu_tile_fill((uint8_t)R(0), (uint8_t)R(1), (uint8_t)R(2), (uint8_t)R(3),
                                      R(4)));
    case HALTZ_SYS_TILE_SCROLL:
        return done(vm, gpu_tile_scroll(R(0), R(1)));
    case HALTZ_SYS_SPRITE_SET:
        if (!u8_args(vm, 0x19)) {
            return done(vm, HALTZ_ERR_BAD_VALUE);
        }
        return done(vm, gpu_sprite_set((uint8_t)R(0), (int16_t)R(1), (int16_t)R(2),
                                       (uint8_t)R(3), (uint8_t)R(4)));
    case HALTZ_SYS_BMP_PIXELS:
        if (!haltz_vm_buf_ok(R(2), R(3))) {
            return done(vm, HALTZ_ERR_BAD_VALUE);
        }
        return done(vm, gpu_bmp_pixels(R(0), R(1), &mem[R(2)], R(3)));
    case HALTZ_SYS_BMP_FILL:
        if (!u8_args(vm, 0x10)) {
            return done(vm, HALTZ_ERR_BAD_VALUE);
        }
        return done(vm, gpu_bmp_fill(R(0), R(1), R(2), R(3), (uint8_t)R(4)));
    case HALTZ_SYS_BMP_LINE:
        if (!u8_args(vm, 0x10)) {
            return done(vm, HALTZ_ERR_BAD_VALUE);
        }
        return done(vm, gpu_bmp_line((int16_t)R(0), (int16_t)R(1), (int16_t)R(2), (int16_t)R(3),
                                     (uint8_t)R(4)));
    case HALTZ_SYS_BMP_COPY:
        return done(vm, gpu_bmp_copy(R(0), R(1), R(2), R(3), (int16_t)R(4), (int16_t)R(5)));
    case HALTZ_SYS_G3D_RESET:
        return done(vm, gpu3d_reset());
    case HALTZ_SYS_G3D_VIEWPORT:
        return done(vm, gpu3d_viewport(R(0), R(1), R(2), R(3)));
    case HALTZ_SYS_G3D_LIGHT:
        if (!u8_args(vm, 0x0C)) {
            return done(vm, HALTZ_ERR_BAD_VALUE);
        }
        return done(vm, gpu3d_light(&(haltz_gpu_3d_light_t){R(0), R(1), (uint8_t)R(2),
                                                            (uint8_t)R(3)}));
    case HALTZ_SYS_G3D_MATERIAL:
        if (!u8_args(vm, 0x3F)) {
            return done(vm, HALTZ_ERR_BAD_VALUE);
        }
        return done(vm, gpu3d_material(&(haltz_gpu_3d_material_t){
                            (uint8_t)R(0), (uint8_t)R(1), (uint8_t)R(2), (uint8_t)R(3),
                            (uint8_t)R(4), (uint8_t)R(5)}));
    case HALTZ_SYS_G3D_MESH:
        if (!u8_args(vm, 0x01)) {
            return done(vm, HALTZ_ERR_BAD_VALUE);
        }
        return done(vm, gpu3d_mesh((uint8_t)R(0), R(1), R(2)));
    case HALTZ_SYS_G3D_CAMERA:
    case HALTZ_SYS_G3D_OBJECT:
        return done(vm, g3d_record(vm, num));
    case HALTZ_SYS_G3D_VERTS:
    case HALTZ_SYS_G3D_TRIS:
        return done(vm, g3d_entries(vm, num));
    default:
        return HALTZ_VM_SYS_UNKNOWN;
    }
}

static haltz_vm_sys_result_t sys_sound(haltz_vm_t *vm, uint8_t num) {
    switch (num) {
    case HALTZ_SYS_LED:
        if (!u8_args(vm, 0x2F)) {
            return done(vm, HALTZ_ERR_BAD_VALUE);
        }
        return done(vm, io_led((uint8_t)R(0), (uint8_t)R(1), (uint8_t)R(2), (uint8_t)R(3), R(4),
                               (uint8_t)R(5)));
    case HALTZ_SYS_TONE:
        return done(vm, u8_args(vm, 0x01) ? io_tone((uint8_t)R(0), R(1), R(2))
                                          : HALTZ_ERR_BAD_VALUE);
    case HALTZ_SYS_NOTES: {
        haltz_io_note_t notes[HALTZ_IO_TUNE_NOTES];
        uint16_t n = R(4);
        if (!u8_args(vm, 0x07) || n > HALTZ_IO_TUNE_NOTES || !haltz_vm_buf_ok(R(3), 2u * n)) {
            return done(vm, HALTZ_ERR_BAD_VALUE);
        }
        for (unsigned i = 0; i < n; i++) {
            notes[i].note = vm->mem[R(3) + 2u * i];
            notes[i].ticks = vm->mem[R(3) + 2u * i + 1u];
        }
        return done(vm, io_notes((uint8_t)R(0), (uint8_t)R(1), (uint8_t)R(2), notes, n));
    }
    case HALTZ_SYS_SFX:
        return done(vm, u8_args(vm, 0x03) ? io_sfx((uint8_t)R(0), (uint8_t)R(1))
                                          : HALTZ_ERR_BAD_VALUE);
    case HALTZ_SYS_STOP:
        return done(vm, u8_args(vm, 0x01) ? io_stop((uint8_t)R(0)) : HALTZ_ERR_BAD_VALUE);
    case HALTZ_SYS_VOLUME:
        return done(vm, u8_args(vm, 0x03) ? io_volume((uint8_t)R(0), (uint8_t)R(1))
                                          : HALTZ_ERR_BAD_VALUE);
    default:
        return HALTZ_VM_SYS_UNKNOWN;
    }
}

haltz_vm_sys_result_t vm_sys_call(haltz_vm_t *vm, uint8_t num, void *user) {
    vm_host_t *h = user;
    switch (num) {
    /* ---- system ---- */
    case HALTZ_SYS_EXIT:
        return HALTZ_VM_SYS_EXIT;
    case HALTZ_SYS_FRAME:
        con_term_flush(&h->con);
        h->con_dirty = false;
        gpu_present();
        gpu_vsync(200);
        R(0) = (uint16_t)++h->frames;
        return HALTZ_VM_SYS_YIELD;
    case HALTZ_SYS_TIME_MS: {
        uint32_t ms = (uint32_t)((esp_timer_get_time() - h->start_us) / 1000);
        R(0) = (uint16_t)ms;
        R(1) = (uint16_t)(ms >> 16);
        return HALTZ_VM_SYS_OK;
    }
    case HALTZ_SYS_RANDOM:
        R(0) = (uint16_t)(esp_random() >> 16);
        return HALTZ_VM_SYS_OK;
    case HALTZ_SYS_SINCOS:
        R(1) = (uint16_t)haltz_vm_cos16(R(0));
        R(0) = (uint16_t)haltz_vm_sin16(R(0));
        return HALTZ_VM_SYS_OK;
    case HALTZ_SYS_SLEEP_MS: {
        int64_t until = esp_timer_get_time() + (int64_t)R(0) * 1000;
        con_term_flush(&h->con); /* show what was printed before the pause */
        if (h->con_dirty) {
            h->con_dirty = false;
            gpu_present();
        }
        while (!vm_host_interrupted()) {
            int64_t left_ms = (until - esp_timer_get_time()) / 1000;
            if (left_ms <= 0) {
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(left_ms < 10 ? left_ms : 10));
        }
        return HALTZ_VM_SYS_YIELD;
    }

    /* ---- console ---- */
    case HALTZ_SYS_PUTC: {
        uint8_t c = (uint8_t)R(0);
        con_out(h, &c, 1);
        return HALTZ_VM_SYS_OK;
    }
    case HALTZ_SYS_PRINT: {
        uint32_t a = R(0), n = 0;
        while (a + n < HALTZ_VM_MEM_SIZE && n < HALTZ_VM_PRINT_MAX && vm->mem[a + n] != 0) {
            n++;
        }
        con_out(h, &vm->mem[a], n);
        return HALTZ_VM_SYS_OK;
    }
    case HALTZ_SYS_PRINT_NUM: {
        char buf[8];
        int n;
        if (R(1) == 1) {
            n = snprintf(buf, sizeof buf, "%d", (int)(int16_t)R(0));
        } else if (R(1) == 2) {
            n = snprintf(buf, sizeof buf, "%04X", R(0));
        } else {
            n = snprintf(buf, sizeof buf, "%u", R(0));
        }
        con_out(h, (const uint8_t *)buf, (size_t)n);
        return HALTZ_VM_SYS_OK;
    }
    case HALTZ_SYS_CLS:
        con_term_clear(&h->con);
        h->con_dirty = true;
        return HALTZ_VM_SYS_OK;
    case HALTZ_SYS_LOCATE:
        con_term_locate(&h->con, fits_u8(R(0)) ? (uint8_t)R(0) : 0xFF,
                        fits_u8(R(1)) ? (uint8_t)R(1) : 0xFF);
        h->con_dirty = true;
        return HALTZ_VM_SYS_OK;
    case HALTZ_SYS_COLOR:
        con_term_flush(&h->con);
        con_term_set_color(&h->con, (uint8_t)R(0), (uint8_t)(R(0) >> 8));
        return HALTZ_VM_SYS_OK;

    /* ---- input ---- */
    case HALTZ_SYS_KEY_GET: {
        io_key_event_t k;
        if (xQueueReceive(h->keys, &k, 0) == pdTRUE) {
            R(0) = (uint8_t)k.ch;
            R(1) = k.usage;
            R(2) = k.modifiers;
        } else {
            R(0) = R(1) = R(2) = 0;
        }
        return HALTZ_VM_SYS_OK;
    }
    case HALTZ_SYS_STICK:
    case HALTZ_SYS_POINTER: {
        io_input_t in;
        io_get_input(&in);
        if (num == HALTZ_SYS_STICK) {
            R(0) = (uint16_t)in.stick.x;
            R(1) = (uint16_t)in.stick.y;
        } else { /* the pointer logic is architecture-v1 step 8: centre for now */
            R(0) = HALTZ_GPU_SCREEN_W / 2;
            R(1) = HALTZ_GPU_SCREEN_H / 2;
        }
        R(2) = in.stick.buttons;
        return HALTZ_VM_SYS_OK;
    }
    case HALTZ_SYS_KNOB: {
        io_input_t in;
        io_get_input(&in);
        R(0) = in.knob;
        return HALTZ_VM_SYS_OK;
    }
    case HALTZ_SYS_KEY_HELD:
        R(0) = fits_u8(R(0)) && key_held((uint8_t)R(0)) ? 1 : 0;
        return HALTZ_VM_SYS_OK;

    /* ---- save area: the card the program came from (cart_slot.c), or flash (HZI+) ---- */
    case HALTZ_SYS_SAVE_READ:
    case HALTZ_SYS_SAVE_WRITE: {
        uint16_t off = R(0), addr = R(1), n = R(2);
        if (h->save_size == 0) {
            return done(vm, HALTZ_ERR_BUSY); /* not started from a card */
        }
        if ((uint32_t)off + n > h->save_size || !haltz_vm_buf_ok(addr, n)) {
            return done(vm, HALTZ_ERR_BAD_VALUE);
        }
        if (h->save_flash) { /* HZI+: in flash (save_store.h) */
            if (num == HALTZ_SYS_SAVE_READ) {
                return done(vm, save_store_read(h->title, off, &vm->mem[addr], n));
            }
            R(0) = (uint16_t)save_store_write(h->title, off, &vm->mem[addr], n);
            return HALTZ_VM_SYS_YIELD; /* an NVS commit takes milliseconds */
        }
        if (num == HALTZ_SYS_SAVE_READ) {
            return done(vm, cart_slot_save_read(&h->card, off, &vm->mem[addr], n));
        }
        R(0) = (uint16_t)cart_slot_save_write(&h->card, off, &vm->mem[addr], n);
        return HALTZ_VM_SYS_YIELD; /* a card write takes tens of milliseconds */
    }
    case HALTZ_SYS_CART_INFO:
        R(0) = h->cart_type;
        R(1) = h->save_size;
        return HALTZ_VM_SYS_OK;

    /* ---- attached data (in the image, flash or PSRAM) ---- */
    case HALTZ_SYS_DATA_SIZE:
        R(0) = (uint16_t)h->data_len;
        R(1) = (uint16_t)(h->data_len >> 16);
        return HALTZ_VM_SYS_OK;
    case HALTZ_SYS_DATA_READ: {
        uint32_t off = (uint32_t)R(0) | (uint32_t)R(1) << 16;
        uint16_t addr = R(2), n = R(3);
        if (off > h->data_len || n > h->data_len - off || !haltz_vm_buf_ok(addr, n)) {
            return done(vm, HALTZ_ERR_BAD_VALUE);
        }
        memcpy(&vm->mem[addr], h->data + off, n);
        return done(vm, HALTZ_OK);
    }

    default:
        break;
    }
    if (num >= 0x10 && num < 0x40) {
        return sys_video(vm, num);
    }
    if (num >= 0x50 && num < 0x60) {
        return sys_sound(vm, num);
    }
    return HALTZ_VM_SYS_UNKNOWN;
}
