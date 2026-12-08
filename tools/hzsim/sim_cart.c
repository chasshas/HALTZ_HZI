/*
 * hzsim: the cartridge slot (cart_slot.h) without a reader: no card is ever there, so a
 * program's SAVE_READ / SAVE_WRITE answer BUSY, as on the board without a card.
 */
#include "cart_slot.h"

esp_err_t cart_slot_start(void) {
    return ESP_ERR_NOT_FOUND;
}

bool cart_slot_ready(void) {
    return false;
}

uint8_t cart_slot_version(void) {
    return 0;
}

haltz_err_t cart_slot_read(cart_t *out) {
    (void)out;
    return HALTZ_ERR_BUSY;
}

haltz_err_t cart_slot_save_read(const mifare_card_t *card, unsigned offset, uint8_t *buf, size_t n) {
    (void)card;
    (void)offset;
    (void)buf;
    (void)n;
    return HALTZ_ERR_BUSY;
}

haltz_err_t cart_slot_save_write(const mifare_card_t *card, unsigned offset, const uint8_t *buf,
                                 size_t n) {
    (void)card;
    (void)offset;
    (void)buf;
    (void)n;
    return HALTZ_ERR_BUSY;
}

haltz_err_t cart_slot_present(const mifare_card_t *card) {
    (void)card;
    return HALTZ_ERR_BUSY;
}

haltz_err_t cart_slot_burn(const uint8_t *image, size_t len, mifare_card_t *card) {
    (void)image;
    (void)len;
    (void)card;
    return HALTZ_ERR_BUSY;
}
