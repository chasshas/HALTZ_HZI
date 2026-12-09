/* PC tests for status_fmt.c: the text of the HZI+ status line.
 * No framework: each CHECK prints on failure; exit code = fails. */
#include <stdio.h>
#include <string.h>

#include "status_fmt.h"

static int g_checks;
static int g_fails;

#define CHECK(cond)                                                                            \
    do {                                                                                       \
        g_checks++;                                                                            \
        if (!(cond)) {                                                                         \
            g_fails++;                                                                         \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                           \
        }                                                                                      \
    } while (0)

static void test_num(void) {
    char b[8];
    status_fmt_num(0, b);
    CHECK(strcmp(b, "0") == 0);
    status_fmt_num(999, b);
    CHECK(strcmp(b, "999") == 0);
    status_fmt_num(1250, b);
    CHECK(strcmp(b, "1.2k") == 0);
    status_fmt_num(12345, b);
    CHECK(strcmp(b, "12k") == 0);
    status_fmt_num(100000, b);
    CHECK(strcmp(b, "100k") == 0);
    status_fmt_num(1500000, b);
    CHECK(strcmp(b, "1.5M") == 0);
    status_fmt_num(10000000, b);
    CHECK(strcmp(b, "10M") == 0);
    status_fmt_num(UINT32_MAX, b);
    CHECK(strlen(b) <= 5);
}

static void test_pages(void) {
    char t[STATUS_COLS + 1];
    status_vals_t v = {.cpu_ips = UINT32_MAX, .gpu_up = true, .gpu_fps_x10 = 600, .io_up = true};
    status_fmt(&v, STATUS_PAGE_SPEEDS, t);
    CHECK(strcmp(t, "CPU full   GPU 60fps  I/O full  BUS fast") == 0);
    v.cpu_ips = 0;
    v.gpu_fps_x10 = 5;
    v.io_interval_ms = 2000;
    v.gpu_up = true;
    status_fmt(&v, STATUS_PAGE_SPEEDS, t);
    CHECK(strcmp(t, "CPU STEP   GPU 0.5fps I/O 2s    BUS fast") == 0);
    /* the widest values still fit one row */
    v.cpu_ips = 100000;
    v.io_interval_ms = 10;
    v.bus = STATUS_BUS_VISIBLE;
    status_fmt(&v, STATUS_PAGE_SPEEDS, t);
    CHECK(strcmp(t, "CPU 100k/s GPU 0.5fps I/O 100/s BUS bits") == 0);
    CHECK(strlen(t) <= STATUS_COLS);
    v.gpu_up = false;
    v.io_up = false;
    status_fmt(&v, STATUS_PAGE_SPEEDS, t);
    CHECK(strstr(t, "GPU off") != NULL && strstr(t, "I/O off") != NULL);

    v.bus = STATUS_BUS_FAST;
    v.gpu_bytes_s = 12345;
    v.io_msgs_s = 45;
    status_fmt(&v, STATUS_PAGE_TRAFFIC, t);
    CHECK(strcmp(t, "LINKS  GPU 12k B/s  I/O 45 msg/s") == 0);
    v.bus = STATUS_BUS_VISIBLE;
    v.bus_bps = 4294967295u;
    v.gpu_bytes_s = 4294967295u;
    v.io_msgs_s = 4294967295u;
    status_fmt(&v, STATUS_PAGE_TRAFFIC, t);
    CHECK(strlen(t) <= STATUS_COLS && strncmp(t, "GPU ", 4) == 0);

    status_fmt(&v, STATUS_PAGE_DEMO, t);
    CHECK(strcmp(t, "DEMO - press any key to choose") == 0);
}

int main(void) {
    test_num();
    test_pages();
    printf("%d checks, %d failed\n", g_checks, g_fails);
    return g_fails;
}
