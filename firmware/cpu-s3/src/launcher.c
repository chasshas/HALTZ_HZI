/*
 * HALTZ CPU: the launcher (launcher.h).
 *
 * Screen (text layer, 40 x 30):
 *   row 1        heading
 *   row 3        "Choose a program:"
 *   rows 5, 6    program 1: number and title; description under it
 *   rows 8, 9    program 2 ... (three rows each with up to 6 programs, two rows each with
 *                more: up to 10 programs in rows 5-24)
 *   last rows    help lines, bottom row last
 * The chosen program's title row is drawn inverted.
 */
#include "launcher.h"

#include <stdio.h>
#include <string.h>

#include "gpu.h"
#include "haltz/gpu.h"
#include "haltz/io.h"
#include "io.h"
#include "vm_task.h"

#define ROW_HEADING 1
#define ROW_PROMPT  3
#define ROW_FIRST   5

static const char *s_heading = "";
static const launcher_prog_t *s_progs;
static size_t s_n;
static const char *const *s_help;
static size_t s_nhelp;
static size_t s_sel;
static launcher_screen_t s_screen = LAUNCHER_LIST;
static const char *s_running = "";
static bool s_menu_back; /* MENU ended the program: the list, not the "ended" line */

void launcher_init(const char *heading, const launcher_prog_t *progs, size_t n,
                   const char *const *help, size_t nhelp) {
    s_heading = heading != NULL ? heading : "";
    s_progs = progs;
    s_n = progs != NULL ? (n < LAUNCHER_MAX_PROGS ? n : LAUNCHER_MAX_PROGS) : 0;
    s_help = help;
    s_nhelp = help != NULL ? (nhelp < LAUNCHER_MAX_HELP ? nhelp : LAUNCHER_MAX_HELP) : 0;
    s_sel = 0;
    s_screen = LAUNCHER_LIST;
}

/* Rows per program: a blank row between them while they fit. */
static size_t spacing(void) {
    return s_n <= 6 ? 3 : 2;
}

static void draw_entry(size_t i) {
    uint8_t row = (uint8_t)(ROW_FIRST + spacing() * i);
    bool sel = i == s_sel;
    uint8_t fg = sel ? HALTZ_COLOR_BLACK : HALTZ_COLOR_WHITE;
    uint8_t bg = sel ? HALTZ_COLOR_YELLOW : HALTZ_COLOR_BACKDROP;
    char line[HALTZ_GPU_TEXT_COLS + 1];
    snprintf(line, sizeof line, " %u  %-16s", (unsigned)((i + 1) % 10), s_progs[i].title);
    gpu_text_fill(1, row, HALTZ_GPU_TEXT_COLS - 2, 1, ' ', fg, bg);
    gpu_text_print(1, row, fg, bg, line);
    if (s_progs[i].desc != NULL && s_progs[i].desc[0] != '\0') {
        gpu_text_print(5, (uint8_t)(row + 1), HALTZ_COLOR_LIGHT_GREY, HALTZ_COLOR_BACKDROP,
                       s_progs[i].desc);
    }
}

void launcher_show(void) {
    gpu_init_picture();
    gpu_text_print(1, ROW_HEADING, HALTZ_COLOR_YELLOW, HALTZ_COLOR_BACKDROP, s_heading);
    gpu_text_print(1, ROW_PROMPT, HALTZ_COLOR_LIGHT_GREY, HALTZ_COLOR_BACKDROP,
                   s_n > 0 ? "Choose a program:" : "No programs.");
    for (size_t i = 0; i < s_n; i++) {
        draw_entry(i);
    }
    for (size_t i = 0; i < s_nhelp; i++) {
        uint8_t row = (uint8_t)(HALTZ_GPU_TEXT_ROWS - s_nhelp + i);
        gpu_text_print(1, row, HALTZ_COLOR_LIGHT_BLUE, HALTZ_COLOR_BACKDROP, s_help[i]);
    }
    gpu_text_cursor(0, 0, HALTZ_GPU_CURSOR_OFF);
    gpu_present();
    io_led(HALTZ_IO_LED_BREATHE, 0, 0, 255, 2000, 0); /* standing by, as at boot */
    s_screen = LAUNCHER_LIST;
}

