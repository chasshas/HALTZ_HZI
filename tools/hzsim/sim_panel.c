/*
 * hzsim: the HZI+ front panel (panel.h). F5 / F6 turn the CPU knob down / up, F7 is the STEP
 * button (also "S" typed in the terminal), -c N sets the CPU knob at start. The 8 LEDs show
 * on the status line under the screen.
 */
#include "panel.h"
#include "sim.h"

static volatile uint8_t s_cpu_knob = 255;
static volatile uint32_t s_steps, s_steps_taken;
static volatile uint8_t s_leds;

esp_err_t panel_start(void) {
    return ESP_OK;
}

uint8_t panel_cpu_knob(void) {
    return s_cpu_knob;
}

uint8_t panel_bus_knob(void) {
    return 255;
}

bool panel_step_take(void) {
    if (s_steps != s_steps_taken) {
        s_steps_taken++;
        return true;
    }
    return false;
}

void panel_leds(uint8_t bits) {
    s_leds = bits;
}

void sim_panel_set_cpu_knob(uint8_t knob) {
    s_cpu_knob = knob;
}

uint8_t sim_panel_leds(void) {
    return s_leds;
}

void sim_panel_step(void) {
    s_steps++;
}
