#include "mifare.h"

#include <string.h>

#define CMD_WUPA     0x52 /* 7 bits */
#define CMD_SEL_CL1  0x93 /* + 2 per cascade level */
#define NVB_ANTICOLL 0x20 /* SEL + NVB only: "send your UID" */
#define NVB_SELECT   0x70 /* SEL + NVB + 4 UID bytes + BCC: select that card */
#define CMD_READ     0x30
#define CMD_WRITE    0xA0
#define CMD_HALT     0x50
#define UID_CT       0x88 /* cascade tag: more UID bytes at the next level */
#define SAK_MORE     0x04 /* UID not complete */
#define ACK          0x0A

uint16_t mifare_crc_a(const uint8_t *data, size_t len) {
    uint16_t crc = 0x6363;
    for (size_t i = 0; i < len; i++) {
        uint8_t b = (uint8_t)(data[i] ^ (uint8_t)crc);
        b = (uint8_t)(b ^ (uint8_t)(b << 4));
        crc = (uint16_t)((crc >> 8) ^ ((uint16_t)b << 8) ^ ((uint16_t)b << 3) ^ (b >> 4));
    }
    return crc;
}

static void put_crc(uint8_t *frame, size_t len) {
    uint16_t c = mifare_crc_a(frame, len);
    frame[len] = (uint8_t)c;
    frame[len + 1] = (uint8_t)(c >> 8);
}

static bool crc_ok(const uint8_t *frame, size_t len_with_crc) {
    if (len_with_crc < 3) {
        return false;
    }
    uint16_t c = mifare_crc_a(frame, len_with_crc - 2);
    return frame[len_with_crc - 2] == (uint8_t)c && frame[len_with_crc - 1] == (uint8_t)(c >> 8);
}

static int xfer(const mifare_link_t *l, const uint8_t *tx, size_t tx_len, uint8_t tx_bits,
                uint8_t *rx, size_t rx_max, uint8_t *rx_bits) {
    uint8_t dummy;
    return l->transceive(l->ctx, tx, tx_len, tx_bits, rx, rx_max, rx_bits ? rx_bits : &dummy);
}

/* A 4-bit ACK, or the error for whatever came back instead. */
static haltz_err_t ack(int n, const uint8_t *rx, uint8_t bits) {
    if (n < 0) {
        return HALTZ_ERR_BUSY;
    }
    if (n == 1 && bits == 4 && (rx[0] & 0x0Fu) == ACK) {
        return HALTZ_OK;
    }
    return (n == 1 && bits == 4) ? HALTZ_ERR_BAD_VALUE : HALTZ_ERR_BAD_CRC;
}

haltz_err_t mifare_select(const mifare_link_t *link, mifare_card_t *card) {
    if (link == NULL || card == NULL) {
        return HALTZ_ERR_ARG;
    }
    memset(card, 0, sizeof(*card));
    if (link->stop_crypto) {
        link->stop_crypto(link->ctx);
    }
    uint8_t rx[8];
    const uint8_t wupa = CMD_WUPA;
    /* Twice: a card left half-selected by an earlier try may miss the first one. */
    int n = xfer(link, &wupa, 1, 7, rx, sizeof(rx), NULL);
    if (n != 2) {
        n = xfer(link, &wupa, 1, 7, rx, sizeof(rx), NULL);
    }
    if (n != 2) {
        return n < 0 ? HALTZ_ERR_BUSY : HALTZ_ERR_BAD_CRC;
    }
    card->atqa = (uint16_t)(rx[0] | (rx[1] << 8));

    for (int level = 0; level < 3; level++) {
        uint8_t sel = (uint8_t)(CMD_SEL_CL1 + 2 * level);
        uint8_t tx[9] = {sel, NVB_ANTICOLL};
        n = xfer(link, tx, 2, 0, rx, sizeof(rx), NULL);
        if (n != 5) {
            return n < 0 ? HALTZ_ERR_BUSY : HALTZ_ERR_BAD_CRC;
        }
        if ((rx[0] ^ rx[1] ^ rx[2] ^ rx[3]) != rx[4]) {
            return HALTZ_ERR_BAD_CRC; /* BCC: damaged, or two cards answered at once */
        }
        tx[1] = NVB_SELECT;
        memcpy(&tx[2], rx, 5);
        put_crc(tx, 7);
        uint8_t uid_part[4];
        memcpy(uid_part, rx, 4);
        n = xfer(link, tx, 9, 0, rx, sizeof(rx), NULL);
        if (n != 3 || !crc_ok(rx, 3)) {
            return n < 0 ? HALTZ_ERR_BUSY : HALTZ_ERR_BAD_CRC;
        }
        uint8_t sak = rx[0];
        if (sak & SAK_MORE) {
            if (uid_part[0] != UID_CT) {
                return HALTZ_ERR_BAD_CRC;
            }
            memcpy(&card->uid[card->uid_len], &uid_part[1], 3);
            card->uid_len = (uint8_t)(card->uid_len + 3);
            continue;
        }
        memcpy(&card->uid[card->uid_len], uid_part, 4);
        card->uid_len = (uint8_t)(card->uid_len + 4);
        card->sak = sak;
        return HALTZ_OK;
    }
    return HALTZ_ERR_BAD_CRC; /* SAK still said "more" after three levels */
}

