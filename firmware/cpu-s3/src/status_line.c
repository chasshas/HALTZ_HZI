/*
 * HALTZ CPU: the HZI+ status line (status_line.h).
 */
#include "status_line.h"

#include <stdbool.h>
#include <string.h>

#include "gpu.h"
#include "haltz/linkrate.h"
#include "io.h"
#include "launcher.h"
#include "panel.h"
#include "vm_pace.h"
#include "vm_task.h"

static bool s_started;
static uint32_t s_last_ms, s_slowed_ms;
static uint32_t s_frames, s_io_frames;
static uint64_t s_gpu_bytes;
static status_vals_t s_vals;
static bool s_have_vals;


static void measure(uint32_t now_ms) {
    gpu_stats_t g;
    io_stats_t io;
    gpu_get_stats(&g);
    io_get_stats(&io);
    uint32_t span = now_ms - s_last_ms;
    if (span == 0) {
        span = 1;
    }
    uint32_t io_frames = io.rx_frames + io.tx_frames;
    status_vals_t v = {0};
    v.cpu_ips = vm_pace_ips(panel_cpu_knob());
    v.gpu_up = g.state == GPU_LINK_UP;
    if (s_started) {
        /* frames since link up: a reset in between makes the count smaller, read that as 0 */
        uint32_t df = g.frames >= s_frames ? g.frames - s_frames : 0;
        v.gpu_fps_x10 = (uint32_t)((uint64_t)df * 10000u / span);
        uint64_t db = g.tx_bytes >= s_gpu_bytes ? g.tx_bytes - s_gpu_bytes : 0;
        v.gpu_bytes_s = (uint32_t)(db * 1000u / span);
        uint32_t dm = io_frames >= s_io_frames ? io_frames - s_io_frames : 0;
        v.io_msgs_s = (uint32_t)((uint64_t)dm * 1000u / span);
    }
    v.io_up = io.state == IO_LINK_UP;
    v.io_interval_ms = io.have_speed ? io.speed.interval_ms : 0;
    haltz_bus_rate_t br = haltz_bus_rate(panel_bus_knob()); /* what the S3 asks the links for */
    v.bus = br.mode == HALTZ_LINK_FAST   ? STATUS_BUS_FAST
            : br.mode == HALTZ_LINK_SLOW ? STATUS_BUS_SLOW
                                         : STATUS_BUS_VISIBLE;
    v.bus_bps = br.uart_baud;
    s_frames = g.frames;
    s_gpu_bytes = g.tx_bytes;
    s_io_frames = io_frames;
    s_last_ms = now_ms;
    s_vals = v;
    s_have_vals = s_started;
    s_started = true;

    bool slowed = v.cpu_ips != VM_PACE_FULL || (g.have_speed && g.speed.interval_ms != 0) ||
                  v.io_interval_ms != 0 || v.bus != STATUS_BUS_FAST;
    if (slowed) {
        s_slowed_ms = now_ms;
    }
}

void status_line_tick(uint32_t now_ms) {
    if (!s_started) {
        s_slowed_ms = now_ms - STATUS_LINGER_MS; /* nothing slowed before boot */
    }
    if (!s_started || now_ms - s_last_ms >= STATUS_EVERY_MS) {
        measure(now_ms);
    }
    if (!s_have_vals) {
        return; /* the first second: no rates yet */
    }
    bool demo = launcher_attract_running();
    uint32_t n = now_ms / STATUS_PAGE_MS;
    status_page_t page;
    if (demo) { /* every other page says how to get out */
        page = n % 2u == 0u ? STATUS_PAGE_DEMO
                            : ((n / 2u) % 2u ? STATUS_PAGE_TRAFFIC : STATUS_PAGE_SPEEDS);
    } else {
        page = n % 2u ? STATUS_PAGE_TRAFFIC : STATUS_PAGE_SPEEDS;
    }
    char text[STATUS_COLS + 1];
    status_fmt(&s_vals, page, text);

    if (launcher_screen() == LAUNCHER_LIST && !vm_active()) {
        vm_set_status_line(NULL);
        launcher_status(text);
        return;
    }
    bool show = vm_active() && vm_get_state() == VM_RUNNING &&
                (demo || now_ms - s_slowed_ms < STATUS_LINGER_MS);
    vm_set_status_line(show ? text : NULL);
}

void status_line_values(status_vals_t *out) {
    *out = s_vals;
}
