/*
 * HALTZ CPU: the launcher (launcher.h).
 *
 * Screen (text layer, 40 x 30):
 *   row 1        heading
 *   row 3        "Choose a program:"
 *   rows 5, 6    program 1: number and title; description under it
 *   rows 8, 9    program 2 ... (three rows each with up to 6 programs, two rows each with
 *                more: up to 10 programs in rows 5-24)
 *   last rows    help lines, then the status row (HZI+) at the bottom
 * The chosen program's title row is drawn inverted. With more programs than the rows between
 * row 5 and the help lines hold (two rows each, at most 10), the list has pages: row 3 says
 * which page, left / right turn it, and the number keys count from the page's first program.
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
static size_t s_per_page; /* programs on a page */
static launcher_screen_t s_screen = LAUNCHER_LIST;
static const char *s_running = "";
static bool s_menu_back; /* MENU ended the program: the list, not the "ended" line */
/* Esc held for LAUNCHER_ESC_HOLD_MS works as MENU (keyboards without a Menu key) */
static bool s_esc_down, s_esc_timed, s_esc_done;
static uint32_t s_esc_since;

#define ROW_STATUS (HALTZ_GPU_TEXT_ROWS - 1)
static char s_status[HALTZ_GPU_TEXT_COLS + 1];

/* Attract mode */
static const char *const *s_attract_titles;
static size_t s_attract_n;
static uint32_t s_idle_ms, s_run_ms;
static bool s_attract;        /* running */
static size_t s_attract_next; /* index into s_attract_titles */
static size_t s_attract_sel;  /* the list's choice before attract mode */
static uint32_t s_now, s_last_input, s_attract_since;
static bool s_have_time;

static void attract_next(void);

void launcher_init(const char *heading, const launcher_prog_t *progs, size_t n,
                   const char *const *help, size_t nhelp) {
    s_heading = heading != NULL ? heading : "";
    s_progs = progs;
    s_n = progs != NULL ? (n < LAUNCHER_MAX_PROGS ? n : LAUNCHER_MAX_PROGS) : 0;
    s_help = help;
    s_nhelp = help != NULL ? (nhelp < LAUNCHER_MAX_HELP ? nhelp : LAUNCHER_MAX_HELP) : 0;
    s_sel = 0;
    s_screen = LAUNCHER_LIST;
    /* Two rows a program between row 5 and the help lines, at most 10 (the number keys). */
    size_t rows = ROW_STATUS - s_nhelp - ROW_FIRST;
    s_per_page = rows / 2 < 10 ? rows / 2 : 10;
    if (s_per_page == 0) {
        s_per_page = 1;
    }
    if (s_n <= 6) {
        s_per_page = 6; /* few programs: one page, a blank row between them */
    }
}

static size_t page_first(void) {
    return s_sel - s_sel % s_per_page;
}

static size_t page_count(void) {
    return (s_n + s_per_page - 1) / s_per_page;
}

/* Rows per program: a blank row between them while they fit. */
static size_t spacing(void) {
    return s_n <= 6 && page_count() == 1 ? 3 : 2;
}

static void draw_entry(size_t i) {
    size_t k = i - page_first(); /* place on the page */
    uint8_t row = (uint8_t)(ROW_FIRST + spacing() * k);
    bool sel = i == s_sel;
    uint8_t fg = sel ? HALTZ_COLOR_BLACK : HALTZ_COLOR_WHITE;
    uint8_t bg = sel ? HALTZ_COLOR_YELLOW : HALTZ_COLOR_BACKDROP;
    char line[HALTZ_GPU_TEXT_COLS + 1];
    snprintf(line, sizeof line, " %u  %-16s", (unsigned)((k + 1) % 10), s_progs[i].title);
    gpu_text_fill(1, row, HALTZ_GPU_TEXT_COLS - 2, 1, ' ', fg, bg);
    gpu_text_print(1, row, fg, bg, line);
    if (s_progs[i].desc != NULL && s_progs[i].desc[0] != '\0') {
        gpu_text_print(5, (uint8_t)(row + 1), HALTZ_COLOR_LIGHT_GREY, HALTZ_COLOR_BACKDROP,
                       s_progs[i].desc);
    }
}

