/*
 * hzsim: the HZI+ front panel (panel.h). F5 / F6 turn the CPU knob down / up, F7 is the STEP
 * button (also "S" typed in the terminal), -c N sets the CPU knob at start. The 24 LEDs (PC and
 * opcode) show on the status lines under the screen.
 */
#include "panel.h"
#include "sim.h"

static volatile uint8_t s_cpu_knob = 255;
static volatile uint32_t s_steps, s_steps_taken;
static volatile uint16_t s_pc;
static volatile uint8_t s_op;
static volatile panel_run_t s_run = PANEL_RUN_IDLE;

esp_err_t panel_start(void) {
    return ESP_OK;
}

uint8_t panel_cpu_knob(void) {
    return s_cpu_knob;
}

uint8_t panel_bus_knob(void) {
    return sim_bus_knob(); /* sim_bus.c */
}

bool panel_step_take(void) {
    if (s_steps != s_steps_taken) {
        s_steps_taken++;
        return true;
    }
    return false;
}

void panel_show(uint16_t pc, uint8_t op) {
    s_pc = pc;
    s_op = op;
}

void sim_panel_set_cpu_knob(uint8_t knob) {
    s_cpu_knob = knob;
}

void sim_panel_leds(uint16_t *pc, uint8_t *op) {
    *pc = s_pc;
    *op = s_op;
}

void panel_run_led(panel_run_t state) {
    s_run = state;
}

int sim_panel_run(void) {
    return (int)s_run;
}

void sim_panel_step(void) {
    s_steps++;
}
