/* PC tests for gpu_speed.c: the GPU knob of HZI+ (frame-rate cap, announce before slowing).
 * No framework: each CHECK prints on failure; exit code = fails. */
#include <stdio.h>

#include "gpu_speed.h"
#include "haltz/msgs.h"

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

static void test_curve(void) {
    CHECK(gpu_speed_interval_for(255) == 0 && gpu_speed_interval_for(248) == 0);
    CHECK(gpu_speed_interval_for(0) == 2000 && gpu_speed_interval_for(8) == 2000);
    CHECK(gpu_speed_interval_for(247) == 17);
    uint16_t prev = 0xFFFF;
    for (int k = 0; k < 248; k++) {
        uint16_t t = gpu_speed_interval_for((uint8_t)k);
        CHECK(t > 0 && t <= prev);
        prev = t;
    }
}

static void test_boot(void) {
    gpu_speed_t s;
    gpu_speed_init(&s);
    CHECK(gpu_speed_present_due(&s, 0));
    CHECK(!gpu_speed_knob(&s, 255, 0)); /* unchanged */
    /* Before any PRESENT the S3 doesn't know us: a slow knob applies at once. */
    CHECK(gpu_speed_knob(&s, 0, 5));
    CHECK(s.interval_ms == 2000 && !s.pending && gpu_speed_msg(&s).interval_ms == 2000);
    CHECK(gpu_speed_present_due(&s, 10)); /* the first PRESENT is never held */
    gpu_speed_presented(&s, 10);
    CHECK(!gpu_speed_present_due(&s, 2009) && gpu_speed_present_due(&s, 2010));
}

static void test_announce(void) {
    gpu_speed_t s;
    gpu_speed_init(&s);
    gpu_speed_presented(&s, 1000);
    CHECK(gpu_speed_present_due(&s, 1001)); /* full speed: never held */
    /* Slower: SPEED says so at once, the hold starts HALTZ_SPEED_NOTICE_MS later. */
    CHECK(gpu_speed_knob(&s, 8, 2000));
    haltz_speed_t m = gpu_speed_msg(&s);
    CHECK(m.knob == 8 && m.interval_ms == 2000 && s.interval_ms == 0 && s.pending);
    gpu_speed_tick(&s, 2000 + HALTZ_SPEED_NOTICE_MS - 1);
    CHECK(s.interval_ms == 0 && gpu_speed_present_due(&s, 2599));
    gpu_speed_presented(&s, 2599);
    gpu_speed_tick(&s, 2000 + HALTZ_SPEED_NOTICE_MS);
    CHECK(s.interval_ms == 2000 && !s.pending);
    CHECK(!gpu_speed_present_due(&s, 2600) && gpu_speed_present_due(&s, 4599));
    /* Faster: at once, and it shortens the hold that already started. */
    CHECK(gpu_speed_knob(&s, 247, 3000));
    CHECK(s.interval_ms == 17 && gpu_speed_present_due(&s, 3000));
    /* Back to full speed while a slow-down waits: cancelled. */
    gpu_speed_presented(&s, 3000);
    CHECK(gpu_speed_knob(&s, 100, 3100) && s.pending);
    CHECK(gpu_speed_knob(&s, 255, 3200) && !s.pending && s.interval_ms == 0);
    gpu_speed_tick(&s, 9999);
    CHECK(s.interval_ms == 0 && gpu_speed_msg(&s).interval_ms == 0);
    /* Wrap-around of the millisecond clock. */
    gpu_speed_knob(&s, 0, 0xFFFFFF00u);
    gpu_speed_tick(&s, 0xFFFFFF00u + HALTZ_SPEED_NOTICE_MS);
    gpu_speed_presented(&s, 0xFFFFFF00u + HALTZ_SPEED_NOTICE_MS);
    CHECK(!gpu_speed_present_due(&s, 0x0927) && gpu_speed_present_due(&s, 0x0928)); /* 0x158 + 2000 */
}

int main(void) {
    struct {
        const char *name;
        void (*fn)(void);
    } tests[] = {
        {"knob to frame interval", test_curve},
        {"at boot", test_boot},
        {"slow-down announced, speed-up at once", test_announce},
    };
    for (size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
        int before = g_fails;
        tests[i].fn();
        printf("%s %s\n", g_fails == before ? "PASS" : "FAIL", tests[i].name);
    }
    printf("%d checks, %d failed\n", g_checks, g_fails);
    return g_fails;
}
