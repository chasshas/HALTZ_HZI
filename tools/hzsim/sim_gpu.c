/*
 * hzsim: the GPU side of firmware/cpu-s3/src/gpu.h. Instead of the SPI link and Pico #1 there
 * is one picture state (the GPU firmware's own gpu_state.c) and a 60 Hz panel drawn by the
 * main thread with the GPU's renderer (gpu_render.c).
 *
 * Every command goes the way it goes on the boards: packed with the shared pack rules (what
 * the S3 driver does), unpacked again (what the GPU does) and applied. PRESENT copies the
 * picture to the panel's copy; the panel shows that copy. The drawing calls themselves
 * (gpu_text_put, ...) are the firmware's gpu_cmds.c.
 */
#include <pthread.h>
#include <stdio.h>
#include <string.h>

#include "gpu.h"
#include "gpu_render.h"
#include "gpu_state.h"
#include "haltz/leds_plus.h"
#include "haltz/msgs.h"
#include "panel.h"
#include "sim.h"

#define PRESENT_WAIT_MS 200 /* about the S3 driver's frame timeout */
#define BLINK_HALF_MS   250 /* cursor blink, 2 Hz, as on the GPU */

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_shown_cond = PTHREAD_COND_INITIALIZER;
static gpu_state_t s_pic;   /* the GPU's picture: every command so far */
static gpu_state_t s_panel; /* the picture at the last PRESENT */
static uint8_t s_backlight = 255, s_panel_backlight = 255;
static uint32_t s_presents;  /* PRESENTs so far */
static uint64_t s_tx_bytes;  /* what the link would have carried (frames with their overhead) */
static haltz_leds_hold_t s_act; /* the GPU module's activity LEDs (haltz/leds_plus.h) */
static uint32_t s_shown;     /* PRESENTs the panel has shown */
static uint32_t s_rendered = 0xFFFFFFFFu;
static int s_rendered_blink = -1;
static pthread_t s_main_thread;

void sim_gpu_init(void) {
    gpu_state_init(&s_pic);
    gpu_state_init(&s_panel);
    s_main_thread = pthread_self();
}

static bool on_main_thread(void) {
    return pthread_equal(pthread_self(), s_main_thread);
}

bool sim_on_main_thread(void) {
    return on_main_thread();
}

/* The bus knob: the frame's time on the GPU link (the VM task waits for it). */
static void wire_wait(uint8_t type, const uint8_t *payload, size_t n) {
    if (on_main_thread()) {
        return;
    }
    uint32_t arrive = sim_bus_send(SIM_BUS_GPU, type, payload, n, 0);
    while ((int32_t)(arrive - sim_ms()) > 0) {
        sim_sleep_us(10000);
    }
}

haltz_err_t gpu_cmd(const haltz_gpu_cmd_t *cmd) {
    if (cmd == NULL || cmd->type == HALTZ_MSG_GPU_PRESENT ||
        cmd->type == HALTZ_MSG_GPU_STATUS_REQ) {
        return HALTZ_ERR_ARG;
    }
    uint8_t payload[HALTZ_MAX_PAYLOAD];
    size_t n = 0;
    haltz_err_t err = haltz_gpu_cmd_pack(cmd, payload, sizeof payload, &n);
    if (err != HALTZ_OK) {
        return err;
    }
    wire_wait(cmd->type, payload, n);
    static haltz_gpu_cmd_t rx; /* under s_lock */
    pthread_mutex_lock(&s_lock);
    err = haltz_gpu_cmd_unpack(&rx, cmd->type, payload, n);
    if (err != HALTZ_OK) { /* pack accepted what unpack refuses: a shared library bug */
        pthread_mutex_unlock(&s_lock);
        fprintf(stderr, "hzsim: GPU refused %s (error %d) that the S3 side packed\n",
                haltz_msg_name(cmd->type), (int)err);
        return HALTZ_OK; /* the S3 driver wouldn't know either (a NAK only counts) */
    }
    /* The S3 driver checks against its shadow and refuses what the GPU would refuse. */
    err = gpu_state_check(&s_pic, &rx);
    if (err != HALTZ_OK) {
        pthread_mutex_unlock(&s_lock);
        return err;
    }
    s_tx_bytes += n + HALTZ_FRAME_OVERHEAD;
    haltz_leds_hold_hit(&s_act, haltz_leds_gpu_kind(rx.type), sim_ms(), HALTZ_LEDS_HOLD_MS);
    if (rx.type == HALTZ_MSG_GPU_BACKLIGHT) {
        s_backlight = rx.u.backlight.level;
    } else {
        gpu_state_apply(&s_pic, &rx);
    }
    pthread_mutex_unlock(&s_lock);
    return HALTZ_OK;
}

