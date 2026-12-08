/*
 * HALTZ CPU: VM pacing (vm_pace.h).
 */
#include "vm_pace.h"

#include <stddef.h>

#include "haltz/speed.h"

#define PAUSED_WAIT_US 10000u

uint32_t vm_pace_ips(uint8_t knob) {
    if (haltz_knob_bottom(knob)) {
        return 0;
    }
    if (haltz_knob_full(knob)) {
        return VM_PACE_FULL;
    }
    return haltz_knob_curve(knob, VM_PACE_MIN_IPS, VM_PACE_MAX_IPS);
}

void vm_pace_reset(vm_pace_t *p) {
    p->last_us = 0;
    p->credit = 0;
}

uint32_t vm_pace_take(vm_pace_t *p, uint32_t ips, int64_t now_us, uint32_t max, uint32_t *wait_us) {
    uint32_t wait = 0;
    uint32_t n;
    if (ips == VM_PACE_FULL) {
        vm_pace_reset(p);
        n = max;
    } else if (ips == 0) {
        vm_pace_reset(p);
        n = 0;
        wait = PAUSED_WAIT_US;
    } else {
        if (p->last_us != 0 && now_us > p->last_us) {
            p->credit += (uint64_t)(now_us - p->last_us) * ips;
        }
        p->last_us = now_us;
        /* At most one slice in hand: a long pause (the monitor, a slow system call) must not
         * turn into a burst. */
        uint64_t cap = (uint64_t)max * 1000000u;
        if (p->credit > cap) {
            p->credit = cap;
        }
        n = (uint32_t)(p->credit / 1000000u);
        p->credit -= (uint64_t)n * 1000000u;
        if (n == 0) {
            uint64_t need = 1000000u - p->credit;
            wait = (uint32_t)((need + ips - 1) / ips);
        }
    }
    if (wait_us != NULL) {
        *wait_us = wait;
    }
    return n;
}
