/*
 * HALTZ CPU: the CPU knob's pacing of the VM (HZI+, docs/hziplus-v1.md section 5). Portable
 * (no ESP-IDF), so the PC tests and hzsim run it.
 *
 * Knob 0-7: paused (the STEP button runs one instruction), 8-247: 1 to 100 000 instructions
 * per second on haltz_knob_curve(), 248-255: full speed.
 */
#ifndef HALTZ_CPU_VM_PACE_H
#define HALTZ_CPU_VM_PACE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VM_PACE_FULL    UINT32_MAX
#define VM_PACE_MIN_IPS 1u
#define VM_PACE_MAX_IPS 100000u

typedef struct {
    int64_t last_us;
    uint64_t credit; /* instructions x 1 000 000 earned and not run yet */
} vm_pace_t;

/* Instructions per second for a knob value: 0 = paused, VM_PACE_FULL = no limit. */
uint32_t vm_pace_ips(uint8_t knob);

/* Forget earned time (a program starts, or resumes from the monitor). */
void vm_pace_reset(vm_pace_t *p);

/* How many instructions may run now (0..max). With 0, *wait_us says when the next one is
 * due (10 ms while paused). Full speed always gives max. */
uint32_t vm_pace_take(vm_pace_t *p, uint32_t ips, int64_t now_us, uint32_t max, uint32_t *wait_us);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_CPU_VM_PACE_H */
