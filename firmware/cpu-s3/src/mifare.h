/*
 * HALTZ CPU: ISO 14443A / MIFARE Classic commands for the cartridge slot (docs/vm-v1.md
 * section 8, architecture-v1 "Cartridges").
 *
 * Portable C: the commands are built and checked here (CRC_A in software, anticollision,
 * the two-step write); a reader chip only moves bytes. The RC522 driver (rc522.c) provides
 * the link; the PC tests provide a simulated card.
 *
 * Errors (haltz_err_t):
 *   HALTZ_ERR_BUSY       no card answered (none there, or it was taken away)
 *   HALTZ_ERR_BAD_CRC    an answer came back damaged (CRC_A, BCC or length)
 *   HALTZ_ERR_BAD_VALUE  the card refused (NAK, authentication failed, not MIFARE Classic)
 *   HALTZ_ERR_ARG        bad arguments
 */
#ifndef HALTZ_CPU_MIFARE_H
#define HALTZ_CPU_MIFARE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "haltz/proto.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MIFARE_BLOCK_LEN 16
#define MIFARE_KEY_LEN   6

/* What a reader chip does for us. */
typedef struct {
    /*
     * Send tx_len bytes (only tx_last_bits bits of the last byte when 1-7; 0 = all 8), then
     * receive up to rx_max bytes. Returns the number of bytes received (0 or more), or -1 if
     * nothing came back in time or the reader saw a transmission error. *rx_last_bits: valid
     * bits in the last received byte (0 = all 8), for the 4-bit ACK/NAK answers.
     * After a successful authenticate the chip encrypts and decrypts by itself.
     */
    int (*transceive)(void *ctx, const uint8_t *tx, size_t tx_len, uint8_t tx_last_bits,
                      uint8_t *rx, size_t rx_max, uint8_t *rx_last_bits);
    /* MIFARE Classic authentication (Crypto1, in the chip): cmd 0x60 key A / 0x61 key B for
     * block, with the first 4 UID bytes. True if the card accepted the key. */
    bool (*authenticate)(void *ctx, uint8_t cmd, uint8_t block, const uint8_t key[MIFARE_KEY_LEN],
                         const uint8_t uid4[4]);
    /* Leave the encrypted state (after HALT, or before talking to a new card). */
    void (*stop_crypto)(void *ctx);
    void *ctx;
} mifare_link_t;

typedef struct {
    uint8_t uid[10];
    uint8_t uid_len; /* 4, 7 or 10 */
    uint8_t sak;     /* 0x08 = MIFARE Classic 1K */
    uint16_t atqa;
} mifare_card_t;

/* ISO 14443A CRC_A (init 0x6363, reflected polynomial 0x8408), low byte first on the wire. */
uint16_t mifare_crc_a(const uint8_t *data, size_t len);

/* Wake a card (WUPA, so a halted one answers too), anticollision and SELECT through every
 * cascade level. Only one card is expected in the slot: a collision is an error. */
haltz_err_t mifare_select(const mifare_link_t *link, mifare_card_t *card);

/* Authenticate the sector of block with key A (key_b false) or B. */
haltz_err_t mifare_auth(const mifare_link_t *link, const mifare_card_t *card, uint8_t block,
                        const uint8_t key[MIFARE_KEY_LEN], bool key_b);

/* Read / write one 16-byte block of an authenticated sector. */
haltz_err_t mifare_read(const mifare_link_t *link, uint8_t block, uint8_t out[MIFARE_BLOCK_LEN]);
haltz_err_t mifare_write(const mifare_link_t *link, uint8_t block,
                         const uint8_t data[MIFARE_BLOCK_LEN]);

/* HLTA and leave the encrypted state: the card stays quiet until the next WUPA. */
void mifare_halt(const mifare_link_t *link);

/* True for a block that is a sector trailer (keys and access bits) on a 1K card. */
static inline bool mifare_is_trailer(uint8_t block) {
    return (block & 3u) == 3u;
}

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_CPU_MIFARE_H */
