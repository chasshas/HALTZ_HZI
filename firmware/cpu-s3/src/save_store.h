/*
 * HALTZ CPU: save areas in flash for programs that don't come from a card (HZI+,
 * docs/hziplus-v1.md section 2). Same size and meaning as a card's save area
 * (HALTZ_CART_SAVE_LEN bytes, docs/vm-v1.md SAVE_READ / SAVE_WRITE); a program's area is found
 * by its title. A new area reads as zeros.
 *
 * Board: save_nvs.c (NVS namespace "save"). hzsim: sim_save.c. Called only from the VM task.
 */
#ifndef HALTZ_CPU_SAVE_STORE_H
#define HALTZ_CPU_SAVE_STORE_H

#include <stddef.h>
#include <stdint.h>

#include "haltz/proto.h"

#ifdef __cplusplus
extern "C" {
#endif

/* n bytes from offset of the area of the program called title. BAD_VALUE if the range doesn't
 * fit in HALTZ_CART_SAVE_LEN, BUSY if the flash can't be read. */
haltz_err_t save_store_read(const char *title, unsigned offset, uint8_t *buf, size_t n);
/* Writes and commits at once (a few milliseconds on the board). */
haltz_err_t save_store_write(const char *title, unsigned offset, const uint8_t *buf, size_t n);

/* The NVS key for a title: "sv" + 8 hex digits of its FNV-1a hash (NVS keys are at most 15
 * characters, titles up to 16). out needs 11 bytes. */
void save_store_key(const char *title, char out[11]);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_CPU_SAVE_STORE_H */
