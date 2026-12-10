/*
 * HALTZ CPU: the HZI+ front screen (plus_run.h).
 *
 * The screen belongs to the launcher (launcher.c) and the programs; the console log keeps
 * recording (console.c) but is held off the screen. Keys:
 *   keyboard (I/O board)  the launcher's keys, then the running program's (vm_key_event)
 *   USB console           digits start programs; while one runs, h c n x d drive the monitor
 * There is no card slot, no burner and no key that writes flash.
 * After PLUS_ATTRACT_IDLE_MS without input the demos take turns (attract mode, launcher.h);
 * the bottom row is the status line (status_line.h).
 */
#include "plus_run.h"

#include <stdio.h>

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "con_keys.h"
#include "console.h"
#include "haltz/io.h"
#include "io.h"
#include "launcher.h"
#include "status_line.h"
#include "vm_builtin.h"
#include "vm_task.h"

#define PLUS_ATTRACT_IDLE_MS 120000u /* 2 minutes without input: attract mode */
#define PLUS_ATTRACT_RUN_MS  20000u  /* each demo's turn */

static launcher_prog_t s_progs[LAUNCHER_MAX_PROGS];

/* The demos of attract mode, in turn (titles of vm_builtins[]). */
static const char *const k_attract[] = {"RACER",  "BLOCKS",   "BUNKER", "SNAKE",
                                        "VOXEL",  "MAZE3D",   "PLASMA", "SORT",
                                        "SHADOW", "METEOR",   "FIRE",   "STARS",
                                        "BRICKS", "PIANO",    "MAZEGEN", "MANDEL",
                                        "MATRIX", "LIFE",     "CAVE",   "BANNER",
                                        "FIREWORK", "CUBE3D", "BUSDEMO"};

static uint32_t now_ms(void) {
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static const char *const k_help[] = {
    "Up / Down and Enter, or a number",
    "Pause or BOOT: stop, look inside",
    "Hold Esc (or Menu): back to this list",
    "Monitor: C continue, N step, X exit",
};

static void io_events(void) {
    io_event_t ev;
    while (io_get_event(&ev, 0)) {
        switch (ev.type) {
        case IO_EV_KEY:
            if (ev.u.key.down && launcher_input()) {
                break; /* it ended attract mode */
            }
            if (launcher_menu_key(&ev.u.key)) {
                break; /* MENU: back to the list */
            }
            if (vm_active()) {
                vm_key_event(&ev.u.key); /* the program's keyboard, and the monitor's keys */
            } else {
                launcher_key(&ev.u.key);
            }
            break;
        case IO_EV_LINK:
            if (ev.u.link_up) {
                io_sfx(HALTZ_IO_SFX_BOOT, HALTZ_IO_VOICE_A);
                if (launcher_screen() == LAUNCHER_LIST) {
                    launcher_show(); /* the LED command may have gone out before the link */
                }
            } else {
                printf("io: link down\n");
            }
            break;
        case IO_EV_STICK:
            if (ev.u.stick.pressed != 0) {
                launcher_input(); /* a visitor is there; ends attract mode */
            }
            break; /* programs read the stick with system calls */
        default:
            break; /* the knob: programs read it with system calls */
        }
    }
}

void plus_run(void) {
    con_keys_init();
    con_hold(true); /* the log keeps recording; the screen is the launcher's */

    size_t n = 0;
    for (; n < vm_builtin_count && n < LAUNCHER_MAX_PROGS; n++) {
        s_progs[n] = (launcher_prog_t){vm_builtins[n].title, vm_builtins[n].desc,
                                       vm_builtins[n].image, vm_builtins[n].len};
    }
    launcher_init("HZI+   HALTZ COMPUTER", s_progs, n, k_help, sizeof k_help / sizeof k_help[0]);
    launcher_set_attract(k_attract, sizeof k_attract / sizeof k_attract[0], PLUS_ATTRACT_IDLE_MS,
                         PLUS_ATTRACT_RUN_MS);
    launcher_show(); /* if the GPU link isn't up yet, the driver's shadow keeps it */
    printf("HZI+: launcher on the screen. Console: 1-%u start a program; while one runs:\n"
           "      h halt, c continue, n step, x exit, d dump\n",
           (unsigned)(n < 10 ? n : 10));

    for (;;) {
        int c = con_read_key();
        if (c != EOF && !launcher_input()) {
            if (vm_active()) {
                vm_console_key(c);
            } else {
                launcher_char(c);
            }
        }
        io_events();
        launcher_tick(now_ms());
        if (launcher_poll()) {
            launcher_show_ended();
        }
        status_line_tick(now_ms());
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
