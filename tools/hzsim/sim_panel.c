/*
 * hzsim: the HZI+ front panel (panel.h). F5 / F6 turn the CPU knob down / up, F7 is the STEP
 * button (also "S" typed in the terminal), -c N sets the CPU knob at start. The 24 LEDs (PC and
 * opcode) show on the status lines under the screen; the "waiting for the GPU" LED (GPIO7) next
 * to the RUN/HALT LED, as bright as the share of time the VM waited since the last look.
 */
#include "panel.h"
#include "sim.h"

static volatile uint8_t s_cpu_knob = 255;
static volatile uint32_t s_steps, s_steps_taken;
static volatile uint16_t s_pc;
static volatile uint8_t s_op;
static volatile panel_run_t s_run = PANEL_RUN_IDLE;

static pthread_mutex_t s_wait_lock = PTHREAD_MUTEX_INITIALIZER;
static int s_waiters;
static uint32_t s_wait_since, s_waited_ms, s_glow_since;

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

void panel_gpu_wait(bool waiting) {
    pthread_mutex_lock(&s_wait_lock);
    uint32_t now = sim_ms();
    if (waiting) {
        if (s_waiters++ == 0) {
            s_wait_since = now;
        }
    } else if (s_waiters > 0 && --s_waiters == 0) {
        s_waited_ms += now - s_wait_since;
    }
    pthread_mutex_unlock(&s_wait_lock);
}

uint8_t sim_panel_gpu_wait_glow(void) {
    pthread_mutex_lock(&s_wait_lock);
    uint32_t now = sim_ms();
    uint32_t waited = s_waited_ms;
    if (s_waiters > 0) {
        waited += now - s_wait_since;
        s_wait_since = now;
    }
    uint32_t span = now - s_glow_since;
    s_waited_ms = 0;
    s_glow_since = now;
    pthread_mutex_unlock(&s_wait_lock);
    if (span == 0) {
        return s_waiters > 0 ? 255 : 0;
    }
    return (uint8_t)(waited >= span ? 255 : waited * 255u / span);
}

void sim_panel_step(void) {
    s_steps++;
}
