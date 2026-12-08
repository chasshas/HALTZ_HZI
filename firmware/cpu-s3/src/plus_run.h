/*
 * HALTZ CPU: the HZI+ front screen (docs/hziplus-v1.md section 2): the launcher on the TFT /
 * HDMI, the keyboard driving it and the programs. Takes the place of the bring-up screen
 * (gpu_bringup.c) in the plus build.
 */
#ifndef HALTZ_CPU_PLUS_RUN_H
#define HALTZ_CPU_PLUS_RUN_H

#ifdef __cplusplus
extern "C" {
#endif

/* gpu_start(), io_start(), vm_start() and con_start() ran in app_main. Never returns. */
void plus_run(void);

#ifdef __cplusplus
}
#endif

#endif /* HALTZ_CPU_PLUS_RUN_H */
