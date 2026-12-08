/*
 * System clock, core voltage and flash clock (docs/gpu-hdmi-3d-v1.md section 1).
 *
 * The clocks are set before main() by the SDK's runtime init, from the definitions in
 * CMakeLists.txt (HALTZ_GPU_SYS_MHZ: 252 or 150):
 *   clk_sys = clk_peri = clk_hstx = 252 MHz (PLL 12 MHz x 126 = 1512 MHz / 6 / 1),
 *   core voltage raised to at least 1.15 V (SYS_CLK_VREG_VOLTAGE_MIN).
 * clock_setup.c adds the one thing the SDK doesn't do: it slows the flash clock
 * (clk_sys / QMI CLKDIV) to at most 66 MHz before clk_sys goes up, so the flash chip is
 * never clocked faster than at 150 MHz.
 */
#ifndef HALTZ_GPU_CLOCK_SETUP_H
#define HALTZ_GPU_CLOCK_SETUP_H

/* One console line: clk_sys, clk_peri, core voltage, flash clock and divisor. */
void clock_report(void);

#endif /* HALTZ_GPU_CLOCK_SETUP_H */
