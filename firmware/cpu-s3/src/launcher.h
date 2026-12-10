/*
 * HALTZ CPU: the launcher, the screen that lists the programs (architecture-v1 boot step 4;
 * on HZI+ the computer's front screen, docs/hziplus-v1.md section 2). Portable: it draws with
 * gpu.h, sets the LED with io.h and starts programs with vm_task.h, so hzsim runs the same code.
 *
 * Keys while no program runs: up / down choose, Enter or Space start, 1-9 and 0 start the
 * program with that number on the page shown. More programs than fit on one screen: the list
 * has pages (up to 10 programs each, fewer when the help lines need the rows); left / right and
 * PgUp / PgDn turn the page, and up / down go on to the next page at the ends. After a program ends its last picture stays with a line at the
 * bottom until a key brings the list back. MENU (HID Application, the Menu key next to the right
 * Ctrl) or Esc held for LAUNCHER_ESC_HOLD_MS, at any time: the program ends and the list comes
 * back (a short Esc goes to the program as before).
 *
 * HZI+ (docs/hziplus-v1.md section 6):
 *   - The bottom row of the list is the status line (launcher_status(), from status_line.c);
 *     the help lines sit above it.
 *   - Attract mode: after launcher_set_attract()'s idle time without input (on any screen, a
 *     program running or not) the demo programs take turns, each for its run time or until it
 *     ends. Any input (launcher_input()) ends attract mode and brings back the list.
 *
 * Not thread-safe: call everything from one task (the board's console task, hzsim's main loop).
 */
#ifndef HALTZ_CPU_LAUNCHER_H
#define HALTZ_CPU_LAUNCHER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "io_keys.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LAUNCHER_MAX_PROGS 40 /* up to 10 a page: keys 1-9 and 0 */
#define LAUNCHER_MAX_HELP  6  /* help lines at the bottom of the list, above the status row */
#define LAUNCHER_MAX_ATTRACT 24
#define LAUNCHER_ESC_HOLD_MS 1000 /* Esc held this long = MENU (launcher_tick() times it) */

typedef struct {
    const char *title;
    const char *desc; /* one line, up to 35 characters (from column 5); NULL or "" for none */
    const uint8_t *image;
    size_t len;
} launcher_prog_t;

typedef enum {
    LAUNCHER_LIST,    /* the list is on the screen */
    LAUNCHER_PROGRAM, /* a program has the screen */
    LAUNCHER_ENDED,   /* a program ended; its picture waits for a key */
} launcher_screen_t;

/* The strings and the program table must stay valid. More than LAUNCHER_MAX_PROGS programs or
 * LAUNCHER_MAX_HELP help lines: the rest are left out. Draws nothing. */
void launcher_init(const char *heading, const launcher_prog_t *progs, size_t n,
                   const char *const *help, size_t nhelp);

/* Draws the list and presents it. */
void launcher_show(void);

/* Starts program i (from the list or a key). False if it can't start (a program is active,
 * bad index, or vm_run_image refused it). */
bool launcher_start(size_t i);

/* A key from the keyboard while no program is active. */
void launcher_key(const io_key_event_t *ev);

/* The MENU key: ends a running or halted program and shows the list right away; on the
 * "ended" screen shows the list. True if ev is MENU (down or up): the caller passes it on to
 * nobody else. Esc is noted (held LAUNCHER_ESC_HOLD_MS it does the same, timed by
 * launcher_tick()) and false is returned: the caller passes it on as usual. Call it first for
 * every key, program running or not. */
bool launcher_menu_key(const io_key_event_t *ev);

/* A character from a console (USB on the board, the terminal in hzsim): digits start
 * programs, anything else on the "ended" screen brings the list back. */
void launcher_char(int ch);

/* Call often. True once, right after the running program ended: the caller then calls
 * launcher_show_ended() (hzsim, headless, keeps the last picture instead). */
bool launcher_poll(void);

/* The bottom line "Program ended. Press any key." over the program's last picture. */
void launcher_show_ended(void);

/* The status row's text (at most 40 characters; NULL or "" for an empty row). Drawn and
 * presented at once if the list is on the screen and the text changed. */
void launcher_status(const char *text);

/* Attract mode: the programs with these titles (in this order; unknown titles are skipped)
 * take turns after idle_ms without input, each for at most run_ms. idle_ms 0 = off (the
 * default). The strings must stay valid. */
void launcher_set_attract(const char *const *titles, size_t n, uint32_t idle_ms, uint32_t run_ms);

/* Call often with the time in ms (any clock that counts up). Starts and moves attract mode. */
void launcher_tick(uint32_t now_ms);

/* A visitor did something: a key down, a console character, a stick button. Restarts the idle
 * time. True if attract mode was running: it ends (the list comes back) and the input is used
 * up: don't pass it on. */
bool launcher_input(void);

bool launcher_attract_running(void);

launcher_screen_t launcher_screen(void);
const char *launcher_running_title(void); /* "" when none has run yet */
size_t launcher_selected(void);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_CPU_LAUNCHER_H */
