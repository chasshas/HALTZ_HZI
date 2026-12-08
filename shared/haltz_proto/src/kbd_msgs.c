/*
 * HALTZ keyboard link messages (haltz/kbd.h). KB_KEYS uses the IO_KEYS functions.
 */
#include "haltz/kbd.h"

#include "haltz/msgs.h"
#include "wire.h"

haltz_err_t haltz_kb_status_pack(const haltz_kb_status_t *msg, uint8_t *buf, size_t cap) {
    if (msg == NULL || buf == NULL) {
        return HALTZ_ERR_ARG;
    }
    if (cap < HALTZ_MSG_KB_STATUS_LEN) {
        return HALTZ_ERR_NO_SPACE;
    }
    size_t pos = 0;
    put_u32le(buf, &pos, msg->uptime_ms);
    put_u16le(buf, &pos, msg->scans_per_s);
    put_u16le(buf, &pos, msg->ghosts);
    put_u16le(buf, &pos, msg->crc_errors);
    put_u8(buf, &pos, msg->flags);
    return HALTZ_OK;
}

haltz_err_t haltz_kb_status_unpack(haltz_kb_status_t *msg, const uint8_t *buf, size_t len) {
    if (msg == NULL || buf == NULL) {
        return HALTZ_ERR_ARG;
    }
    if (len != HALTZ_MSG_KB_STATUS_LEN) {
        return HALTZ_ERR_BAD_LEN;
    }
    size_t pos = 0;
    msg->uptime_ms = get_u32le(buf, &pos);
    msg->scans_per_s = get_u16le(buf, &pos);
    msg->ghosts = get_u16le(buf, &pos);
    msg->crc_errors = get_u16le(buf, &pos);
    msg->flags = get_u8(buf, &pos);
    return HALTZ_OK;
}
