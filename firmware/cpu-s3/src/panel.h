/*
 * HALTZ CPU: the HZI+ front panel on the CPU module (docs/hziplus-v1.md section 5,
 * docs/wiring-plus-v1.md): CPU and bus speed knobs, 8 LEDs, the STEP button.
 *
 * Board: panel.c; it only touches the pins in the plus build (HALTZ_PLUS); otherwise the knobs
 * read full speed and the rest does nothing. hzsim: sim_panel.c.
 */
#ifndef HALTZ_CPU_PANEL_H
#define HALTZ_CPU_PANEL_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Pins, ADC and a sampling task on core 0 (every 10 ms). */
esp_err_t panel_start(void);

/* Smoothed knob positions, 0-255 (255 = full speed when there is no panel). Any task. */
uint8_t panel_cpu_knob(void);
uint8_t panel_bus_knob(void);

/* True once for every STEP press (debounced). Any task. */
bool panel_step_take(void);

/* The 8 LEDs, bit 0 = the first LED. Called from the VM task. */
void panel_leds(uint8_t bits);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_CPU_PANEL_H */
