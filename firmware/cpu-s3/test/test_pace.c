/* PC tests for vm_pace.c: the CPU knob's pacing of the VM (HZI+).
 * No framework: each CHECK prints on failure; exit code = fails. */
#include <stdio.h>
#include <string.h>

#include "vm_pace.h"

static int g_checks;
static int g_fails;

#define CHECK(cond)                                                                            \
    do {                                                                                       \
        g_checks++;                                                                            \
        if (!(cond)) {                                                                         \
            g_fails++;                                                                         \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                           \
        }                                                                                      \
    } while (0)

static void test_knob(void) {
    CHECK(vm_pace_ips(0) == 0 && vm_pace_ips(7) == 0);
    CHECK(vm_pace_ips(8) == VM_PACE_MIN_IPS);
    CHECK(vm_pace_ips(247) == VM_PACE_MAX_IPS);
    CHECK(vm_pace_ips(248) == VM_PACE_FULL && vm_pace_ips(255) == VM_PACE_FULL);
    uint32_t prev = 0;
    for (int k = 8; k < 248; k++) {
        CHECK(vm_pace_ips((uint8_t)k) >= prev);
        prev = vm_pace_ips((uint8_t)k);
    }
}

/* Simulate the VM task: every tick ask, run what it gives, count over a time span. */
static uint64_t run_for(uint32_t ips, int64_t span_us, int64_t tick_us, uint32_t slice) {
    vm_pace_t p;
    vm_pace_reset(&p);
    uint64_t ran = 0;
    for (int64_t t = 1000; t <= 1000 + span_us; t += tick_us) {
        uint32_t wait = 0;
        uint32_t n = vm_pace_take(&p, ips, t, slice, &wait);
        CHECK(n <= slice);
        CHECK(n > 0 || wait > 0);
        ran += n;
    }
    return ran;
}

static void test_rates(void) {
    /* 10 s at 1 ms ticks: within one instruction (the first tick only starts the clock). */
    const uint32_t rates[] = {1, 7, 84, 1000, 50000, 100000};
    for (size_t i = 0; i < sizeof rates / sizeof rates[0]; i++) {
        uint64_t want = (uint64_t)rates[i] * 10u;
        uint64_t got = run_for(rates[i], 10000000, 1000, 1000);
        CHECK(got + 1 >= want && got <= want);
    }
    /* Coarse ticks (10 ms) give the same totals. */
    CHECK(run_for(84, 10000000, 10000, 1000) + 1 >= 840);
}

static void test_wait_and_cap(void) {
    vm_pace_t p;
    vm_pace_reset(&p);
    uint32_t wait = 0;
    CHECK(vm_pace_take(&p, 4, 1000, 1000, &wait) == 0 && wait == 250000); /* 4/s: 250 ms */
    CHECK(vm_pace_take(&p, 4, 101000, 1000, &wait) == 0 && wait == 150000);
    CHECK(vm_pace_take(&p, 4, 251000, 1000, &wait) == 1);
    /* A long gap (the monitor) earns at most one slice. */
    CHECK(vm_pace_take(&p, 100000, 60000000, 1000, &wait) == 1000);
    CHECK(vm_pace_take(&p, 100000, 60000001, 1000, &wait) == 0);
    /* Paused: nothing, look again in 10 ms; full: a whole slice, always. */
    CHECK(vm_pace_take(&p, 0, 61000000, 1000, &wait) == 0 && wait == 10000);
    CHECK(vm_pace_take(&p, VM_PACE_FULL, 61000001, 1000, &wait) == 1000 && wait == 0);
    CHECK(vm_pace_take(&p, VM_PACE_FULL, 61000001, 1000, NULL) == 1000);
}

int main(void) {
    struct {
        const char *name;
        void (*fn)(void);
    } tests[] = {
        {"knob to instructions per second", test_knob},
        {"rates over 10 s", test_rates},
        {"waits, the burst cap, paused and full speed", test_wait_and_cap},
    };
    for (size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
        int before = g_fails;
        tests[i].fn();
        printf("%s %s\n", g_fails == before ? "PASS" : "FAIL", tests[i].name);
    }
    printf("%d checks, %d failed\n", g_checks, g_fails);
    return g_fails;
}
