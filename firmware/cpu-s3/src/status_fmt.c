/*
 * HALTZ CPU: the text of the HZI+ status line (status_fmt.h).
 */
#include "status_fmt.h"

#include <stdio.h>
#include <string.h>

void status_fmt_num(uint32_t v, char out[8]) {
    if (v < 1000u) {
        snprintf(out, 8, "%u", (unsigned)v);
    } else if (v < 10000u) {
        snprintf(out, 8, "%u.%uk", (unsigned)(v / 1000u), (unsigned)(v % 1000u / 100u));
    } else if (v < 1000000u) {
        snprintf(out, 8, "%uk", (unsigned)(v / 1000u));
    } else if (v < 10000000u) {
        snprintf(out, 8, "%u.%uM", (unsigned)(v / 1000000u), (unsigned)(v % 1000000u / 100000u));
    } else {
        snprintf(out, 8, "%uM", (unsigned)(v / 1000000u));
    }
}

static void cpu_text(uint32_t ips, char out[24]) {
    char n[8];
    if (ips == 0) {
        snprintf(out, 24, "STEP");
    } else if (ips == UINT32_MAX) {
        snprintf(out, 24, "full");
    } else {
        status_fmt_num(ips, n);
        snprintf(out, 24, "%s/s", n);
    }
}

static void gpu_text(const status_vals_t *v, char out[24]) {
    if (!v->gpu_up) {
        snprintf(out, 24, "off");
    } else if (v->gpu_fps_x10 < 100u) {
        snprintf(out, 24, "%u.%ufps", (unsigned)(v->gpu_fps_x10 / 10u),
                 (unsigned)(v->gpu_fps_x10 % 10u));
    } else {
        snprintf(out, 24, "%ufps", (unsigned)(v->gpu_fps_x10 / 10u));
    }
}

static void io_text(const status_vals_t *v, char out[24]) {
    if (!v->io_up) {
        snprintf(out, 24, "off");
    } else if (v->io_interval_ms == 0) {
        snprintf(out, 24, "full");
    } else {
        /* samples per second; under 1 per second as the time between them */
        unsigned per_s = 1000u / v->io_interval_ms;
        if (per_s >= 1u) {
            snprintf(out, 24, "%u/s", per_s);
        } else {
            snprintf(out, 24, "%us", (unsigned)(v->io_interval_ms / 1000u));
        }
    }
}

static const char *bus_text(status_bus_t b) {
    switch (b) {
    case STATUS_BUS_SLOW: return "slow";
    case STATUS_BUS_VISIBLE: return "bits";
    default: return "fast";
    }
}

static void trim(char *s) {
    size_t n = strlen(s);
    while (n > 0 && s[n - 1] == ' ') {
        s[--n] = '\0';
    }
}

void status_fmt(const status_vals_t *v, status_page_t page, char out[STATUS_COLS + 1]) {
    char a[24], b[24], c[24];
    char buf[128];
    switch (page) {
    case STATUS_PAGE_TRAFFIC: {
        status_fmt_num(v->gpu_bytes_s, a);
        status_fmt_num(v->io_msgs_s, b);
        if (v->bus == STATUS_BUS_FAST) {
            snprintf(buf, sizeof buf, "LINKS  GPU %s B/s  I/O %s msg/s", a, b);
        } else {
            status_fmt_num(v->bus_bps, c);
            snprintf(buf, sizeof buf, "GPU %sB/s I/O %smsg/s BUS %sbit/s", a, b, c);
        }
        break;
    }
    case STATUS_PAGE_DEMO:
        snprintf(buf, sizeof buf, "DEMO - press any key to choose");
        break;
    default:
        cpu_text(v->cpu_ips, a);
        gpu_text(v, b);
        io_text(v, c);
        snprintf(buf, sizeof buf, "CPU %-6s GPU %-6s I/O %-5s BUS %s", a, b, c, bus_text(v->bus));
        break;
    }
    /* Never more than a row: squeeze double spaces, then cut. */
    char *s = buf;
    while (strlen(buf) > STATUS_COLS && (s = strstr(buf, "  ")) != NULL) {
        memmove(s, s + 1, strlen(s + 1) + 1);
    }
    buf[STATUS_COLS] = '\0';
    trim(buf);
    memcpy(out, buf, strlen(buf) + 1);
}
