/*
 * hzsim: the I/O board side of firmware/cpu-s3/src/io.h. Instead of the UART link and the
 * ESP32 there is the I/O firmware's own sound sequencer (tunes.c) and LED patterns (ledfx.c);
 * the buzzers come out of the PC's speakers and the LED is drawn under the screen. Input
 * (keys, stick, knob) is set by the main thread from the PC's keyboard and mouse.
 *
 * Every command is packed with the shared pack rules (what the S3 driver does), unpacked again
 * (what the I/O board does) and applied like io_fx.c's fx_cmd(). The command calls themselves
 * (io_led, io_notes, ...) are the firmware's io_cmds.c.
 */
#include <pthread.h>
#include <stdio.h>
#include <string.h>

#include "haltz/leds_plus.h"
#include "haltz/msgs.h"
#include "io.h"
#include "ledfx.h"
#include "sim.h"
#include "tunes.h"

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static seq_t s_seq;
static ledfx_t s_led;
static uint8_t s_volume[HALTZ_IO_VOICES] = {HALTZ_IO_VOLUME_FULL, HALTZ_IO_VOLUME_FULL};
static io_input_t s_in;
static uint32_t s_seq_ms;     /* sim_io_tick: time the sequencer has reached */
static uint32_t s_audio_frac; /* sim_io_audio: samples into the current millisecond */
static double s_phase[HALTZ_IO_VOICES];
static uint32_t s_tx_frames, s_rx_frames; /* what the link would have carried */
static uint64_t s_tx_bytes;
static haltz_leds_hold_t s_hold;     /* knob turning (haltz/leds_plus.h) */
static haltz_leds_hold_t s_hold_out; /* a keyboard report came (chip 1's KB_KEYS) */

void sim_io_init(void) {
    seq_init(&s_seq);
    ledfx_init(&s_led);
    memset(&s_in, 0, sizeof s_in);
    s_in.knob = 128;
    s_in.keyboard = true;
    s_in.stick_ok = true;
    s_in.devices = 0x01;
    s_seq_ms = sim_ms();
}

/* fx_cmd() of firmware/io-esp32/main/io_fx.c, under s_lock. */
static haltz_err_t fx_apply(const haltz_io_cmd_t *cmd) {
    switch (cmd->type) {
    case HALTZ_MSG_IO_LED: ledfx_set(&s_led, &cmd->u.led, sim_ms()); return HALTZ_OK;
    case HALTZ_MSG_IO_TONE:
        seq_tone(&s_seq, cmd->u.tone.voice, cmd->u.tone.hz, cmd->u.tone.ms);
        return HALTZ_OK;
    case HALTZ_MSG_IO_NOTES: return seq_notes(&s_seq, &cmd->u.notes);
    case HALTZ_MSG_IO_SFX: seq_sfx(&s_seq, cmd->u.sfx.voice, cmd->u.sfx.id); return HALTZ_OK;
    case HALTZ_MSG_IO_STOP:
        for (int v = 0; v < HALTZ_IO_VOICES; v++) {
            if (cmd->u.stop.voices & (1u << v)) {
                seq_stop(&s_seq, v);
            }
        }
        return HALTZ_OK;
    case HALTZ_MSG_IO_VOLUME:
        for (int v = 0; v < HALTZ_IO_VOICES; v++) {
            if (cmd->u.volume.voices & (1u << v)) {
                s_volume[v] = cmd->u.volume.level;
            }
        }
        return HALTZ_OK;
    case HALTZ_MSG_IO_STICK_CAL: /* the mouse stick needs no centre */
    case HALTZ_MSG_IO_BT:        /* the PC keyboard is always connected */
        return HALTZ_OK;
    default: return HALTZ_ERR_UNKNOWN_TYPE;
    }
}

haltz_err_t io_cmd(const haltz_io_cmd_t *cmd) {
    if (cmd == NULL) {
        return HALTZ_ERR_ARG;
    }
    uint8_t p[HALTZ_MAX_PAYLOAD];
    size_t n = 0;
    haltz_err_t err = haltz_io_cmd_pack(cmd, p, sizeof p, &n);
    if (err != HALTZ_OK) {
        return err;
    }
    if (!sim_on_main_thread()) { /* the bus knob: the frame's time on the I/O link */
        uint32_t arrive = sim_bus_send(SIM_BUS_S3_IO, cmd->type, p, n, 0);
        while ((int32_t)(arrive - sim_ms()) > 0) {
            sim_sleep_us(10000);
        }
    }
    static haltz_io_cmd_t rx; /* under s_lock */
    pthread_mutex_lock(&s_lock);
    s_tx_frames++;
    s_tx_bytes += n + HALTZ_FRAME_OVERHEAD;
    err = haltz_io_cmd_unpack(&rx, cmd->type, p, n);
    if (err == HALTZ_OK) {
        err = fx_apply(&rx);
    }
    pthread_mutex_unlock(&s_lock);
    if (err != HALTZ_OK) { /* the board would NAK it; the S3 driver only counts NAKs */
        fprintf(stderr, "hzsim: I/O board refused %s (error %d)\n", haltz_msg_name(cmd->type),
                (int)err);
    }
    return HALTZ_OK;
}

void io_get_input(io_input_t *out) {
    pthread_mutex_lock(&s_lock);
    *out = s_in;
    pthread_mutex_unlock(&s_lock);
}

void sim_io_set_keys(const haltz_io_keys_t *keys) {
    pthread_mutex_lock(&s_lock);
    s_in.keys = *keys;
    s_rx_frames++; /* IO_KEYS */
    haltz_leds_hold_hit(&s_hold_out, HALTZ_LEDS_IO_KB_KEYS, sim_ms(), HALTZ_LEDS_HOLD_MS);
    pthread_mutex_unlock(&s_lock);
}

