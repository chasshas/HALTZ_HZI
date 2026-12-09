/*
 * hzsim: what the simulator's parts share.
 *
 * Threads: the main thread (window, keyboard, mouse, the panel at 60 Hz, the launcher), the
 * VM task (firmware/cpu-s3/src/vm_task.c, unchanged) and SDL's audio thread. The simulated
 * GPU (sim_gpu.c) and I/O board (sim_io.c) each keep their state under their own lock.
 */
#ifndef HZSIM_SIM_H
#define HZSIM_SIM_H

#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>

#include "haltz/gpu.h"
#include "haltz/io_msgs.h"
#include "haltz/leds_plus.h"
#include "haltz/linkrate.h"

/* ---- clock (shim.c) ---------------------------------------------------------------------- */

void sim_clock_init(void);
uint32_t sim_ms(void);
void sim_sleep_us(int64_t us);
/* pthread_cond_timedwait for ms milliseconds; false on timeout. */
bool sim_cond_wait_ms(pthread_cond_t *c, pthread_mutex_t *m, uint32_t ms);

/* ---- GPU (sim_gpu.c): implements firmware/cpu-s3/src/gpu.h's gpu_cmd, gpu_present, ... --- */

void sim_gpu_init(void);
/* The panel: called by the main thread once per display frame. If the picture changed since
 * the last call (a PRESENT, or the cursor blinked), renders it into fb (RGB565, 320 x 240) and
 * returns true. Marks every PRESENT so far as shown (what gpu_vsync waits for). */
bool sim_gpu_frame(uint16_t *fb, uint8_t *backlight);
uint32_t sim_gpu_presents(void);
/* The GPU module's 595 LEDs (haltz/leds_plus.h): ring bar (always empty here), activity. */
void sim_gpu_leds(uint8_t chips[HALTZ_LEDS_GPU_CHIPS]);

/* ---- I/O board (sim_io.c): implements io.h's io_cmd and io_get_input ------------------- */

void sim_io_init(void);
void sim_io_set_keys(const haltz_io_keys_t *keys);
void sim_io_set_stick(int16_t x, int16_t y, uint8_t buttons);
void sim_io_set_knob(uint8_t value);
/* The LED colour now (before gamma, like ledfx_eval). */
void sim_io_led(uint8_t rgb[3]);
/* Frequency each voice plays now (0 = silent or volume 0). */
void sim_io_voices(uint16_t hz[2]);
/* Sound: n mono samples at rate Hz, moving the sequencer forward by the same time. */
void sim_io_audio(int16_t *out, int n, int rate);
/* The I/O module's 595 LEDs (haltz/leds_plus.h). */
void sim_io_leds(uint8_t chips[HALTZ_LEDS_IO_CHIPS]);
/* Without an audio device: move the sequencer forward to now. */
void sim_io_tick(void);

/* ---- sim_bus.c: the HZI+ bus knob (haltz/linkrate.h) ---- */
enum { SIM_BUS_GPU, SIM_BUS_S3_IO, SIM_BUS_IO_S3, SIM_BUS_KBD, SIM_BUS_WIRES };
void sim_bus_set_knob(uint8_t knob);
uint8_t sim_bus_knob(void);
haltz_bus_rate_t sim_bus_rate(void);
/* Put a frame on a wire, not before not_before_ms: when it has arrived (ms, sim_ms clock).
 * At FAST: at once. */
uint32_t sim_bus_send(int wire, uint8_t type, const uint8_t *payload, size_t len,
                      uint32_t not_before_ms);
/* The wire's level now (1 idle), for the link bar LEDs. */
int sim_bus_level(int wire, uint32_t now_ms);
/* True on the main thread (the window, the launcher): it never waits for a wire. */
bool sim_on_main_thread(void);

/* ---- sim_save.c: save areas (save_store.h) ---- */
/* -s FILE: keep the save areas in FILE (read now, written after every SAVE_WRITE). */
int sim_save_open(const char *path);

/* ---- sim_panel.c: the HZI+ front panel (panel.h) ---- */
void sim_panel_set_cpu_knob(uint8_t knob);
void sim_panel_leds(uint16_t *pc, uint8_t *op); /* what the 24 LEDs show */
void sim_panel_step(void); /* one STEP press */
int sim_panel_run(void);   /* the RUN/HALT LED: panel_run_t */
/* The "waiting for the GPU" LED: the share of time since the last call that the VM waited, 0-255. */
uint8_t sim_panel_gpu_wait_glow(void);

/* ---- BOOT button (hzsim.c) --------------------------------------------------------------- */

extern volatile bool sim_boot_pressed;

#endif /* HZSIM_SIM_H */