static void draw_status(void) {
    if (s_status[0] == '\0') {
        gpu_text_fill(0, ROW_STATUS, HALTZ_GPU_TEXT_COLS, 1, ' ', HALTZ_COLOR_WHITE,
                      HALTZ_COLOR_BACKDROP);
        return;
    }
    char line[HALTZ_GPU_TEXT_COLS + 1];
    snprintf(line, sizeof line, "%-40s", s_status);
    gpu_text_print(0, ROW_STATUS, HALTZ_COLOR_BLACK, HALTZ_COLOR_LIGHT_GREY, line);
}

void launcher_show(void) {
    gpu_init_picture();
    gpu_text_print(1, ROW_HEADING, HALTZ_COLOR_YELLOW, HALTZ_COLOR_BACKDROP, s_heading);
    gpu_text_print(1, ROW_PROMPT, HALTZ_COLOR_LIGHT_GREY, HALTZ_COLOR_BACKDROP,
                   s_n > 0 ? "Choose a program:" : "No programs.");
    if (page_count() > 1) {
        char page[24];
        snprintf(page, sizeof page, "page %u/%u  < >", (unsigned)(s_sel / s_per_page + 1),
                 (unsigned)page_count());
        gpu_text_print((uint8_t)(HALTZ_GPU_TEXT_COLS - 1 - strlen(page)), ROW_PROMPT,
                       HALTZ_COLOR_LIGHT_BLUE, HALTZ_COLOR_BACKDROP, page);
    }
    size_t first = page_first();
    for (size_t i = first; i < s_n && i < first + s_per_page; i++) {
        draw_entry(i);
    }
    for (size_t i = 0; i < s_nhelp; i++) {
        uint8_t row = (uint8_t)(ROW_STATUS - s_nhelp + i);
        gpu_text_print(1, row, HALTZ_COLOR_LIGHT_BLUE, HALTZ_COLOR_BACKDROP, s_help[i]);
    }
    draw_status();
    gpu_text_cursor(0, 0, HALTZ_GPU_CURSOR_OFF);
    gpu_present();
    io_led(HALTZ_IO_LED_BREATHE, 0, 0, 255, 2000, 0); /* standing by, as at boot */
    s_screen = LAUNCHER_LIST;
}

void launcher_status(const char *text) {
    if (text == NULL) {
        text = "";
    }
    if (strncmp(text, s_status, HALTZ_GPU_TEXT_COLS) == 0) {
        return;
    }
    snprintf(s_status, sizeof s_status, "%s", text);
    if (s_screen == LAUNCHER_LIST && !vm_active()) {
        draw_status();
        gpu_present();
    }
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
    if (old / s_per_page != i / s_per_page) {
        launcher_show(); /* another page */
        return;
    }
    draw_entry(old);
    draw_entry(i);
    gpu_present();
}

/* Left / right: the same place on the page before / after (the last program if that page is
 * shorter). */
static void turn_page(bool forward) {
    size_t pages = page_count();
    if (pages < 2) {
        return;
    }
    size_t page = s_sel / s_per_page;
    page = forward ? (page + 1) % pages : (page + pages - 1) % pages;
    size_t i = page * s_per_page + s_sel % s_per_page;
    choose(i < s_n ? i : s_n - 1);
}