void sim_io_set_stick(int16_t x, int16_t y, uint8_t buttons) {
    pthread_mutex_lock(&s_lock);
    if (x != s_in.stick.x || y != s_in.stick.y || buttons != s_in.stick.buttons) {
        s_rx_frames++; /* IO_STICK */
    }
    s_in.stick.x = x;
    s_in.stick.y = y;
    s_in.stick.buttons = buttons;
    pthread_mutex_unlock(&s_lock);
}

void sim_io_set_knob(uint8_t value) {
    pthread_mutex_lock(&s_lock);
    if (value != s_in.knob) {
        s_rx_frames++; /* IO_KNOB */
        haltz_leds_hold_hit(&s_hold, HALTZ_LEDS_IO_KNOB, sim_ms(), 250);
    }
    s_in.knob = value;
    pthread_mutex_unlock(&s_lock);
}

void sim_io_led(uint8_t rgb[3]) {
    pthread_mutex_lock(&s_lock);
    rgb_t c = ledfx_eval(&s_led, sim_ms());
    pthread_mutex_unlock(&s_lock);
    rgb[0] = c.r;
    rgb[1] = c.g;
    rgb[2] = c.b;
}

void sim_io_voices(uint16_t hz[2]) {
    pthread_mutex_lock(&s_lock);
    for (int v = 0; v < HALTZ_IO_VOICES; v++) {
        hz[v] = s_volume[v] != 0 ? seq_output_hz(&s_seq, v) : 0;
    }
    pthread_mutex_unlock(&s_lock);
}

void sim_io_tick(void) {
    uint32_t now = sim_ms();
    pthread_mutex_lock(&s_lock);
    if (now != s_seq_ms) {
        seq_advance(&s_seq, now - s_seq_ms);
        s_seq_ms = now;
    }
    pthread_mutex_unlock(&s_lock);
}

/* Pulse width for a volume, as io_fx.c's volume_duty(): 0..50 %, square curve. */
static double volume_duty(uint8_t level) {
    return 0.5 * (double)level * level / (255.0 * 255.0);
}

void sim_io_audio(int16_t *out, int n, int rate) {
    const uint32_t per_ms = (uint32_t)rate / 1000u;
    pthread_mutex_lock(&s_lock);
    for (int i = 0; i < n; i++) {
        if (s_audio_frac == 0) {
            seq_advance(&s_seq, 1);
        }
        s_audio_frac = (s_audio_frac + 1) % per_ms;
        double sample = 0;
        for (int v = 0; v < HALTZ_IO_VOICES; v++) {
            uint16_t hz = seq_output_hz(&s_seq, v);
            double duty = volume_duty(s_volume[v]);
            if (hz == 0 || duty == 0) {
                continue;
            }
            s_phase[v] += (double)hz / rate;
            s_phase[v] -= (int)s_phase[v];
            /* A buzzer driven by a pulse: high for duty of the period. Minus the average,
             * so silence and sound sit around the same level. */
            sample += (s_phase[v] < duty ? 1.0 : 0.0) - duty;
        }
        out[i] = (int16_t)(sample * 9000.0);
    }
    pthread_mutex_unlock(&s_lock);
}

/* The link as the S3 driver would report it: always up; the board's IO_STATUS every 250 ms. */
void io_get_stats(io_stats_t *out) {
    memset(out, 0, sizeof *out);
    pthread_mutex_lock(&s_lock);
    out->state = IO_LINK_UP;
    out->peer_proto = HALTZ_PROTO_VERSION;
    out->link_ups = 1;
    out->rx_frames = s_rx_frames + sim_ms() / 250u;
    out->tx_frames = s_tx_frames;
    out->tx_bytes = s_tx_bytes;
    pthread_mutex_unlock(&s_lock);
}

void sim_io_leds(uint8_t chips[HALTZ_LEDS_IO_CHIPS]) {
    uint16_t hz[2];
    sim_io_voices(hz);
    pthread_mutex_lock(&s_lock);
    uint8_t in = haltz_leds_stick(s_in.stick.x, s_in.stick.y, s_in.stick.buttons);
    in |= haltz_leds_hold_bits(&s_hold, sim_ms());
    if (s_in.keys.count > 0) {
        in |= HALTZ_LEDS_IO_KEY;
    }
    if (s_in.devices != 0) {
        in |= HALTZ_LEDS_IO_BT;
    }
    /* the PC keyboard is the Bluetooth keyboard: always connected; Shift / Ctrl / Alt held */
    uint8_t out = HALTZ_LEDS_IO_CPU | HALTZ_LEDS_IO_KBD; /* the link is always up here */
    out |= haltz_leds_hold_bits(&s_hold_out, sim_ms()) & HALTZ_LEDS_IO_KB_KEYS;
    out |= (s_in.keys.modifiers & HALTZ_IO_MOD_SHIFT) ? HALTZ_LEDS_IO_SHIFT : 0;
    out |= (s_in.keys.modifiers & HALTZ_IO_MOD_CTRL) ? HALTZ_LEDS_IO_CTRL : 0;
    out |= (s_in.keys.modifiers & HALTZ_IO_MOD_ALT) ? HALTZ_LEDS_IO_ALT : 0;
    pthread_mutex_unlock(&s_lock);
    out |= hz[0] ? HALTZ_LEDS_IO_VOICE_A : 0;
    out |= hz[1] ? HALTZ_LEDS_IO_VOICE_B : 0;
    chips[HALTZ_LEDS_IO_IN] = in;
    chips[HALTZ_LEDS_IO_OUT] = out;
}
