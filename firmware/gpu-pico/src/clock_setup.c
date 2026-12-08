#include "clock_setup.h"

#include <stdint.h>
#include <stdio.h>

#include "hardware/clocks.h"
#include "hardware/structs/qmi.h"
#include "hardware/sync.h"
#include "hardware/vreg.h"
#include "pico/runtime_init.h"

#define FLASH_MAX_HZ 66000000u /* the Pico 2 W flash is rated well above this */

static unsigned s_div_boot; /* QMI CLKDIV as the bootrom left it */
static unsigned s_div;      /* QMI CLKDIV after flash_clock_limit() */

static unsigned clkdiv_of(uint32_t timing) {
    unsigned div = (timing & QMI_M0_TIMING_CLKDIV_BITS) >> QMI_M0_TIMING_CLKDIV_LSB;
    return div ? div : 256u; /* CLKDIV = 0 means 256 */
}

/*
 * Runs before the SDK raises clk_sys (PICO_RUNTIME_INIT_CLOCKS is "00500"), after .data and
 * .bss are set up. CLKDIV may change while the QMI is in use (RP2350 datasheet, QMI
 * M0_TIMING); only CLKDIV changes here. After raising it, one uncached flash read and the
 * barriers make sure the new divisor is in effect before the clock goes up. Kept in RAM so
 * no instruction fetch from flash is in flight during the change.
 */
static void __no_inline_not_in_flash_func(flash_clock_limit)(void) {
    uint32_t timing = qmi_hw->m[0].timing;
    unsigned need = (SYS_CLK_HZ + FLASH_MAX_HZ - 1u) / FLASH_MAX_HZ;
    s_div_boot = clkdiv_of(timing);
    s_div = s_div_boot;
    if (s_div < need) {
        qmi_hw->m[0].timing = (timing & ~QMI_M0_TIMING_CLKDIV_BITS) |
                              ((uint32_t)need << QMI_M0_TIMING_CLKDIV_LSB);
        (void)*(volatile uint32_t *)XIP_NOCACHE_NOALLOC_BASE;
        __dsb();
        __isb();
        s_div = need;
    }
}
PICO_RUNTIME_INIT_FUNC_HW(flash_clock_limit, "00450");

void clock_report(void) {
    unsigned sys_khz = (unsigned)(clock_get_hz(clk_sys) / 1000u);
    unsigned peri_khz = (unsigned)(clock_get_hz(clk_peri) / 1000u);
    unsigned v = (unsigned)vreg_get_voltage();
    unsigned mv = v <= (unsigned)VREG_VOLTAGE_1_30 ? 550u + 50u * v : 0u;
    unsigned flash_khz = sys_khz / s_div;
    printf("clock: sys %u.%03u MHz, peri %u.%03u MHz, core ", sys_khz / 1000u, sys_khz % 1000u,
           peri_khz / 1000u, peri_khz % 1000u);
    if (mv) {
        printf("%u.%02u V", mv / 1000u, (mv % 1000u) / 10u);
    } else {
        printf("vreg code %u", v);
    }
    printf(", flash %u.%03u MHz (divisor %u, %u at boot)\n", flash_khz / 1000u,
           flash_khz % 1000u, s_div, s_div_boot);
}
