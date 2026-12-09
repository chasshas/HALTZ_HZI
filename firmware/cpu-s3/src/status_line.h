/*
 * HALTZ CPU: the HZI+ status line (docs/hziplus-v1.md section 6, item 2): the bottom text row
 * shows every module's speed and the traffic on the links, so turning a knob changes numbers
 * on the screen. Portable (gpu.h, io.h, panel.h, launcher.h, vm_task.h): hzsim runs it too.
 *
 * Where it shows:
 *   - on the launcher's list, always (launcher_status());
 *   - over a running program (vm_set_status_line()) while any module is slowed down, for
 *     STATUS_LINGER_MS after the last knob went back to full speed, and in attract mode;
 *   - nowhere while the monitor is up (it has the bottom rows).
 * Pages change every STATUS_PAGE_MS: speeds, traffic (and "DEMO - press any key" in attract
 * mode).
 *
 * Call status_line_tick() often (every 10-20 ms) from the task that runs the launcher.
 */
#ifndef HALTZ_CPU_STATUS_LINE_H
#define HALTZ_CPU_STATUS_LINE_H

#include <stdint.h>

#include "status_fmt.h"

#ifdef __cplusplus
extern "C" {
#endif

#define STATUS_EVERY_MS  1000u /* numbers are measured over this time */
#define STATUS_PAGE_MS   4000u
#define STATUS_LINGER_MS 5000u

void status_line_tick(uint32_t now_ms);

/* The numbers of the last measurement (for the PC console and hzsim). */
void status_line_values(status_vals_t *out);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_CPU_STATUS_LINE_H */
