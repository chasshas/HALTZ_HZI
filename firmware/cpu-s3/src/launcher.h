/*
 * HALTZ CPU: the launcher, the screen that lists the programs (architecture-v1 boot step 4;
 * on HZI+ the computer's front screen, docs/hziplus-v1.md section 2). Portable: it draws with
 * gpu.h, sets the LED with io.h and starts programs with vm_task.h, so hzsim runs the same code.
 *
 * Keys while no program runs: up / down choose, Enter or Space start, 1-9 and 0 start the
 * program with that number. After a program ends its last picture stays with a line at the
 * bottom until a key brings the list back. MENU (HID Application, the HZI+ keyboard's MENU key)
 * at any time: the program ends and the list comes back at once.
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

#define LAUNCHER_MAX_PROGS 10 /* keys 1-9 and 0 */
#define LAUNCHER_MAX_HELP  6  /* help lines at the bottom of the list */

typedef struct {
    const char *title;
    const char *desc; /* one line, up to 38 characters; NULL or "" for none */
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
 * nobody else. Call it first for every key, program running or not. */
bool launcher_menu_key(const io_key_event_t *ev);

/* A character from a console (USB on the board, the terminal in hzsim): digits start
 * programs, anything else on the "ended" screen brings the list back. */
void launcher_char(int ch);

/* Call often. True once, right after the running program ended: the caller then calls
 * launcher_show_ended() (hzsim, headless, keeps the last picture instead). */
bool launcher_poll(void);

/* The bottom line "Program ended. Press any key." over the program's last picture. */
void launcher_show_ended(void);

launcher_screen_t launcher_screen(void);
const char *launcher_running_title(void); /* "" when none has run yet */
size_t launcher_selected(void);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_CPU_LAUNCHER_H */
