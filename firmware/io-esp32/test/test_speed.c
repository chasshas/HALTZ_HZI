/* PC tests for io_speed.c: the I/O knob of HZI+.
 * No framework: each CHECK prints on failure; exit code = fails. */
#include <stdio.h>

#include "io_speed.h"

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
    io_speed_t s;
    io_speed_set(&s, 255);
    CHECK(s.percent == 100 && s.sample_ms == 10 && s.tempo_div == 1 && s.interval_ms == 0);
    io_speed_set(&s, 0);
    CHECK(s.percent == 2 && s.sample_ms == 500 && s.tempo_div == 10 && s.interval_ms == 500);
    io_speed_set(&s, 247);
    CHECK(s.percent == 100 && s.sample_ms == 10 && s.tempo_div == 1 && s.interval_ms == 10);
    uint16_t prev = 0xFFFF;
    for (int k = 0; k < 256; k++) {
        io_speed_set(&s, (uint8_t)k);
        CHECK(s.sample_ms <= prev && s.sample_ms >= 10 && s.sample_ms <= 500);
        CHECK(s.tempo_div >= 1 && s.tempo_div <= 10);
        prev = s.sample_ms;
    }
}

static void test_clock(void) {
    io_slow_clock_t c = {0};
    uint32_t total = 0;
    for (int i = 0; i < 1000; i++) {
        total += io_slow_clock_advance(&c, 1, 10);
    }
    CHECK(total == 100 && c.now == 100);
    CHECK(io_slow_clock_advance(&c, 7, 3) == 2 && c.rest == 1);
    CHECK(io_slow_clock_advance(&c, 2, 3) == 1 && c.rest == 0);
    CHECK(io_slow_clock_advance(&c, 5, 1) == 5 && c.now == 108);
}

int main(void) {
    struct {
        const char *name;
        void (*fn)(void);
    } tests[] = {
        {"knob to sample time and tempo", test_knob},
        {"slowed clock", test_clock},
    };
    for (size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
        int before = g_fails;
        tests[i].fn();
        printf("%s %s\n", g_fails == before ? "PASS" : "FAIL", tests[i].name);
    }
    printf("%d checks, %d failed\n", g_checks, g_fails);
    return g_fails;
}
