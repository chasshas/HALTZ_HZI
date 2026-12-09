/* PC tests for kbd_keys.c: the HZI+ matrix keyboard's key logic.
 * No framework: each CHECK prints on failure; exit code = fails. */
#include <stdio.h>
#include <string.h>

#include "haltz/io.h"
#include "haltz/kbd.h"
#include "kbd_keys.h"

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

/* Scan the same state until it is debounced. Returns whether the report changed. */
static bool settle(kbd_t *k, const kbd_raw_t *r) {
    bool changed = false;
    for (int i = 0; i < KBD_DEBOUNCE_SCANS + 1; i++) {
        changed |= kbd_scan(k, r);
    }
    return changed;
}

static kbd_raw_t keys(int n, const int (*rc)[2], uint8_t loose) {
    kbd_raw_t r = {{0}, loose};
    for (int i = 0; i < n; i++) {
        r.cols[rc[i][0]] |= (uint16_t)(1u << rc[i][1]);
    }
    return r;
}

static bool has(const haltz_io_keys_t *rep, uint8_t u) {
    for (int i = 0; i < rep->count; i++) {
        if (rep->usages[i] == u) {
            return true;
        }
    }
    return false;
}

static void test_keymap(void) {
    CHECK(kbd_usage(0, 0, false) == HALTZ_KEY_1 && kbd_usage(3, 1, false) == HALTZ_KEY_0);
    CHECK(kbd_usage(0, 3, false) == HALTZ_KEY_UP && kbd_usage(3, 3, false) == HALTZ_KEY_RIGHT);
    CHECK(kbd_usage(3, 0, false) == HALTZ_KEY_ESCAPE && kbd_usage(3, 2, false) == HALTZ_KEY_ENTER);
    CHECK(kbd_usage(0, 4, false) == HALTZ_KEY_A && kbd_usage(3, 7, false) == 0x13); /* P */
    CHECK(kbd_usage(0, 8, false) == 0x14 && kbd_usage(2, 9, false) == HALTZ_KEY_Z);
    CHECK(kbd_usage(2, 10, false) == HALTZ_KEY_BACKSPACE && kbd_usage(3, 11, false) == HALTZ_KEY_SLASH);
    CHECK(kbd_usage(0, 0, true) == HALTZ_KEY_F1 && kbd_usage(3, 1, true) == HALTZ_KEY_F10);
    CHECK(kbd_usage(2, 3, true) == HALTZ_KEY_HOME && kbd_usage(2, 10, true) == HALTZ_KEY_DELETE);
    CHECK(kbd_usage(0, 8, true) == 0x14); /* no Fn meaning: the base usage */
    CHECK(kbd_usage(4, 0, false) == 0 && kbd_usage(0, 12, false) == 0);
    /* All 26 letters once, every key has a usage. */
    int letters = 0;
    for (int r = 0; r < KBD_ROWS; r++) {
        for (int c = 0; c < KBD_COLS; c++) {
            uint8_t u = kbd_usage(r, c, false);
            CHECK(u != 0);
            letters += u >= HALTZ_KEY_A && u <= HALTZ_KEY_Z;
        }
    }
    CHECK(letters == 26);
}

static void test_debounce(void) {
    kbd_t k;
    kbd_init(&k);
    const int a[1][2] = {{0, 4}};
    kbd_raw_t ra = keys(1, a, 0), none = {{0}, 0};
    CHECK(!kbd_scan(&k, &ra));    /* one scan: not yet */
    CHECK(kbd_scan(&k, &ra));     /* the second: A down */
    CHECK(k.report.count == 1 && k.report.usages[0] == HALTZ_KEY_A);
    CHECK(!kbd_scan(&k, &ra));
    /* A bounce (one scan off) changes nothing. */
    CHECK(!kbd_scan(&k, &none) && !kbd_scan(&k, &ra) && !kbd_scan(&k, &ra));
    CHECK(k.report.count == 1);
    CHECK(settle(&k, &none) && k.report.count == 0);
}

static void test_ghosts(void) {
    /* Three corners of a rectangle close the fourth: rows 0 and 1 share columns 4 and 5. */
    kbd_raw_t g = {{0x0030, 0x0030, 0, 0}, 0};
    CHECK(kbd_ghosted(&g));
    kbd_raw_t ok = {{0x0030, 0x0010, 0, 0}, 0}; /* shares one column: fine */
    CHECK(!kbd_ghosted(&ok));
    kbd_raw_t ok2 = {{0x0FFF, 0, 0, 0}, 0}; /* one row, many keys: fine */
    CHECK(!kbd_ghosted(&ok2));
    kbd_t k;
    kbd_init(&k);
    const int two[2][2] = {{0, 4}, {0, 5}};
    kbd_raw_t r2 = keys(2, two, 0);
    settle(&k, &r2);
    CHECK(k.report.count == 2);
    CHECK(!kbd_scan(&k, &g) && !kbd_scan(&k, &g) && !kbd_scan(&k, &g));
    CHECK(k.report.count == 2 && k.ghosts == 3); /* the last good state stays */
    /* Shift and Ctrl are loose keys: with two matrix keys never ambiguous. */
    kbd_raw_t m = r2;
    m.loose = (1u << KBD_SHIFT) | (1u << KBD_CTRL);
    CHECK(settle(&k, &m));
    CHECK(k.report.modifiers == (HALTZ_IO_MOD_LSHIFT | HALTZ_IO_MOD_LCTRL) && k.report.count == 2);
}

