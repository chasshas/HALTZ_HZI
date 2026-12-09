/*
 * HALTZ CPU: the VM task (docs/vm-v1.md sections 2 and 11). Runs HALTZ VM programs on core 1.
 *
 * Use:
 *     vm_start();                                once, at boot (after gpu_start, io_start)
 *     vm_run_image(image, len);                  a program image (header + body)
 *     while (vm_active()) { ... }                the program owns the screen and the keyboard
 *
 * - The VM task (core 1) runs the interpreter in slices of HALTZ_VM_SLICE instructions and
 *   between slices takes commands, reads the BOOT button and shows the program's console.
 * - The program gets the whole text layer as its console (system calls PUTC, PRINT, ...). The
 *   caller holds the system console (con_hold) while vm_active() and takes the screen back
 *   when it ends (GPU_INIT, its own screen).
 * - Halt: the BOOT button, Ctrl+Alt+Backspace on the keyboard, or vm_halt(). The program
 *   stops at the next slice; the monitor (rows 24-29 over the program's picture, and a dump
 *   on the serial console) shows pc, the next instruction, registers and flags. Then
 *   C continue, N single step, X end the program (keyboard or USB console).
 * - Everything here may be called from any task.
 */
#ifndef HALTZ_CPU_VM_TASK_H
#define HALTZ_CPU_VM_TASK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "haltz/proto.h"
#include "io_keys.h"
#include "mifare.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    VM_IDLE,    /* no program */
    VM_RUNNING, /* executing */
    VM_STOPPED, /* halted, at a BRK or HALT, faulted, or single-stepping: the monitor shows */
} vm_state_t;

/* VM memory (64 KB, internal RAM), the BOOT button and the task on core 1. Call once. */
esp_err_t vm_start(void);

/* Check an image (haltz_cart_check, CODE only for now) and start it. The image must stay
 * valid while the program runs. HALTZ_ERR_BUSY: a program is active; HALTZ_ERR_BAD_VALUE /
 * BAD_CRC / BAD_LEN / VERSION: not a runnable image. */
haltz_err_t vm_run_image(const uint8_t *image, size_t len);
/* The same for an image read from card: the program gets the card's 96-byte save area
 * (SAVE_READ / SAVE_WRITE, only while that card is in the slot). */
haltz_err_t vm_run_card(const uint8_t *image, size_t len, const mifare_card_t *card);

/* True from vm_run_image() until the program has ended and the VM let go of the screen. */
bool vm_active(void);
vm_state_t vm_get_state(void);

/* Requests to the VM task; they act at the next slice. */
void vm_halt(void);
void vm_continue(void);
void vm_step(void);
void vm_end(void);

/* A key event from the I/O link (the event consumer passes them all on while vm_active()):
 * while running, presses go to the program's key queue (SYS KEY_GET) and
 * Ctrl+Alt+Backspace halts; while stopped, C / N / X work the monitor. */
void vm_key_event(const io_key_event_t *key);

/* A key from the USB console while vm_active(): h halt, c continue, n step, x end,
 * d dump. Any other key prints the help. */
void vm_console_key(int c);

/* HZI+ status line over a running program (status_line.c): text for the bottom text row, or
 * NULL / "" to give the row back. The VM task draws it between slices (the cells it covers are
 * kept and put back), not while the monitor shows. If the program hasn't shown a frame for a
 * second (slowed or paused), the VM task presents the picture itself. Any task. */
void vm_set_status_line(const char *text);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_CPU_VM_TASK_H */
