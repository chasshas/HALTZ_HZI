/*
 * HALTZ CPU: keys from the S3's USB ports (con_keys.h). Moved here from gpu_bringup.c so the
 * HZI+ front screen (plus_run.c) reads them the same way.
 */
#include "con_keys.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_err.h"
#include "sdkconfig.h"

static bool s_usb_keys;

/* Native USB port: install its driver so we can read from it, and let the console's output
 * on that port go through the driver too (two writers on its FIFO would garble it). With no
 * terminal on that port, output to it is dropped after one 50 ms try, nothing stalls. */
void con_keys_init(void) {
#if CONFIG_ESP_CONSOLE_SECONDARY_USB_SERIAL_JTAG || CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
    usb_serial_jtag_driver_config_t cfg = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    esp_err_t err = usb_serial_jtag_driver_install(&cfg);
    if (err == ESP_OK) {
        usb_serial_jtag_vfs_use_driver();
        s_usb_keys = true;
    } else {
        printf("keys: no USB Serial/JTAG driver (%s): keys only on the UART port\n",
               esp_err_to_name(err));
    }
#endif
}

int con_read_key(void) {
    int c = getchar(); /* UART0 console: returns EOF at once when no key is waiting */
    if (c == EOF) {
        clearerr(stdin);
        uint8_t b;
        if (s_usb_keys && usb_serial_jtag_read_bytes(&b, 1, 0) == 1) {
            c = b;
        }
    }
    return c;
}
