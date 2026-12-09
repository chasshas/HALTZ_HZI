/*
 * HALTZ keyboard (HZI+): debounce, ghost check, keymap, sticky modifiers (kbd_keys.h).
 *
 * Keymap. The layout follows what is printed on the pads; if a pad turns out wired the other
 * way round, change the tables here only.
 *   Membrane pad (printed 1 2 3 A / 4 5 6 B / 7 8 9 C / * 0 # D):
 *     digits where printed; A B C D = Up Down Left Right; * = Esc; # = Enter.
 *     Fn: digits = F1..F10, arrows = PgUp PgDn Home End, * = `, # = =.
 *   Tact pad 1: A B C D / E F G H / I J K L / M N O P.
 *     Fn: A ; B ' C [ D ] E \ F = G `.
 *   Tact pad 2: Q R S T / U V W X / Y Z Backspace Tab / . , - /.
 *     Fn: Backspace = Delete, Tab = Insert.
 *   Loose keys: Shift, Ctrl (modifiers), Fn (layer), Space, MENU (HID Application 0x65,
 *   back to the launcher), HALT (HID Pause 0x48, halts the program).
 */
#include "kbd_keys.h"

#include <string.h>

#include "haltz/io.h"
#include "haltz/kbd.h"

static const uint8_t k_base[KBD_ROWS][KBD_COLS] = {
    {0x1E, 0x1F, 0x20, HALTZ_KEY_UP, 0x04, 0x05, 0x06, 0x07, 0x14, 0x15, 0x16, 0x17},
    {0x21, 0x22, 0x23, HALTZ_KEY_DOWN, 0x08, 0x09, 0x0A, 0x0B, 0x18, 0x19, 0x1A, 0x1B},
    {0x24, 0x25, 0x26, HALTZ_KEY_LEFT, 0x0C, 0x0D, 0x0E, 0x0F, 0x1C, 0x1D, HALTZ_KEY_BACKSPACE,
     HALTZ_KEY_TAB},
    {HALTZ_KEY_ESCAPE, HALTZ_KEY_0, HALTZ_KEY_ENTER, HALTZ_KEY_RIGHT, 0x10, 0x11, 0x12, 0x13,
     HALTZ_KEY_PERIOD, HALTZ_KEY_COMMA, HALTZ_KEY_MINUS, HALTZ_KEY_SLASH},
};

/* 0 = the base layer's usage */
static const uint8_t k_fn[KBD_ROWS][KBD_COLS] = {
    {0x3A, 0x3B, 0x3C, HALTZ_KEY_PAGE_UP, HALTZ_KEY_SEMICOLON, HALTZ_KEY_QUOTE,
     HALTZ_KEY_LEFT_BRACKET, HALTZ_KEY_RIGHT_BRACKET, 0, 0, 0, 0},
    {0x3D, 0x3E, 0x3F, HALTZ_KEY_PAGE_DOWN, HALTZ_KEY_BACKSLASH, HALTZ_KEY_EQUAL,
     HALTZ_KEY_GRAVE, 0, 0, 0, 0, 0},
    {0x40, 0x41, 0x42, HALTZ_KEY_HOME, 0, 0, 0, 0, 0, 0, HALTZ_KEY_DELETE, HALTZ_KEY_INSERT},
    {HALTZ_KEY_GRAVE, HALTZ_KEY_F10, HALTZ_KEY_EQUAL, HALTZ_KEY_END, 0, 0, 0, 0, 0, 0, 0, 0},
};

#define MOD_KEYS ((1u << KBD_SHIFT) | (1u << KBD_CTRL) | (1u << KBD_FN))

void kbd_init(kbd_t *k) {
    memset(k, 0, sizeof *k);
}

static int popcount16(uint16_t v) {
    int n = 0;
    for (; v != 0; v &= (uint16_t)(v - 1)) {
        n++;
    }
    return n;
}

bool kbd_ghosted(const kbd_raw_t *raw) {
    for (int i = 0; i < KBD_ROWS; i++) {
        for (int j = i + 1; j < KBD_ROWS; j++) {
            if (popcount16((uint16_t)(raw->cols[i] & raw->cols[j])) >= 2) {
                return true;
            }
        }
    }
    return false;
}

uint8_t kbd_usage(int row, int col, bool fn) {
    if (row < 0 || row >= KBD_ROWS || col < 0 || col >= KBD_COLS) {
        return 0;
    }
    if (fn && k_fn[row][col] != 0) {
        return k_fn[row][col];
    }
    return k_base[row][col];
}