/* Digit keys: 1 is the page's first program, 0 its tenth. */
static void digit(int ch) {
    size_t k = ch == '0' ? 9 : (size_t)(ch - '1');
    if (k < s_per_page) {
        launcher_start(page_first() + k);
    }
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
    case HALTZ_KEY_LEFT:
    case HALTZ_KEY_PAGE_UP:
        turn_page(false);
        return;
    case HALTZ_KEY_RIGHT:
    case HALTZ_KEY_PAGE_DOWN:
        turn_page(true);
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

static void menu(void) {
    if (vm_active()) {
        s_menu_back = true;
        vm_end(); /* the VM task ends it; launcher_poll() sees it and shows the list */
    } else if (s_screen != LAUNCHER_LIST) {
        launcher_show();
    }
}

bool launcher_menu_key(const io_key_event_t *ev) {
    if (ev == NULL) {
        return false;
    }
    if (ev->usage == HALTZ_KEY_ESCAPE) {
        /* Esc still goes to the program (most use it to quit); held long, it is MENU too:
         * launcher_tick() times it. */
        s_esc_down = ev->down;
        s_esc_timed = false;
        s_esc_done = false;
        return false;
    }
    if (ev->usage != HALTZ_KEY_MENU) {
        return false;
    }
    if (ev->down) {
        menu();
    }
    return true;
}

bool launcher_poll(void) {
    if (s_screen == LAUNCHER_PROGRAM && !vm_active()) {
        if (s_attract) {
            attract_next(); /* the demo ended (or its time is up): the next one */
            return false;
        }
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

/* ---- attract mode ---- */

static bool find_title(const char *title, size_t *out) {
    for (size_t i = 0; i < s_n; i++) {
        if (strcmp(s_progs[i].title, title) == 0) {
            *out = i;
            return true;
        }
    }
    return false;
}

/* Start the next demo; none can start: attract mode ends. */
static void attract_next(void) {
    for (size_t tries = 0; tries < s_attract_n; tries++) {
        size_t k = s_attract_next;
        s_attract_next = (s_attract_next + 1) % s_attract_n;
        size_t i;
        if (find_title(s_attract_titles[k], &i) && launcher_start(i)) {
            s_attract_since = s_now;
            printf("launcher: attract mode, %s\n", s_progs[i].title);
            return;
        }
    }
    s_attract = false;
    s_sel = s_attract_sel;
    launcher_show();
}

static void attract_start(void) {
    s_attract = true;
    s_attract_sel = s_sel;
    s_attract_next = 0;
    s_menu_back = false;
    if (vm_active()) {
        vm_end(); /* a visitor's program left alone: launcher_poll() starts the first demo */
        s_attract_since = s_now;
    } else {
        attract_next();
    }
}

void launcher_set_attract(const char *const *titles, size_t n, uint32_t idle_ms, uint32_t run_ms) {
    s_attract_titles = titles;
    s_attract_n = titles != NULL ? (n < LAUNCHER_MAX_ATTRACT ? n : LAUNCHER_MAX_ATTRACT) : 0;
    s_idle_ms = s_attract_n > 0 ? idle_ms : 0;
    s_run_ms = run_ms;
}

void launcher_tick(uint32_t now_ms) {
    s_now = now_ms;
    if (!s_have_time) {
        s_have_time = true;
        s_last_input = now_ms;
    }
    if (s_esc_down && !s_esc_done) {
        if (!s_esc_timed) {
            s_esc_timed = true; /* from the first tick after the press */
            s_esc_since = now_ms;
        } else if (now_ms - s_esc_since >= LAUNCHER_ESC_HOLD_MS) {
            s_esc_done = true; /* once per press */
            s_last_input = now_ms;
            menu();
        }
    }
    if (s_idle_ms == 0) {
        return;
    }
    if (!s_attract) {
        if (now_ms - s_last_input >= s_idle_ms) {
            attract_start();
        }
        return;
    }
    if (vm_active() && s_run_ms > 0 && now_ms - s_attract_since >= s_run_ms) {
        vm_end(); /* its turn is over; launcher_poll() starts the next */
        s_attract_since = now_ms; /* once */
    }
}

bool launcher_input(void) {
    s_last_input = s_now;
    if (!s_attract) {
        return false;
    }
    s_attract = false;
    s_sel = s_attract_sel;
    printf("launcher: attract mode ended\n");
    if (vm_active()) {
        s_menu_back = true; /* launcher_poll() shows the list when the demo has ended */
        vm_end();
    } else {
        launcher_show();
    }
    return true;
}

bool launcher_attract_running(void) {
    return s_attract;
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
