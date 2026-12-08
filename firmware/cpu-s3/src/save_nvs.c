/*
 * HALTZ CPU: save areas in NVS (save_store.h). One blob of HALTZ_CART_SAVE_LEN bytes per
 * program in namespace "save". NVS spreads its writes over the partition's pages, so saves wear
 * the flash far less than a card block; still, programs save on purpose, not every frame.
 * Only the VM task calls these, so there is no lock.
 */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "haltz/cart.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "save_store.h"

static bool s_ready;

static bool ready(void) {
    if (s_ready) {
        return true;
    }
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        /* A full or foreign-format partition: start it again (only saves live there). */
        printf("save: NVS partition %s, erasing it\n", esp_err_to_name(err));
        if (nvs_flash_erase() == ESP_OK) {
            err = nvs_flash_init();
        }
    }
    if (err != ESP_OK) {
        printf("save: NVS not usable: %s\n", esp_err_to_name(err));
        return false;
    }
    s_ready = true;
    return true;
}

void save_store_key(const char *title, char out[11]) {
    uint32_t h = 2166136261u; /* FNV-1a */
    for (const char *p = title; *p != '\0'; p++) {
        h = (h ^ (uint8_t)*p) * 16777619u;
    }
    snprintf(out, 11, "sv%08x", (unsigned)h);
}

/* The whole area: zeros when it was never written. */
static haltz_err_t load(nvs_handle_t nvs, const char *key, uint8_t area[HALTZ_CART_SAVE_LEN]) {
    memset(area, 0, HALTZ_CART_SAVE_LEN);
    size_t len = HALTZ_CART_SAVE_LEN;
    esp_err_t err = nvs_get_blob(nvs, key, area, &len);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return HALTZ_OK;
    }
    if (err != ESP_OK || len != HALTZ_CART_SAVE_LEN) {
        memset(area, 0, HALTZ_CART_SAVE_LEN);
        return err == ESP_OK ? HALTZ_OK : HALTZ_ERR_BUSY; /* wrong size: start it again */
    }
    return HALTZ_OK;
}

static bool in_range(unsigned offset, size_t n) {
    return offset <= HALTZ_CART_SAVE_LEN && n <= HALTZ_CART_SAVE_LEN - offset;
}

haltz_err_t save_store_read(const char *title, unsigned offset, uint8_t *buf, size_t n) {
    if (title == NULL || (buf == NULL && n > 0) || !in_range(offset, n)) {
        return HALTZ_ERR_BAD_VALUE;
    }
    if (!ready()) {
        return HALTZ_ERR_BUSY;
    }
    nvs_handle_t nvs;
    esp_err_t err = nvs_open("save", NVS_READONLY, &nvs);
    if (err == ESP_ERR_NVS_NOT_FOUND) { /* nothing saved yet by anyone */
        memset(buf, 0, n);
        return HALTZ_OK;
    }
    if (err != ESP_OK) {
        return HALTZ_ERR_BUSY;
    }
    char key[11];
    save_store_key(title, key);
    uint8_t area[HALTZ_CART_SAVE_LEN];
    haltz_err_t r = load(nvs, key, area);
    nvs_close(nvs);
    if (r == HALTZ_OK) {
        memcpy(buf, area + offset, n);
    }
    return r;
}

haltz_err_t save_store_write(const char *title, unsigned offset, const uint8_t *buf, size_t n) {
    if (title == NULL || (buf == NULL && n > 0) || !in_range(offset, n)) {
        return HALTZ_ERR_BAD_VALUE;
    }
    if (!ready()) {
        return HALTZ_ERR_BUSY;
    }
    nvs_handle_t nvs;
    if (nvs_open("save", NVS_READWRITE, &nvs) != ESP_OK) {
        return HALTZ_ERR_BUSY;
    }
    char key[11];
    save_store_key(title, key);
    uint8_t area[HALTZ_CART_SAVE_LEN];
    haltz_err_t r = load(nvs, key, area);
    if (r == HALTZ_OK) {
        memcpy(area + offset, buf, n);
        if (nvs_set_blob(nvs, key, area, sizeof area) != ESP_OK || nvs_commit(nvs) != ESP_OK) {
            r = HALTZ_ERR_BUSY;
        }
    }
    nvs_close(nvs);
    return r;
}
