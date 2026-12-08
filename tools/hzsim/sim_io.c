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
    static haltz_io_cmd_t rx; /* under s_lock */
    pthread_mutex_lock(&s_lock);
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
    pthread_mutex_unlock(&s_lock);
}

void sim_io_set_stick(int16_t x, int16_t y, uint8_t buttons) {
    pthread_mutex_lock(&s_lock);
    s_in.stick.x = x;
    s_in.stick.y = y;
    s_in.stick.buttons = buttons;
    pthread_mutex_unlock(&s_lock);
}

void sim_io_set_knob(uint8_t value) {
    pthread_mutex_lock(&s_lock);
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