static void test_loose_and_fn(void) {
    kbd_t k;
    kbd_init(&k);
    kbd_raw_t r = {{0}, (1u << KBD_HALT)};
    CHECK(settle(&k, &r) && has(&k.report, HALTZ_KEY_PAUSE));
    r.loose = (1u << KBD_MENU) | (1u << KBD_SPACE);
    CHECK(settle(&k, &r) && has(&k.report, HALTZ_KEY_MENU) && has(&k.report, HALTZ_KEY_SPACE));
    /* Fn held: digit 1 gives F1. */
    const int one[1][2] = {{0, 0}};
    kbd_raw_t f = keys(1, one, 1u << KBD_FN);
    CHECK(settle(&k, &f) && has(&k.report, HALTZ_KEY_F1) && k.report.modifiers == 0);
    kbd_raw_t none = {{0}, 0};
    settle(&k, &none);
    CHECK(k.report.count == 0);
}

static void test_sticky(void) {
    kbd_t k;
    kbd_init(&k);
    kbd_raw_t none = {{0}, 0}, shift = {{0}, 1u << KBD_SHIFT};
    const int a[1][2] = {{0, 4}}, b[1][2] = {{0, 5}};
    kbd_raw_t ra = keys(1, a, 0), rb = keys(1, b, 0);
    /* Tap Shift alone, then A: A comes with Shift; the next key B doesn't. */
    settle(&k, &shift);
    settle(&k, &none);
    CHECK(k.oneshot == (1u << KBD_SHIFT));
    CHECK(kbd_sticky_flags(&k) == HALTZ_KBD_STATUS_STICKY_SHIFT);
    CHECK(settle(&k, &ra) && k.report.modifiers == HALTZ_IO_MOD_LSHIFT && has(&k.report, HALTZ_KEY_A));
    settle(&k, &none);
    CHECK(settle(&k, &rb) && k.report.modifiers == 0 && has(&k.report, 0x05));
    settle(&k, &none);
    /* Shift held while A is pressed: a normal Shift, no one-shot afterwards. */
    kbd_raw_t sa = ra;
    sa.loose = 1u << KBD_SHIFT;
    settle(&k, &shift);
    settle(&k, &sa);
    CHECK(k.report.modifiers == HALTZ_IO_MOD_LSHIFT);
    settle(&k, &none);
    CHECK(k.oneshot == 0);
    CHECK(settle(&k, &rb) && k.report.modifiers == 0);
    settle(&k, &none);
    /* Two taps: cancelled. */
    settle(&k, &shift);
    settle(&k, &none);
    settle(&k, &shift);
    settle(&k, &none);
    CHECK(k.oneshot == 0);
    CHECK(kbd_sticky_flags(&k) == 0);
    /* Tap Fn, then 1: F1. Tap Ctrl and Fn, then 2: Ctrl+F2. */
    kbd_raw_t fn = {{0}, 1u << KBD_FN}, ctrl = {{0}, 1u << KBD_CTRL};
    const int one[1][2] = {{0, 0}}, two[1][2] = {{0, 1}};
    kbd_raw_t r1 = keys(1, one, 0), r2 = keys(1, two, 0);
    settle(&k, &fn);
    settle(&k, &none);
    CHECK(settle(&k, &r1) && has(&k.report, HALTZ_KEY_F1));
    settle(&k, &none);
    settle(&k, &ctrl);
    settle(&k, &none);
    settle(&k, &fn);
    settle(&k, &none);
    CHECK(settle(&k, &r2) && has(&k.report, 0x3B) && k.report.modifiers == HALTZ_IO_MOD_LCTRL);
    settle(&k, &none);
    CHECK(k.applied == 0 && k.report.count == 0 && k.report.modifiers == 0);
}

static void test_rollover(void) {
    kbd_t k;
    kbd_init(&k);
    kbd_raw_t row = {{0x0FFF, 0, 0, 0}, (1u << KBD_SPACE) | (1u << KBD_HALT)};
    settle(&k, &row);
    CHECK(k.report.count == HALTZ_IO_KEYS_MAX); /* 14 keys down: the first 10 go out */
    CHECK(has(&k.report, HALTZ_KEY_PAUSE)); /* HALT first, so it always gets through */
}

int main(void) {
    struct {
        const char *name;
        void (*fn)(void);
    } tests[] = {
        {"keymap", test_keymap},
        {"debounce", test_debounce},
        {"ghost check", test_ghosts},
        {"loose keys and the Fn layer", test_loose_and_fn},
        {"sticky Shift, Ctrl, Fn", test_sticky},
        {"more keys than a report holds", test_rollover},
    };
    for (size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
        int before = g_fails;
        tests[i].fn();
        printf("%s %s\n", g_fails == before ? "PASS" : "FAIL", tests[i].name);
    }
    printf("%d checks, %d failed\n", g_checks, g_fails);
    return g_fails;
}
