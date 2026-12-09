/*
 * HALTZ (ESP-IDF boards): a link UART at the bus knob's rate (haltz_esp_uart.h).
 */
#include "haltz_esp_uart.h"

#include <stdio.h>
#include <stdlib.h>

#include "driver/gpio.h"
#include "esp_rom_gpio.h"
#include "freertos/task.h"
#include "soc/gpio_sig_map.h"

static void tick(void *arg) {
    haltz_esp_uart_t *u = arg;
    int in = gpio_get_level(u->rx_pin);
    portENTER_CRITICAL(&u->mux);
    int out = haltz_suart_tick(u->sw, in);
    portEXIT_CRITICAL(&u->mux);
    gpio_set_level(u->tx_pin, out);
}

esp_err_t haltz_esp_uart_init(haltz_esp_uart_t *u, uart_port_t port, int tx_pin, int rx_pin,
                              uint32_t fast_baud) {
    u->port = port;
    u->tx_pin = tx_pin;
    u->rx_pin = rx_pin;
    u->rate.mode = HALTZ_LINK_FAST;
    u->rate.bits_per_s = fast_baud;
    u->sw = NULL;
    u->timer = NULL;
    portMUX_INITIALIZE(&u->mux);
    u->soft = false;
    return ESP_OK;
}

static void soft_stop(haltz_esp_uart_t *u) {
    if (!u->soft) {
        return;
    }
    esp_timer_stop(u->timer);
    u->soft = false;
    /* the UART takes its TX pin back */
    uart_set_pin(u->port, u->tx_pin, u->rx_pin, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    uart_flush_input(u->port);
    uart_enable_rx_intr(u->port);
}

esp_err_t haltz_esp_uart_apply(haltz_esp_uart_t *u, const haltz_link_rate_t *r) {
    if (r->bits_per_s == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (r->mode != HALTZ_LINK_VISIBLE) {
        soft_stop(u);
        esp_err_t err = uart_set_baudrate(u->port, r->bits_per_s);
        uart_flush_input(u->port);
        if (err == ESP_OK) {
            u->rate = *r;
        }
        return err;
    }
    if (u->sw == NULL) {
        u->sw = malloc(sizeof *u->sw);
        if (u->sw == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }
    if (u->timer == NULL) {
        esp_timer_create_args_t a = {.callback = tick, .arg = u, .name = "soft_uart"};
        esp_err_t err = esp_timer_create(&a, &u->timer);
        if (err != ESP_OK) {
            return err;
        }
    }
    if (u->soft) {
        esp_timer_stop(u->timer);
    } else {
        /* the UART lets go of TX; its receiver is switched off (it would read garbage) */
        uart_disable_rx_intr(u->port);
        gpio_set_level(u->tx_pin, 1);
        gpio_set_direction(u->tx_pin, GPIO_MODE_OUTPUT);
        esp_rom_gpio_connect_out_signal(u->tx_pin, SIG_GPIO_OUT_IDX, false, false);
    }
    portENTER_CRITICAL(&u->mux);
    haltz_suart_init(u->sw);
    portEXIT_CRITICAL(&u->mux);
    u->rate = *r;
    u->soft = true;
    uint64_t period = 1000000ull / ((uint64_t)r->bits_per_s * HALTZ_SUART_OVERSAMPLE);
    return esp_timer_start_periodic(u->timer, period > 0 ? period : 1);
}

bool haltz_esp_uart_write(haltz_esp_uart_t *u, const uint8_t *p, size_t n) {
    if (!u->soft) {
        return uart_write_bytes(u->port, p, n) == (int)n; /* one piece: no gap inside */
    }
    bool ok = false;
    portENTER_CRITICAL(&u->mux);
    if (haltz_suart_tx_free(u->sw) >= n) {
        haltz_suart_write(u->sw, p, n);
        ok = true;
    }
    portEXIT_CRITICAL(&u->mux);
    return ok;
}

size_t haltz_esp_uart_read(haltz_esp_uart_t *u, uint8_t *p, size_t cap) {
    if (!u->soft) {
        size_t avail = 0;
        uart_get_buffered_data_len(u->port, &avail);
        if (avail == 0) {
            return 0;
        }
        int n = uart_read_bytes(u->port, p, avail < cap ? avail : cap, 0);
        return n > 0 ? (size_t)n : 0;
    }
    portENTER_CRITICAL(&u->mux);
    size_t n = haltz_suart_read(u->sw, p, cap);
    portEXIT_CRITICAL(&u->mux);
    return n;
}

size_t haltz_esp_uart_read_wait(haltz_esp_uart_t *u, uint8_t *p, size_t cap, TickType_t wait) {
    if (!u->soft) {
        int n = uart_read_bytes(u->port, p, cap, wait);
        return n > 0 ? (size_t)n : 0;
    }
    size_t n = haltz_esp_uart_read(u, p, cap);
    if (n == 0) {
        vTaskDelay(wait > 0 ? wait : 1);
        n = haltz_esp_uart_read(u, p, cap);
    }
    return n;
}

bool haltz_esp_uart_tx_idle(haltz_esp_uart_t *u) {
    if (!u->soft) {
        return uart_wait_tx_done(u->port, 0) == ESP_OK;
    }
    portENTER_CRITICAL(&u->mux);
    bool idle = haltz_suart_tx_idle(u->sw);
    portEXIT_CRITICAL(&u->mux);
    return idle;
}

bool haltz_esp_uart_tx_done(haltz_esp_uart_t *u, uint32_t timeout_ms) {
    if (!u->soft) {
        return uart_wait_tx_done(u->port, pdMS_TO_TICKS(timeout_ms)) == ESP_OK;
    }
    TickType_t t0 = xTaskGetTickCount();
    while (!haltz_esp_uart_tx_idle(u)) {
        if (xTaskGetTickCount() - t0 > pdMS_TO_TICKS(timeout_ms)) {
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return true;
}

uint32_t haltz_esp_uart_flush_ms(const haltz_esp_uart_t *u, uint32_t base_ms) {
    uint32_t three = haltz_link_send_ms(u->rate.bits_per_s, 3, false);
    return three > base_ms ? three : base_ms;
}