uint16_t gpu_present(void) {
    const uint8_t id_bytes[2] = {(uint8_t)(s_presents + 1u), (uint8_t)((s_presents + 1u) >> 8)};
    wire_wait(HALTZ_MSG_GPU_PRESENT, id_bytes, sizeof id_bytes);
    pthread_mutex_lock(&s_lock);
    /* One PRESENT in flight: wait until the previous one is on the panel. The main thread
     * (the launcher) is the panel itself, so it never waits. */
    if (!on_main_thread() && s_shown != s_presents) {
        panel_gpu_wait(true);
        while (s_shown != s_presents) {
            if (!sim_cond_wait_ms(&s_shown_cond, &s_lock, PRESENT_WAIT_MS)) {
                break;
            }
        }
        panel_gpu_wait(false);
    }
    memcpy(&s_panel, &s_pic, sizeof s_panel);
    s_panel_backlight = s_backlight;
    uint16_t id = (uint16_t)++s_presents;
    s_tx_bytes += 2 + HALTZ_FRAME_OVERHEAD;
    haltz_leds_hold_hit(&s_act, HALTZ_LEDS_GPU_PRESENT, sim_ms(), HALTZ_LEDS_HOLD_MS);
    pthread_mutex_unlock(&s_lock);
    return id;
}

bool gpu_vsync(uint32_t timeout_ms) {
    pthread_mutex_lock(&s_lock);
    bool ok = true;
    bool lit = !on_main_thread() && s_shown != s_presents;
    if (lit) {
        panel_gpu_wait(true);
    }
    while (s_shown != s_presents) {
        if (!sim_cond_wait_ms(&s_shown_cond, &s_lock, timeout_ms)) {
            ok = s_shown == s_presents;
            break;
        }
    }
    if (lit) {
        panel_gpu_wait(false);
    }
    pthread_mutex_unlock(&s_lock);
    return ok;
}

void gpu_read_text(uint8_t row, uint8_t nrows, uint8_t *ch, uint8_t *fg, uint8_t *bg) {
    if (row >= HALTZ_GPU_TEXT_ROWS) {
        return;
    }
    if (nrows > HALTZ_GPU_TEXT_ROWS - row) {
        nrows = (uint8_t)(HALTZ_GPU_TEXT_ROWS - row);
    }
    size_t n = (size_t)nrows * HALTZ_GPU_TEXT_COLS;
    pthread_mutex_lock(&s_lock);
    memcpy(ch, s_pic.text_ch[row], n);
    memcpy(fg, s_pic.text_fg[row], n);
    memcpy(bg, s_pic.text_bg[row], n);
    pthread_mutex_unlock(&s_lock);
}

uint8_t gpu_read_layers(void) {
    pthread_mutex_lock(&s_lock);
    uint8_t m = s_pic.layers;
    pthread_mutex_unlock(&s_lock);
    return m;
}

bool sim_gpu_frame(uint16_t *fb, uint8_t *backlight) {
    int blink = (int)((sim_ms() / BLINK_HALF_MS) % 2 == 0);
    pthread_mutex_lock(&s_lock);
    bool blinks = gpu_state_cursor_blinks(&s_panel);
    bool redraw = s_rendered != s_presents || (blinks && blink != s_rendered_blink);
    if (redraw) {
        gpu_render_rect(&s_panel, 0, 0, HALTZ_GPU_SCREEN_W, HALTZ_GPU_SCREEN_H, blink != 0, fb);
        s_rendered = s_presents;
        s_rendered_blink = blink;
    }
    *backlight = s_panel_backlight;
    if (s_shown != s_presents) {
        s_shown = s_presents;
        pthread_cond_broadcast(&s_shown_cond);
    }
    pthread_mutex_unlock(&s_lock);
    return redraw;
}

uint32_t sim_gpu_presents(void) {
    pthread_mutex_lock(&s_lock);
    uint32_t n = s_presents;
    pthread_mutex_unlock(&s_lock);
    return n;
}

/* The link as the S3 driver would report it: always up, at 10 MHz. */
void gpu_get_stats(gpu_stats_t *out) {
    memset(out, 0, sizeof *out);
    pthread_mutex_lock(&s_lock);
    out->state = GPU_LINK_UP;
    out->spi_hz = sim_bus_rate().spi_hz;
    out->peer_proto = HALTZ_PROTO_VERSION;
    out->link_ups = 1;
    out->presents = s_presents;
    out->frames = s_shown;
    out->tx_bytes = s_tx_bytes;
    pthread_mutex_unlock(&s_lock);
}

void sim_gpu_leds(uint8_t chips[HALTZ_LEDS_GPU_CHIPS]) {
    pthread_mutex_lock(&s_lock);
    chips[HALTZ_LEDS_GPU_RING] = 0; /* no receive ring here: every command is applied at once */
    chips[HALTZ_LEDS_GPU_ACT] = haltz_leds_hold_bits(&s_act, sim_ms());
    pthread_mutex_unlock(&s_lock);
}
