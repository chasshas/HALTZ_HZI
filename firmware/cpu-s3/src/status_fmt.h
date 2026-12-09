/*
 * HALTZ CPU: the text of the HZI+ status line (docs/hziplus-v1.md section 6, item 2). Pure
 * formatting, no ESP-IDF: the PC tests check it, status_line.c fills it with live numbers.
 *
 * Every page is exactly one text row (40 columns) or shorter:
 *   speeds   "CPU 1.2k/s GPU 60fps I/O 50/s BUS fast"
 *   traffic  "LINKS  GPU 12k B/s  I/O 45 msg/s"
 *   demo     "DEMO - press any key to choose"
 */
#ifndef HALTZ_CPU_STATUS_FMT_H
#define HALTZ_CPU_STATUS_FMT_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define STATUS_COLS 40 /* HALTZ_GPU_TEXT_COLS */

typedef enum { STATUS_BUS_FAST, STATUS_BUS_SLOW, STATUS_BUS_VISIBLE } status_bus_t;

typedef struct {
    uint32_t cpu_ips;       /* vm_pace_ips(): 0 = paused, UINT32_MAX = full speed */
    bool gpu_up;
    uint32_t gpu_fps_x10;   /* frames shown in the last second, x 10 */
    uint32_t gpu_bytes_s;   /* bytes sent to the GPU per second */
    bool io_up;
    uint16_t io_interval_ms; /* the I/O knob's sample time; 0 = full speed */
    uint32_t io_msgs_s;     /* frames both ways on the I/O link per second */
    status_bus_t bus;
    uint32_t bus_bps;       /* bus bit rate (shown on the traffic page when not FAST) */
} status_vals_t;

typedef enum { STATUS_PAGE_SPEEDS, STATUS_PAGE_TRAFFIC, STATUS_PAGE_DEMO } status_page_t;

/* A number in at most 4 characters: 950, 1.2k, 12k, 120k, 1.5M, 12M. */
void status_fmt_num(uint32_t v, char out[8]);

/* One page into out (STATUS_COLS + 1 bytes, terminated, no trailing spaces). */
void status_fmt(const status_vals_t *v, status_page_t page, char out[STATUS_COLS + 1]);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_CPU_STATUS_FMT_H */