static bool raw_equal(const kbd_raw_t *a, const kbd_raw_t *b) {
    return memcmp(a->cols, b->cols, sizeof a->cols) == 0 && a->loose == b->loose;
}

/* Keys other than Shift/Ctrl/Fn that are down. */
static bool any_key(const kbd_raw_t *r) {
    for (int i = 0; i < KBD_ROWS; i++) {
        if (r->cols[i] != 0) {
            return true;
        }
    }
    return (r->loose & ~MOD_KEYS) != 0;
}

static void add_usage(haltz_io_keys_t *rep, uint8_t u) {
    if (u == 0 || rep->count >= HALTZ_IO_KEYS_MAX) {
        return;
    }
    for (int i = 0; i < rep->count; i++) {
        if (rep->usages[i] == u) {
            return;
        }
    }
    rep->usages[rep->count++] = u;
}

/* Sticky modifiers, from the old and the new debounced state. */
static void sticky(kbd_t *k, const kbd_raw_t *old, const kbd_raw_t *now) {
    uint8_t pressed = (uint8_t)(now->loose & ~old->loose);
    uint8_t released = (uint8_t)(old->loose & ~now->loose);
    bool new_key = false;
    for (int i = 0; i < KBD_ROWS; i++) {
        new_key |= (now->cols[i] & ~old->cols[i]) != 0;
    }
    new_key |= (pressed & ~MOD_KEYS) != 0;

    if (new_key) {
        k->mods_alone = 0;          /* used with a key: not a tap */
        k->applied |= k->oneshot;   /* the waiting taps apply to this key */
        k->oneshot = 0;
    }
    k->mods_alone |= (uint8_t)(pressed & MOD_KEYS);
    uint8_t tapped = (uint8_t)(released & k->mods_alone & MOD_KEYS);
    k->mods_alone &= (uint8_t)~released;
    k->oneshot ^= tapped; /* a second tap takes it back */
    if (!any_key(now)) {
        k->applied = 0;
    }
}

bool kbd_scan(kbd_t *k, const kbd_raw_t *raw) {
    if (kbd_ghosted(raw)) {
        k->ghosts++;
        k->same = 0;
        k->last = *raw;
        return false;
    }
    if (raw_equal(raw, &k->last)) {
        if (k->same < 255) {
            k->same++;
        }
    } else {
        k->last = *raw;
        k->same = 1;
    }
    if (k->same < KBD_DEBOUNCE_SCANS || raw_equal(raw, &k->stable)) {
        return false;
    }
    kbd_raw_t old = k->stable;
    k->stable = *raw;
    sticky(k, &old, &k->stable);

    const kbd_raw_t *s = &k->stable;
    uint8_t mods = (uint8_t)(s->loose | k->applied);
    bool fn = (mods & (1u << KBD_FN)) != 0;
    haltz_io_keys_t rep = {0};
    if (mods & (1u << KBD_SHIFT)) {
        rep.modifiers |= HALTZ_IO_MOD_LSHIFT;
    }
    if (mods & (1u << KBD_CTRL)) {
        rep.modifiers |= HALTZ_IO_MOD_LCTRL;
    }
    if (s->loose & (1u << KBD_HALT)) {
        add_usage(&rep, HALTZ_KEY_PAUSE);
    }
    if (s->loose & (1u << KBD_MENU)) {
        add_usage(&rep, HALTZ_KEY_MENU);
    }
    if (s->loose & (1u << KBD_SPACE)) {
        add_usage(&rep, HALTZ_KEY_SPACE);
    }
    for (int r = 0; r < KBD_ROWS; r++) {
        for (int c = 0; c < KBD_COLS; c++) {
            if (s->cols[r] & (1u << c)) {
                add_usage(&rep, kbd_usage(r, c, fn));
            }
        }
    }
    bool changed = rep.modifiers != k->report.modifiers || rep.count != k->report.count ||
                   memcmp(rep.usages, k->report.usages, rep.count) != 0;
    k->report = rep;
    return changed;
}

uint8_t kbd_sticky_flags(const kbd_t *k) {
    uint8_t f = 0;
    f |= (k->oneshot & (1u << KBD_SHIFT)) ? HALTZ_KBD_STATUS_STICKY_SHIFT : 0;
    f |= (k->oneshot & (1u << KBD_CTRL)) ? HALTZ_KBD_STATUS_STICKY_CTRL : 0;
    f |= (k->oneshot & (1u << KBD_FN)) ? HALTZ_KBD_STATUS_STICKY_FN : 0;
    return f;
}
