/*
 * HALTZ CPU: the cartridge slot (RC522 + cart_card.c), shared by the bring-up screen and the
 * VM's save calls. One mutex serialises every card conversation; each call takes it.
 * Key: cart_default_key (the transport key of new cards) until HALTZ's own sector keys are
 * decided (vm-v1.md section 8, open question 3).
 */
#ifndef HALTZ_CPU_CART_SLOT_H
#define HALTZ_CPU_CART_SLOT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cart_card.h"
#include "esp_err.h"

/* Start the reader. ESP_ERR_NOT_FOUND: no RC522 answers (the slot then reports BUSY). */
esp_err_t cart_slot_start(void);
bool cart_slot_ready(void);
uint8_t cart_slot_version(void);

/* cart_card.h calls with the slot's link and key, under the mutex. */
haltz_err_t cart_slot_read(cart_t *out);
haltz_err_t cart_slot_save_read(const mifare_card_t *card, unsigned offset, uint8_t *buf, size_t n);
haltz_err_t cart_slot_save_write(const mifare_card_t *card, unsigned offset, const uint8_t *buf,
                                 size_t n);
haltz_err_t cart_slot_present(const mifare_card_t *card);
haltz_err_t cart_slot_burn(const uint8_t *image, size_t len, mifare_card_t *card);

#endif /* HALTZ_CPU_CART_SLOT_H */
