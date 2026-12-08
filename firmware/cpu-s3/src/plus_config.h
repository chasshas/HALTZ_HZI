/*
 * HALTZ CPU: build switches for HZI+, the exhibition build (docs/hziplus-v1.md).
 * PlatformIO env `cpu_plus` and hzsim set -DHALTZ_PLUS=1; the original HZI build sets nothing.
 */
#ifndef HALTZ_CPU_PLUS_CONFIG_H
#define HALTZ_CPU_PLUS_CONFIG_H

#ifndef HALTZ_PLUS
#define HALTZ_PLUS 0
#endif

/* Programs not started from a card keep their save area (SAVE_READ / SAVE_WRITE, 96 bytes)
 * in flash, one NVS entry per program title (save_store.h). */
#ifndef HALTZ_FLASH_SAVES
#define HALTZ_FLASH_SAVES HALTZ_PLUS
#endif

#endif /* HALTZ_CPU_PLUS_CONFIG_H */
