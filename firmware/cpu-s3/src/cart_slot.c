#include "cart_slot.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "rc522.h"

static SemaphoreHandle_t s_lock;
static bool s_ready;

esp_err_t cart_slot_start(void) {
    if (s_lock == NULL) {
        s_lock = xSemaphoreCreateMutex();
        if (s_lock == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    esp_err_t err = rc522_start();
    s_ready = err == ESP_OK;
    xSemaphoreGive(s_lock);
    return err;
}

bool cart_slot_ready(void) {
    return s_ready;
}

uint8_t cart_slot_version(void) {
    return rc522_version();
}

#define SLOT_CALL(expr)                                                                        \
    do {                                                                                       \
        if (!s_ready) {                                                                        \
            return HALTZ_ERR_BUSY;                                                             \
        }                                                                                      \
        xSemaphoreTake(s_lock, portMAX_DELAY);                                                 \
        haltz_err_t err_ = (expr);                                                             \
        xSemaphoreGive(s_lock);                                                                \
        return err_;                                                                           \
    } while (0)

haltz_err_t cart_slot_read(cart_t *out) {
    SLOT_CALL(cart_read(rc522_link(), cart_default_key, out));
}

haltz_err_t cart_slot_save_read(const mifare_card_t *card, unsigned offset, uint8_t *buf,
                                size_t n) {
    SLOT_CALL(cart_save_read(rc522_link(), cart_default_key, card, offset, buf, n));
}

haltz_err_t cart_slot_save_write(const mifare_card_t *card, unsigned offset, const uint8_t *buf,
                                 size_t n) {
    SLOT_CALL(cart_save_write(rc522_link(), cart_default_key, card, offset, buf, n));
}

haltz_err_t cart_slot_present(const mifare_card_t *card) {
    SLOT_CALL(cart_present(rc522_link(), card));
}

haltz_err_t cart_slot_burn(const uint8_t *image, size_t len, mifare_card_t *card) {
    SLOT_CALL(cart_write_image(rc522_link(), cart_default_key, image, len, card));
}
