/*
 * HALTZ CPU: the HZI+ front panel on the CPU module (docs/hziplus-v1.md section 5,
 * docs/wiring-plus-v1.md): CPU and bus speed knobs, 24 LEDs (PC and opcode, three 74HC595s),
 * the STEP button.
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

/* The RUN/HALT LED (the S3 board's RGB LED, HZI+): what the VM does. */
typedef enum { PANEL_RUN_IDLE, PANEL_RUN_RUNNING, PANEL_RUN_HALTED, PANEL_RUN_OFF } panel_run_t;
void panel_run_led(panel_run_t state);

/* The LEDs: the VM's program counter (16) and the opcode at it (8), haltz/leds_plus.h.
 * Shifts out only when something changed. Called from the VM task. */
void panel_show(uint16_t pc, uint8_t op);

/* The "waiting for the GPU" LED (GPIO7, HZI+): true when a task starts waiting for the GPU,
 * false when it stops. Counted, so several waiters may overlap; lit while any is waiting. Its
 * glow shows how much of the time the CPU spends waiting (more as the GPU knob goes down).
 * Any task; cheap (one pin write). */
void panel_gpu_wait(bool waiting);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_CPU_PANEL_H */
