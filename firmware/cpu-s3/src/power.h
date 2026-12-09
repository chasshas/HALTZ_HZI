/*
 * HALTZ CPU: the soft power button on GPIO16 (architecture-v1 "Power", wiring-v1 stage 1).
 * "Off" is standby: the S3 in deep sleep, holding the Pico (RUN) and the I/O ESP32 (EN) in
 * reset with pin hold; a press wakes it (ext0 on GPIO16 LOW) and it boots as usual.
 *
 *   HZI (original)  short press: graceful shutdown (the program ends, "Goodbye", the power-down
 *                   sound, LED off, boards into reset, sleep); hold 4 s: forced off at once.
 *   HZI+            only a 2 s hold turns it off (visitors press buttons), gracefully.
 * The press that woke the S3 doesn't count: the task waits for the release first.
 */
#ifndef HALTZ_CPU_POWER_H
#define HALTZ_CPU_POWER_H

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* First thing at boot, before the GPU and I/O drivers: lets go of the held reset lines. */
void power_boot(void);

/* The button task (core 0, every 10 ms). Call after gpu_start / io_start / vm_start. */
esp_err_t power_start(void);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_CPU_POWER_H */
