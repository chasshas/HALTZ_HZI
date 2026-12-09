/*
 * HALTZ CPU: what the VM task (vm_task.c) and the system calls (vm_sys.c) share.
 * Private to those two files.
 */
#ifndef HALTZ_CPU_VM_HOST_H
#define HALTZ_CPU_VM_HOST_H

#include <stdbool.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#include "con_term.h"
#include "haltz/vm.h"
#include "io_keys.h"
#include "mifare.h"

#define VM_KEY_QUEUE 16 /* key presses waiting for SYS KEY_GET */

typedef struct {
    con_term_t con;       /* the program's console: the whole text layer */
    bool con_dirty;       /* console output not presented yet */
    QueueHandle_t keys;   /* io_key_event_t, presses only */
    int64_t start_us;     /* program start, for TIME_MS */
    uint32_t frames;      /* SYS FRAME count */
    uint8_t cart_type;    /* haltz_cart_type_t of the image that started the program */
    uint16_t save_size;   /* bytes in the save area; 0 = none (built-in program, no card) */
    bool save_flash;      /* the save area is in flash under the title (save_store.h) */
    mifare_card_t card;   /* the card the program came from (save_size > 0, !save_flash) */
    char title[17];       /* the program's title (HALTZ_CART_TITLE_LEN + 1) */
    const uint8_t *data;  /* attached data (DATA_READ), in the image; NULL = none */
    uint32_t data_len;
} vm_host_t;

/* The system call handler (haltz_vm_sys_fn); user is the vm_host_t. Runs in the VM task. */
haltz_vm_sys_result_t vm_sys_call(haltz_vm_t *vm, uint8_t num, void *user);

/* (Re)start the program console on the whole text layer: cells to the GPU_INIT defaults. */
void vm_host_console_init(vm_host_t *h);

/* Implemented by vm_task.c: true when a command for the VM task is waiting or BOOT is held,
 * so a long system call (SLEEP_MS) should return early. */
bool vm_host_interrupted(void);

#endif /* HALTZ_CPU_VM_HOST_H */