void launcher_show_ended(void) {
    gpu_layers(gpu_read_layers() | HALTZ_GPU_LAYER_TEXT);
    gpu_text_fill(0, HALTZ_GPU_TEXT_ROWS - 1, HALTZ_GPU_TEXT_COLS, 1, ' ', HALTZ_COLOR_BLACK,
                  HALTZ_COLOR_LIGHT_GREY);
    gpu_text_print(1, HALTZ_GPU_TEXT_ROWS - 1, HALTZ_COLOR_BLACK, HALTZ_COLOR_LIGHT_GREY,
                   "Program ended. Press any key.");
    gpu_text_cursor(0, 0, HALTZ_GPU_CURSOR_OFF);
    gpu_present();
    io_led(HALTZ_IO_LED_BREATHE, 0, 0, 255, 2000, 0);
    s_screen = LAUNCHER_ENDED;
}

bool launcher_start(size_t i) {
    if (i >= s_n || vm_active()) {
        return false;
    }
    haltz_err_t err = vm_run_image(s_progs[i].image, s_progs[i].len);
    if (err != HALTZ_OK) {
        printf("launcher: can't start %s (error %d)\n", s_progs[i].title, (int)err);
        return false;
    }
    io_led(HALTZ_IO_LED_SOLID, 0, 160, 0, 0, 0); /* green: running */
    s_sel = i;
    s_running = s_progs[i].title;
    s_screen = LAUNCHER_PROGRAM;
    return true;
}

static void choose(size_t i) {
    if (i == s_sel || i >= s_n) {
        return;
    }
    size_t old = s_sel;
    s_sel = i;
    draw_entry(old);
    draw_entry(i);
    gpu_present();
}

/* Digit keys: 1 is the first program, 0 the tenth. */
static void digit(int ch) {
    launcher_start(ch == '0' ? 9 : (size_t)(ch - '1'));
}

void launcher_key(const io_key_event_t *ev) {
    if (ev == NULL || !ev->down || vm_active()) {
        return;
    }
    if (ev->usage >= 0xE0) {
        return; /* a modifier on its own */
    }
    if (s_screen == LAUNCHER_ENDED) {
        launcher_show();
        return;
    }
    if (s_screen != LAUNCHER_LIST || s_n == 0) {
        return;
    }
    switch (ev->usage) {
    case HALTZ_KEY_UP:
        choose(s_sel > 0 ? s_sel - 1 : s_n - 1);
        return;
    case HALTZ_KEY_DOWN:
        choose(s_sel + 1 < s_n ? s_sel + 1 : 0);
        return;
    case HALTZ_KEY_ENTER:
    case HALTZ_KEY_SPACE:
        launcher_start(s_sel);
        return;
    default:
        break;
    }
    if (ev->ch >= '0' && ev->ch <= '9') {
        digit(ev->ch);
    }
}

void launcher_char(int ch) {
    if (vm_active()) {
        return;
    }
    if (s_screen == LAUNCHER_ENDED) {
        launcher_show();
    } else if (s_screen == LAUNCHER_LIST && ch >= '0' && ch <= '9') {
        digit(ch);
    }
}

bool launcher_menu_key(const io_key_event_t *ev) {
    if (ev == NULL || ev->usage != HALTZ_KEY_MENU) {
        return false;
    }
    if (!ev->down) {
        return true;
    }
    if (vm_active()) {
        s_menu_back = true;
        vm_end(); /* the VM task ends it; launcher_poll() sees it and shows the list */
    } else if (s_screen != LAUNCHER_LIST) {
        launcher_show();
    }
    return true;
}

bool launcher_poll(void) {
    if (s_screen == LAUNCHER_PROGRAM && !vm_active()) {
        if (s_menu_back) {
            s_menu_back = false;
            launcher_show();
            return false;
        }
        s_screen = LAUNCHER_ENDED; /* launcher_show_ended() draws the line */
        return true;
    }
    return false;
}

launcher_screen_t launcher_screen(void) {
    return s_screen;
}

const char *launcher_running_title(void) {
    return s_running;
}

size_t launcher_selected(void) {
    return s_sel;
}
