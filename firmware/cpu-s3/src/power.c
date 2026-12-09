/*
 * HALTZ CPU: the soft power button (power.h).
 */
#include "power.h"

#include <stdbool.h>
#include <stdio.h>

#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "board_pins.h"
#include "gpu.h"
#include "haltz/gpu.h"
#include "haltz/io.h"
#include "io.h"
#include "panel.h"
#include "plus_config.h"
#include "vm_task.h"

#define POLL_MS         10
#define DEBOUNCE_POLLS  3     /* 30 ms */
#define FORCED_MS       4000  /* HZI: held this long, off without the goodbye */
#define PLUS_HOLD_MS    2000  /* HZI+: held this long, off (gracefully) */
#define END_WAIT_MS     1000  /* the running program gets this long to end */

void power_boot(void) {
    /* After a wake-up the reset lines are still held low by the pin hold, and GPIO16 is still
     * an RTC pin: give them back before the drivers set them up. */
    gpio_deep_sleep_hold_dis();
    gpio_hold_dis(PIN_GPU_PICO_RUN);
    gpio_hold_dis(PIN_IO_EN);
    rtc_gpio_deinit(PIN_POWER_BUTTON);
    if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT0) {
        printf("power: woken by the power button\n");
    }
}

static void goodbye(void) {
    if (vm_active()) {
        vm_end();
        for (int i = 0; i < END_WAIT_MS / POLL_MS && vm_active(); i++) {
            vTaskDelay(pdMS_TO_TICKS(POLL_MS));
        }
    }
    gpu_init_picture();
    gpu_text_print(15, 14, HALTZ_COLOR_WHITE, HALTZ_COLOR_BACKDROP, "Goodbye.");
    gpu_present();
    gpu_vsync(300);
    io_stop(HALTZ_IO_VOICES_ALL);
    io_sfx(HALTZ_IO_SFX_POWER_DOWN, HALTZ_IO_VOICE_A);
    io_led(HALTZ_IO_LED_SOLID, 0, 0, 0, 0, 0); /* dark */
    vTaskDelay(pdMS_TO_TICKS(700)); /* the sound plays out */
}

static void off(bool graceful) {
    printf("power: %s\n", graceful ? "shutting down" : "forced off");
    if (graceful) {
        goodbye();
    }
    panel_run_led(PANEL_RUN_OFF);
    /* the other boards stay in reset while the S3 sleeps (open drain, held low) */
    gpio_set_level(PIN_GPU_PICO_RUN, 0);
    gpio_set_level(PIN_IO_EN, 0);
    gpio_hold_en(PIN_GPU_PICO_RUN);
    gpio_hold_en(PIN_IO_EN);
    gpio_deep_sleep_hold_en();
    rtc_gpio_init(PIN_POWER_BUTTON);
    rtc_gpio_set_direction(PIN_POWER_BUTTON, RTC_GPIO_MODE_INPUT_ONLY);
    rtc_gpio_pullup_en(PIN_POWER_BUTTON);
    rtc_gpio_pulldown_dis(PIN_POWER_BUTTON);
    esp_sleep_enable_ext0_wakeup(PIN_POWER_BUTTON, 0);
    printf("power: standby. Press the power button to start again.\n");
    vTaskDelay(pdMS_TO_TICKS(50)); /* the console gets the line out */
    esp_deep_sleep_start();
}

static void power_task(void *arg) {
    (void)arg;
    int last = gpio_get_level(PIN_POWER_BUTTON), stable = 1, same = 0;
    bool armed = false; /* the wake-up press (or a held button at boot) must be released */
    int64_t down_since = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
        int level = gpio_get_level(PIN_POWER_BUTTON);
        same = level == last ? same + 1 : 0;
        last = level;
        if (same < DEBOUNCE_POLLS) {
            continue;
        }
        int64_t now = esp_timer_get_time() / 1000;
        if (level != stable) {
            stable = level;
            if (level == 0) {
                down_since = now;
            } else if (armed && !HALTZ_PLUS && now - down_since < FORCED_MS) {
                off(true); /* HZI: a short press */
            }
            if (level == 1) {
                armed = true;
            }
        }
        if (!armed || stable != 0) {
            continue;
        }
        if (HALTZ_PLUS && now - down_since >= PLUS_HOLD_MS) {
            off(true);
        } else if (!HALTZ_PLUS && now - down_since >= FORCED_MS) {
            off(false);
        }
    }
}

esp_err_t power_start(void) {
    gpio_config_t in = {.pin_bit_mask = 1ull << PIN_POWER_BUTTON,
                        .mode = GPIO_MODE_INPUT,
                        .pull_up_en = GPIO_PULLUP_ENABLE};
    esp_err_t err = gpio_config(&in);
    if (err != ESP_OK) {
        return err;
    }
    if (xTaskCreatePinnedToCore(power_task, "power", 3072, NULL, 4, NULL, 0) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    printf("power: button on GPIO%d (%s)\n", PIN_POWER_BUTTON,
           HALTZ_PLUS ? "hold 2 s: off" : "press: off, hold 4 s: forced off");
    return ESP_OK;
}
