/*
 * HALTZ CPU: MFRC522 card reader chip on SPI host B (wiring-v1 stage 1, board_pins.h).
 *
 * Moves ISO 14443A frames and does MIFARE Crypto1 authentication; the commands themselves
 * are built and checked in mifare.c. Not thread-safe: cart_slot.c serialises its users.
 */
#ifndef HALTZ_CPU_RC522_H
#define HALTZ_CPU_RC522_H

#include <stdint.h>

#include "esp_err.h"
#include "mifare.h"

/* SPI host B, hard reset, chip setup (ISO 14443A at 106 kbit/s, 25 ms answer timeout,
 * 100 % ASK), antenna on. ESP_ERR_NOT_FOUND: no chip answers (version 0x00 or 0xFF). */
esp_err_t rc522_start(void);

/* VersionReg: 0x91 / 0x92 for NXP chips; clones report other values (wiring_test.c). */
uint8_t rc522_version(void);

/* The chip as a mifare_link_t (valid after rc522_start). */
const mifare_link_t *rc522_link(void);

#endif /* HALTZ_CPU_RC522_H */
