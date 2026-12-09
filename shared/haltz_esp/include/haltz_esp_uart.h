/*
 * HALTZ (ESP-IDF boards): a link UART whose bit rate the bus knob sets (HZI+,
 * haltz/linkrate.h). FAST and SLOW run on the UART hardware at the given baud; VISIBLE
 * (2-50 bit/s, below what the UART can do) runs the software UART of haltz/softlink.h from
 * an esp_timer at 4 ticks per bit, with the TX pin taken over as a plain GPIO.
 *
 * The caller installs the UART driver and sets its pins as before; then reads and writes go
 * through these functions so they work in every mode. One task reads and writes; the timer
 * runs in the esp_timer task.
 */
#ifndef HALTZ_ESP_UART_H
#define HALTZ_ESP_UART_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "driver/uart.h"
#include "esp_err.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "haltz/linkrate.h"
#include "haltz/softlink.h"

typedef struct {
    uart_port_t port;
    int tx_pin, rx_pin;
    haltz_link_rate_t rate; /* what runs now */
    haltz_suart_t *sw;      /* VISIBLE: the software UART (allocated once) */
    esp_timer_handle_t timer;
    portMUX_TYPE mux;
    volatile bool soft;
} haltz_esp_uart_t;

/* After uart_driver_install / uart_param_config / uart_set_pin: at FAST, fast_baud. */
esp_err_t haltz_esp_uart_init(haltz_esp_uart_t *u, uart_port_t port, int tx_pin, int rx_pin,
                              uint32_t fast_baud);

/* Switch to a rate (the caller has made sure what was sent at the old one is out:
 * haltz_esp_uart_tx_done). Bytes received at the old rate are dropped. */
esp_err_t haltz_esp_uart_apply(haltz_esp_uart_t *u, const haltz_link_rate_t *r);

/* A whole frame, or nothing (false: no room now). */
bool haltz_esp_uart_write(haltz_esp_uart_t *u, const uint8_t *p, size_t n);
/* Received bytes, without waiting. */
size_t haltz_esp_uart_read(haltz_esp_uart_t *u, uint8_t *p, size_t cap);
/* Received bytes, waiting up to wait for the first (hardware: like uart_read_bytes). */
size_t haltz_esp_uart_read_wait(haltz_esp_uart_t *u, uint8_t *p, size_t cap, TickType_t wait);
/* Wait until everything written is on the wire (false on timeout). */
bool haltz_esp_uart_tx_done(haltz_esp_uart_t *u, uint32_t timeout_ms);
/* Nothing waiting to go out (in VISIBLE: periodic messages wait for this). */
bool haltz_esp_uart_tx_idle(haltz_esp_uart_t *u);
/* The idle time after which a partial frame is given up: base_ms, or 3 byte times. */
uint32_t haltz_esp_uart_flush_ms(const haltz_esp_uart_t *u, uint32_t base_ms);

#endif /* HALTZ_ESP_UART_H */