haltz_err_t mifare_auth(const mifare_link_t *link, const mifare_card_t *card, uint8_t block,
                        const uint8_t key[MIFARE_KEY_LEN], bool key_b) {
    if (link == NULL || card == NULL || key == NULL || card->uid_len < 4) {
        return HALTZ_ERR_ARG;
    }
    /* MIFARE Classic authenticates with the last 4 bytes of the UID. */
    const uint8_t *uid4 = &card->uid[card->uid_len - 4];
    return link->authenticate(link->ctx, key_b ? 0x61 : 0x60, block, key, uid4)
               ? HALTZ_OK
               : HALTZ_ERR_BAD_VALUE;
}

haltz_err_t mifare_read(const mifare_link_t *link, uint8_t block, uint8_t out[MIFARE_BLOCK_LEN]) {
    if (link == NULL || out == NULL) {
        return HALTZ_ERR_ARG;
    }
    uint8_t tx[4] = {CMD_READ, block};
    put_crc(tx, 2);
    uint8_t rx[MIFARE_BLOCK_LEN + 2], bits = 0;
    int n = xfer(link, tx, sizeof(tx), 0, rx, sizeof(rx), &bits);
    if (n == 1 && bits == 4) {
        return HALTZ_ERR_BAD_VALUE; /* NAK: not authenticated for this sector */
    }
    if (n < 0) {
        return HALTZ_ERR_BUSY;
    }
    if (n != (int)sizeof(rx) || !crc_ok(rx, sizeof(rx))) {
        return HALTZ_ERR_BAD_CRC;
    }
    memcpy(out, rx, MIFARE_BLOCK_LEN);
    return HALTZ_OK;
}

haltz_err_t mifare_write(const mifare_link_t *link, uint8_t block,
                         const uint8_t data[MIFARE_BLOCK_LEN]) {
    /* Never block 0 (manufacturer) or a trailer: a bad trailer locks its sector for good. */
    if (link == NULL || data == NULL || block == 0 || mifare_is_trailer(block)) {
        return HALTZ_ERR_ARG;
    }
    uint8_t tx[MIFARE_BLOCK_LEN + 2] = {CMD_WRITE, block};
    put_crc(tx, 2);
    uint8_t rx[2], bits = 0;
    int n = xfer(link, tx, 4, 0, rx, sizeof(rx), &bits);
    haltz_err_t err = ack(n, rx, bits);
    if (err != HALTZ_OK) {
        return err;
    }
    memcpy(tx, data, MIFARE_BLOCK_LEN);
    put_crc(tx, MIFARE_BLOCK_LEN);
    n = xfer(link, tx, sizeof(tx), 0, rx, sizeof(rx), &bits);
    return ack(n, rx, bits);
}

void mifare_halt(const mifare_link_t *link) {
    if (link == NULL) {
        return;
    }
    uint8_t tx[4] = {CMD_HALT, 0x00};
    put_crc(tx, 2);
    uint8_t rx[2];
    (void)xfer(link, tx, sizeof(tx), 0, rx, sizeof(rx), NULL); /* no answer = halted */
    if (link->stop_crypto) {
        link->stop_crypto(link->ctx);
    }
}
