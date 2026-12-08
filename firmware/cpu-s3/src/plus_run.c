/*
 * HALTZ CPU: the HZI+ front screen (plus_run.h).
 *
 * The screen belongs to the launcher (launcher.c) and the programs; the console log keeps
 * recording (console.c) but is held off the screen. Keys:
 *   keyboard (I/O board)  the launcher's keys, then the running program's (vm_key_event)
 *   USB console           digits start programs; while one runs, h c n x d drive the monitor
 * There is no card slot, no burner and no key that writes flash.
 */
#include "plus_run.h"

#include <stdio.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "con_keys.h"
#include "console.h"
#include "haltz/io.h"
#include "io.h"
#include "launcher.h"
#include "vm_builtin.h"
#include "vm_task.h"

static launcher_prog_t s_progs[LAUNCHER_MAX_PROGS];

static const char *const k_help[] = {
    "Up / Down and Enter, or a number",
    "HALT key or BOOT: stop, look inside",
    "MENU key: back to this list",
    "Monitor: C continue, N step, X exit",
};

static void io_events(void) {
    io_event_t ev;
    while (io_get_event(&ev, 0)) {
        switch (ev.type) {
        case IO_EV_KEY:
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
        default:
            break; /* the stick and the knob: programs read them with system calls */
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
    launcher_show(); /* if the GPU link isn't up yet, the driver's shadow keeps it */
    printf("HZI+: launcher on the screen. Console: 1-%u start a program; while one runs:\n"
           "      h halt, c continue, n step, x exit, d dump\n",
           (unsigned)(n < 10 ? n : 10));

    for (;;) {
        int c = con_read_key();
        if (c != EOF) {
            if (vm_active()) {
                vm_console_key(c);
            } else {
                launcher_char(c);
            }
        }
        io_events();
        if (launcher_poll()) {
            launcher_show_ended();
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
