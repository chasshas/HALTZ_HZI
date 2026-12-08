/*
 * HALTZ CPU: the I/O command calls of io.h (protocol section 6). Each builds the command(s)
 * and hands them to io_cmd(), which checks and sends them. io_notes() splits a long tune into
 * IO_NOTES messages.
 *
 * Only FreeRTOS (one mutex), no driver calls: the firmware links it with io.c, the PC
 * simulator (tools/hzsim) with its own io_cmd().
 */
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "io.h"

static SemaphoreHandle_t s_notes_lock; /* io_notes' message buffer */

esp_err_t io_cmds_init(void) {
    if (s_notes_lock == NULL) {
        s_notes_lock = xSemaphoreCreateMutex();
    }
    return s_notes_lock != NULL ? ESP_OK : ESP_ERR_NO_MEM;
}

haltz_err_t io_led(uint8_t mode, uint8_t r, uint8_t g, uint8_t b, uint16_t period_ms,
                   uint8_t count) {
    haltz_io_cmd_t c = {.type = HALTZ_MSG_IO_LED};
    c.u.led = (haltz_io_led_t){mode, r, g, b, period_ms, count};
    return io_cmd(&c);
}

haltz_err_t io_tone(uint8_t voice, uint16_t hz, uint16_t ms) {
    haltz_io_cmd_t c = {.type = HALTZ_MSG_IO_TONE};
    c.u.tone = (haltz_io_tone_t){.voice = voice, .hz = hz, .ms = ms};
    return io_cmd(&c);
}

haltz_err_t io_notes(uint8_t voice, uint8_t flags, uint8_t tick_ms, const haltz_io_note_t *notes,
                     size_t n) {
    if (notes == NULL || n == 0) {
        return HALTZ_ERR_ARG;
    }
    if (n > HALTZ_IO_TUNE_NOTES) {
        return HALTZ_ERR_NO_SPACE;
    }
    static haltz_io_cmd_t c; /* ~260 bytes; under s_notes_lock */
    if (s_notes_lock == NULL) {
        return HALTZ_ERR_BUSY; /* io_start() not called */
    }
    xSemaphoreTake(s_notes_lock, portMAX_DELAY);
    haltz_err_t err = HALTZ_OK;
    for (int pass = 0; pass < 2 && err == HALTZ_OK; pass++) { /* 0: check all, 1: send */
        for (size_t first = 0; first < n && err == HALTZ_OK; first += HALTZ_IO_NOTES_MAX) {
            size_t cnt = n - first < HALTZ_IO_NOTES_MAX ? n - first : HALTZ_IO_NOTES_MAX;
            c.type = HALTZ_MSG_IO_NOTES;
            c.u.notes.voice = voice;
            c.u.notes.flags = first == 0 ? flags : (uint8_t)(flags & ~HALTZ_IO_NOTES_REPLACE);
            c.u.notes.tick_ms = tick_ms;
            c.u.notes.count = (uint8_t)cnt;
            memcpy(c.u.notes.notes, &notes[first], cnt * sizeof(notes[0]));
            if (pass == 0) {
                uint8_t p[HALTZ_MAX_PAYLOAD];
                err = haltz_io_cmd_pack(&c, p, sizeof(p), NULL);
            } else {
                err = io_cmd(&c);
            }
        }
    }
    xSemaphoreGive(s_notes_lock);
    return err;
}

haltz_err_t io_sfx(uint8_t id, uint8_t voice) {
    haltz_io_cmd_t c = {.type = HALTZ_MSG_IO_SFX};
    c.u.sfx = (haltz_io_sfx_msg_t){.id = id, .voice = voice};
    return io_cmd(&c);
}

haltz_err_t io_stop(uint8_t voices) {
    haltz_io_cmd_t c = {.type = HALTZ_MSG_IO_STOP};
    c.u.stop.voices = voices;
    return io_cmd(&c);
}

haltz_err_t io_volume(uint8_t voices, uint8_t level) {
    haltz_io_cmd_t c = {.type = HALTZ_MSG_IO_VOLUME};
    c.u.volume = (haltz_io_volume_t){.voices = voices, .level = level};
    return io_cmd(&c);
}

haltz_err_t io_stick_calibrate(void) {
    haltz_io_cmd_t c = {.type = HALTZ_MSG_IO_STICK_CAL};
    return io_cmd(&c);
}

haltz_err_t io_bt(uint8_t action) {
    haltz_io_cmd_t c = {.type = HALTZ_MSG_IO_BT};
    c.u.bt.action = action;
    return io_cmd(&c);
}
