/*
 * HALTZ CPU: keys typed on the S3's two USB ports (the developer's console). The "UART" port
 * (UART0) is the primary console; the native "USB" port (USB Serial/JTAG) is ESP-IDF's
 * output-only secondary console, so its keys need the USB Serial/JTAG driver, installed here.
 */
#ifndef HALTZ_CPU_CON_KEYS_H
#define HALTZ_CPU_CON_KEYS_H

#ifdef __cplusplus
extern "C" {
#endif

/* Once, from the task that will read the keys. */
void con_keys_init(void);

/* The next key from either port, or EOF at once if none is waiting. */
int con_read_key(void);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_CPU_CON_KEYS_H */
