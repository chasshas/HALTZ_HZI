#include "cart_card.h"

#include <stdbool.h>
#include <string.h>

const uint8_t cart_default_key[MIFARE_KEY_LEN] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

/* One conversation with one card. */
typedef struct {
    const mifare_link_t *link;
    const uint8_t *key;
    mifare_card_t card;
    int auth_sector; /* -1: none */
} sess_t;

static bool same_card(const mifare_card_t *a, const mifare_card_t *b) {
    return a->uid_len == b->uid_len && memcmp(a->uid, b->uid, a->uid_len) == 0;
}

/* Select the card in the slot; if expect is given, it must be that card. */
static haltz_err_t begin(sess_t *s, const mifare_link_t *link, const uint8_t *key,
                         const mifare_card_t *expect) {
    s->link = link;
    s->key = key;
    s->auth_sector = -1;
    haltz_err_t err = HALTZ_ERR_BUSY;
    for (int t = 0; t < CART_TRIES && err != HALTZ_OK; t++) {
        err = mifare_select(link, &s->card);
        if (err == HALTZ_ERR_BUSY && t > 0) {
            break; /* nothing there twice: no card */
        }
    }
    if (err == HALTZ_OK && expect != NULL && !same_card(expect, &s->card)) {
        mifare_halt(link);
        return HALTZ_ERR_BAD_VALUE;
    }
    return err;
}

/* After a failed operation the card has gone back to idle: select the same card again. */
static haltz_err_t recover(sess_t *s) {
    mifare_card_t was = s->card;
    s->auth_sector = -1;
    haltz_err_t err = HALTZ_ERR_BUSY;
    for (int t = 0; t < CART_TRIES && err != HALTZ_OK; t++) {
        err = mifare_select(s->link, &s->card);
    }
    if (err == HALTZ_OK && !same_card(&was, &s->card)) {
        return HALTZ_ERR_BAD_VALUE; /* someone swapped the card */
    }
    return err;
}

static haltz_err_t ensure_auth(sess_t *s, uint8_t block) {
    int sector = block / 4;
    if (s->auth_sector == sector) {
        return HALTZ_OK;
    }
    haltz_err_t err = mifare_auth(s->link, &s->card, block, s->key, false);
    if (err == HALTZ_OK) {
        s->auth_sector = sector;
    }
    return err;
}

static haltz_err_t block_io(sess_t *s, uint8_t block, uint8_t *data, bool write) {
    haltz_err_t err = HALTZ_ERR_BUSY;
    for (int t = 0; t < CART_TRIES; t++) {
        err = ensure_auth(s, block);
        if (err == HALTZ_OK) {
            err = write ? mifare_write(s->link, block, data) : mifare_read(s->link, block, data);
            if (err == HALTZ_OK) {
                return HALTZ_OK;
            }
        }
        haltz_err_t r = recover(s);
        if (r != HALTZ_OK) {
            return r; /* card gone (BUSY) or swapped (BAD_VALUE) */
        }
    }
    return err;
}

static haltz_err_t read_block(sess_t *s, uint8_t block, uint8_t out[MIFARE_BLOCK_LEN]) {
    return block_io(s, block, out, false);
}

/* Write, then read back and compare (a write the card ACKed can still have gone wrong
 * if the card left the field during programming). */
static haltz_err_t write_block(sess_t *s, uint8_t block, const uint8_t data[MIFARE_BLOCK_LEN]) {
    uint8_t buf[MIFARE_BLOCK_LEN];
    for (int t = 0; t < CART_TRIES; t++) {
        memcpy(buf, data, sizeof(buf));
        haltz_err_t err = block_io(s, block, buf, true);
        if (err == HALTZ_OK) {
            err = read_block(s, block, buf);
        }
        if (err != HALTZ_OK) {
            return err;
        }
        if (memcmp(buf, data, sizeof(buf)) == 0) {
            return HALTZ_OK;
        }
    }
    return HALTZ_ERR_BAD_CRC;
}

static haltz_err_t end(sess_t *s, haltz_err_t err) {
    if (err != HALTZ_ERR_BUSY) {
        mifare_halt(s->link);
    }
    return err;
}

haltz_err_t cart_read(const mifare_link_t *link, const uint8_t key[MIFARE_KEY_LEN], cart_t *out) {
    if (link == NULL || key == NULL || out == NULL) {
        return HALTZ_ERR_ARG;
    }
    memset(out, 0, sizeof(*out));
    sess_t s;
    haltz_err_t err = begin(&s, link, key, NULL);
    if (err != HALTZ_OK) {
        return err;
    }
    out->card = s.card;
    uint8_t *hdr = out->image;
    err = read_block(&s, HALTZ_CART_HEADER_BLOCK, hdr);
    if (err == HALTZ_OK) {
        err = read_block(&s, HALTZ_CART_HEADER_BLOCK + 1, hdr + MIFARE_BLOCK_LEN);
    }
    if (err != HALTZ_OK) {
        return end(&s, err);
    }
    err = haltz_cart_header_unpack(hdr, &out->header);
    if (err != HALTZ_OK) {
        return end(&s, err); /* BAD_VALUE: not HALTZ; VERSION: another format */
    }
    unsigned len = out->header.length;
    if (len > HALTZ_CART_BODY_MAX) {
        return end(&s, HALTZ_ERR_BAD_VALUE); /* a flash-sized image can't be on a card */
    }
    uint8_t *body = out->image + HALTZ_CART_HEADER_LEN;
    for (unsigned off = 0; off < len && err == HALTZ_OK; off += MIFARE_BLOCK_LEN) {
        err = read_block(&s, (uint8_t)haltz_cart_body_block(off), body + off);
    }
    if (err == HALTZ_OK) {
        err = haltz_cart_check(hdr, body, len, &out->header);
    }
    if (err == HALTZ_OK) {
        out->image_len = HALTZ_CART_HEADER_LEN + len;
    }
    return end(&s, err);
}

