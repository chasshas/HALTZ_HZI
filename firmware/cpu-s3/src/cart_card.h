/*
 * HALTZ CPU: cartridges on MIFARE Classic 1K cards (docs/vm-v1.md sections 7 and 8).
 *
 * Portable C on top of mifare.h, so the PC tests run it against a simulated card:
 *   - cart_read: the whole image (header in sector 0 blocks 1-2, then only the body blocks
 *     the length needs), checked with haltz_cart_check().
 *   - cart_save_read / cart_save_write: the 96-byte save area (sectors 14-15), only on the
 *     card the program came from.
 *   - cart_write_image: the burner. Writes header and body blocks and reads each back.
 * Block 0 and the sector trailers are never written (mifare_write refuses them too).
 *
 * Every block operation is tried up to CART_TRIES times; after a failure the card is
 * selected again (up to CART_TRIES tries; it must be the same card) and the sector
 * authenticated again. The card is halted at the end of every call, so the next call (and
 * presence polling) wakes it with WUPA. The PC test reads 97 % of the time through 7 % of
 * answers lost or damaged, and never returns wrong data.
 *
 * Sector keys: key A, the same for every sector. New cards have the transport key
 * FF FF FF FF FF FF (cart_default_key); HALTZ's own keys are still an open question (vm-v1.md
 * section 8), so the caller passes the key.
 */
#ifndef HALTZ_CPU_CART_CARD_H
#define HALTZ_CPU_CART_CARD_H

#include <stddef.h>
#include <stdint.h>

#include "haltz/cart.h"
#include "mifare.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CART_TRIES     5
#define CART_IMAGE_MAX (HALTZ_CART_HEADER_LEN + HALTZ_CART_BODY_MAX) /* 656 */

extern const uint8_t cart_default_key[MIFARE_KEY_LEN];

typedef struct {
    mifare_card_t card;          /* UID: the cartridge's serial number */
    haltz_cart_header_t header;
    uint8_t image[CART_IMAGE_MAX]; /* header + body, as haltz_cart_check / vm_run_image take */
    size_t image_len;
} cart_t;

/*
 * Read the card in the slot. HALTZ_OK and *out filled for an intact HALTZ image.
 * BUSY: no card. VERSION: a HALTZ card of another format. BAD_VALUE: not a HALTZ card, or the
 * key was refused. BAD_CRC: the card can't be read cleanly, or its image is damaged.
 */
haltz_err_t cart_read(const mifare_link_t *link, const uint8_t key[MIFARE_KEY_LEN], cart_t *out);

/* n bytes of the save area from offset (offset + n <= 96), on the card whose UID is in
 * expect (another card in the slot: BAD_VALUE). Writing changes only the touched blocks. */
haltz_err_t cart_save_read(const mifare_link_t *link, const uint8_t key[MIFARE_KEY_LEN],
                           const mifare_card_t *expect, unsigned offset, uint8_t *buf, size_t n);
haltz_err_t cart_save_write(const mifare_link_t *link, const uint8_t key[MIFARE_KEY_LEN],
                            const mifare_card_t *expect, unsigned offset, const uint8_t *buf,
                            size_t n);

/* Is expect (or, with NULL, any card) in the slot? One short conversation: SELECT, compare,
 * HALT. HALTZ_OK: there; BUSY: no card; BAD_VALUE: another card. */
haltz_err_t cart_present(const mifare_link_t *link, const mifare_card_t *expect);

/*
 * Burner: write image (header + body, an intact image whose body fits a card) to the card in
 * the slot, then read every written block back. *card (if not NULL) gets the card's UID.
 * BAD_VALUE: not a valid image, too big for a card (NO_SPACE), or the key was refused.
 */
haltz_err_t cart_write_image(const mifare_link_t *link, const uint8_t key[MIFARE_KEY_LEN],
                             const uint8_t *image, size_t len, mifare_card_t *card);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_CPU_CART_CARD_H */