static bool save_range_ok(unsigned offset, size_t n) {
    return offset <= HALTZ_CART_SAVE_LEN && n <= HALTZ_CART_SAVE_LEN - offset;
}

haltz_err_t cart_save_read(const mifare_link_t *link, const uint8_t key[MIFARE_KEY_LEN],
                           const mifare_card_t *expect, unsigned offset, uint8_t *buf, size_t n) {
    if (link == NULL || key == NULL || expect == NULL || (buf == NULL && n > 0)) {
        return HALTZ_ERR_ARG;
    }
    if (!save_range_ok(offset, n)) {
        return HALTZ_ERR_BAD_VALUE;
    }
    if (n == 0) {
        return HALTZ_OK;
    }
    sess_t s;
    haltz_err_t err = begin(&s, link, key, expect);
    if (err != HALTZ_OK) {
        return err;
    }
    size_t done = 0;
    while (done < n && err == HALTZ_OK) {
        unsigned off = offset + (unsigned)done, in = off % MIFARE_BLOCK_LEN;
        uint8_t blk[MIFARE_BLOCK_LEN];
        err = read_block(&s, (uint8_t)haltz_cart_save_block(off), blk);
        size_t k = MIFARE_BLOCK_LEN - in < n - done ? MIFARE_BLOCK_LEN - in : n - done;
        if (err == HALTZ_OK) {
            memcpy(buf + done, blk + in, k);
        }
        done += k;
    }
    return end(&s, err);
}

haltz_err_t cart_save_write(const mifare_link_t *link, const uint8_t key[MIFARE_KEY_LEN],
                            const mifare_card_t *expect, unsigned offset, const uint8_t *buf,
                            size_t n) {
    if (link == NULL || key == NULL || expect == NULL || (buf == NULL && n > 0)) {
        return HALTZ_ERR_ARG;
    }
    if (!save_range_ok(offset, n)) {
        return HALTZ_ERR_BAD_VALUE;
    }
    if (n == 0) {
        return HALTZ_OK;
    }
    sess_t s;
    haltz_err_t err = begin(&s, link, key, expect);
    if (err != HALTZ_OK) {
        return err;
    }
    size_t done = 0;
    while (done < n && err == HALTZ_OK) {
        unsigned off = offset + (unsigned)done, in = off % MIFARE_BLOCK_LEN;
        uint8_t block = (uint8_t)haltz_cart_save_block(off);
        size_t k = MIFARE_BLOCK_LEN - in < n - done ? MIFARE_BLOCK_LEN - in : n - done;
        uint8_t blk[MIFARE_BLOCK_LEN];
        if (k < MIFARE_BLOCK_LEN) {
            err = read_block(&s, block, blk); /* keep the bytes around the change */
        }
        if (err == HALTZ_OK) {
            memcpy(blk + in, buf + done, k);
            err = write_block(&s, block, blk);
        }
        done += k;
    }
    return end(&s, err);
}

haltz_err_t cart_present(const mifare_link_t *link, const mifare_card_t *expect) {
    if (link == NULL) {
        return HALTZ_ERR_ARG;
    }
    sess_t s;
    haltz_err_t err = begin(&s, link, cart_default_key, expect);
    return err == HALTZ_OK ? end(&s, HALTZ_OK) : err;
}

haltz_err_t cart_write_image(const mifare_link_t *link, const uint8_t key[MIFARE_KEY_LEN],
                             const uint8_t *image, size_t len, mifare_card_t *card) {
    if (link == NULL || key == NULL || image == NULL) {
        return HALTZ_ERR_ARG;
    }
    if (len < HALTZ_CART_HEADER_LEN) {
        return HALTZ_ERR_BAD_VALUE;
    }
    haltz_cart_header_t h;
    haltz_err_t err = haltz_cart_check(image, image + HALTZ_CART_HEADER_LEN,
                                       len - HALTZ_CART_HEADER_LEN, &h);
    if (err != HALTZ_OK) {
        return err;
    }
    if (h.length > HALTZ_CART_BODY_MAX) {
        return HALTZ_ERR_NO_SPACE;
    }
    sess_t s;
    err = begin(&s, link, key, NULL);
    if (err != HALTZ_OK) {
        return err;
    }
    if (card != NULL) {
        *card = s.card;
    }
    err = write_block(&s, HALTZ_CART_HEADER_BLOCK, image);
    if (err == HALTZ_OK) {
        err = write_block(&s, HALTZ_CART_HEADER_BLOCK + 1, image + MIFARE_BLOCK_LEN);
    }
    const uint8_t *body = image + HALTZ_CART_HEADER_LEN;
    for (unsigned off = 0; off < h.length && err == HALTZ_OK; off += MIFARE_BLOCK_LEN) {
        uint8_t blk[MIFARE_BLOCK_LEN] = {0}; /* the last block is padded with 0 */
        size_t k = h.length - off < MIFARE_BLOCK_LEN ? h.length - off : MIFARE_BLOCK_LEN;
        memcpy(blk, body + off, k);
        err = write_block(&s, (uint8_t)haltz_cart_body_block(off), blk);
    }
    return end(&s, err);
}
