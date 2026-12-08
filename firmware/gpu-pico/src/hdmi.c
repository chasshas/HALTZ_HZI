#include "hdmi.h"

#include <string.h>

#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/structs/bus_ctrl.h"
#include "hardware/structs/hstx_ctrl.h"
#include "hardware/structs/hstx_fifo.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"

#include "board_pins.h"

#if HALTZ_GPU_WIRING != 2
#error "HDMI needs wiring 2 (GP12-GP19 free for HSTX)"
#endif

/* ---- mode: 640 x 480 at 60 Hz (VESA DMT), negative syncs ---------------------------------- */
#define H_FRONT  16
#define H_SYNC   96
#define H_BACK   48
#define H_ACTIVE 640
#define V_FRONT  10
#define V_SYNC   2
#define V_BACK   33
#define V_ACTIVE 480
#define V_BLANK  (V_FRONT + V_SYNC + V_BACK) /* 45: the first visible line */
#define V_TOTAL  (V_BLANK + V_ACTIVE)        /* 525 */

/* TMDS control symbols (10 bits): CTRL_{V}{H} with VSYNC = C1, HSYNC = C0 on lane 0 (blue). */
#define TMDS_CTRL_00 0x354u
#define TMDS_CTRL_01 0x0ABu
#define TMDS_CTRL_10 0x154u
#define TMDS_CTRL_11 0x2ABu
/* One raw word = lane 0 in bits 9:0, lane 1 in 19:10, lane 2 in 29:20. Lanes 1 and 2 send
 * CTRL_00 during blanking. Syncs are active low, so "sync off" is level 1. */
#define LANES12 ((TMDS_CTRL_00 << 10) | (TMDS_CTRL_00 << 20))
#define SYNC_V0_H0 (TMDS_CTRL_00 | LANES12)
#define SYNC_V0_H1 (TMDS_CTRL_01 | LANES12)
#define SYNC_V1_H0 (TMDS_CTRL_10 | LANES12)
#define SYNC_V1_H1 (TMDS_CTRL_11 | LANES12)

/* HSTX command expander: command in bits 15:12, count in 11:0. */
#define CMD_RAW_REPEAT (0x1u << 12)
#define CMD_TMDS       (0x2u << 12)
#define CMD_NOP        (0xFu << 12)

/* Command lists. Each is at least as long as the HSTX FIFO (8 words), so a list's DMA can't
 * finish long before the line is under way and run ahead of the interrupt that queues the
 * next one. */
static uint32_t s_list_blank[] = {
    CMD_RAW_REPEAT | H_FRONT, SYNC_V1_H1,
    CMD_RAW_REPEAT | H_SYNC, SYNC_V1_H0,
    CMD_RAW_REPEAT | (H_BACK + H_ACTIVE), SYNC_V1_H1,
    CMD_NOP, CMD_NOP,
};
static uint32_t s_list_vsync[] = {
    CMD_RAW_REPEAT | H_FRONT, SYNC_V0_H1,
    CMD_RAW_REPEAT | H_SYNC, SYNC_V0_H0,
    CMD_RAW_REPEAT | (H_BACK + H_ACTIVE), SYNC_V0_H1,
    CMD_NOP, CMD_NOP,
};
static uint32_t s_list_active[] = {
    CMD_RAW_REPEAT | H_FRONT, SYNC_V1_H1, CMD_NOP,
    CMD_RAW_REPEAT | H_SYNC, SYNC_V1_H0, CMD_NOP,
    CMD_RAW_REPEAT | H_BACK, SYNC_V1_H1,
    CMD_TMDS | H_ACTIVE, /* then the pixels: HDMI_PIC_W words, each one pixel twice */
};
#define LIST_LEN(l) (sizeof(l) / sizeof((l)[0]))

/* ---- state (shared with the interrupt) ---------------------------------------------------- */
static uint32_t s_line[2][HDMI_PIC_W];   /* RGB565 pixel in both halves of each word */
static uint32_t s_pal32[256];            /* palette as doubled pixels, in use */
static uint16_t s_pal_next[256];         /* hdmi_show's palette, taken at the next swap */
static const uint8_t *s_frame;           /* in use */
static const uint8_t *volatile s_frame_next;
static volatile bool s_pal_pending;
static spin_lock_t *s_lock;

static uint s_ch[2];          /* the two DMA channels, chained to each other */
static uint s_next_ch;        /* the channel whose transfer ends next */
static unsigned s_v;          /* output line of the next item to queue */
static bool s_list_queued;    /* visible line: its command list is queued, pixels next */
static volatile hdmi_stats_t s_stats;

/* One picture row through the palette: about 3 cycles per pixel. */
static void __not_in_flash_func(expand_row)(uint32_t *dst, const uint8_t *src) {
    const uint32_t *pal = s_pal32;
    const uint32_t *src4 = (const uint32_t *)src; /* rows are 320 bytes: 4-byte aligned */
    for (int i = 0; i < HDMI_PIC_W / 4; i++) {
        uint32_t w = src4[i];
        dst[0] = pal[w & 0xFFu];
        dst[1] = pal[(w >> 8) & 0xFFu];
        dst[2] = pal[(w >> 16) & 0xFFu];
        dst[3] = pal[w >> 24];
        dst += 4;
    }
}

static void __not_in_flash_func(load_palette)(const uint16_t *pal) {
    for (int i = 0; i < 256; i++) {
        s_pal32[i] = (uint32_t)pal[i] * 0x00010001u;
    }
}

/* Frame boundary (the last row is already in its line buffer): take hdmi_show's changes,
 * then prepare row 0 of the next frame. */
static void __not_in_flash_func(frame_end)(void) {
    s_stats.frames++;
    spin_lock_unsafe_blocking(s_lock);
    const uint8_t *next = s_frame_next;
    bool swapped = false;
    if (next != NULL && next != s_frame) {
        s_frame = next;
        swapped = true;
    }
    if (s_pal_pending) {
        load_palette(s_pal_next);
        s_pal_pending = false;
        swapped = true;
    }
    spin_unlock_unsafe(s_lock);
    if (swapped) {
        s_stats.swaps++;
    }
    expand_row(s_line[0], s_frame);
}

static inline void queue(uint ch, const uint32_t *addr, uint32_t words) {
    dma_channel_hw_t *c = &dma_hw->ch[ch];
    c->read_addr = (uintptr_t)addr;
    c->transfer_count = words; /* mode bits 0: normal */
}

/*
 * Queue the item after the one running now on the channel that just finished. Items: one
 * command list per blank line; per visible line a command list, then its pixels. Row r is
 * shown on lines 2r and 2r + 1 from line buffer r & 1; row r + 1 is prepared while row r's
 * second line is queued, when nothing reads its buffer any more (its last reader, row r - 1,
 * ended two items ago).
 */
static void __not_in_flash_func(queue_next)(uint ch) {
    if (s_v < V_BLANK) {
        bool vsync = s_v >= V_FRONT && s_v < V_FRONT + V_SYNC;
        if (vsync) {
            queue(ch, s_list_vsync, LIST_LEN(s_list_vsync));
        } else {
            queue(ch, s_list_blank, LIST_LEN(s_list_blank));
        }
        s_v++;
        return;
    }
    if (!s_list_queued) {
        queue(ch, s_list_active, LIST_LEN(s_list_active));
        s_list_queued = true;
        return;
    }
    unsigned line = s_v - V_BLANK, row = line >> 1;
    queue(ch, s_line[row & 1u], HDMI_PIC_W);
    s_list_queued = false;
    s_v++;
    if (line & 1u) {
        if (row + 1 < HDMI_PIC_H) {
            expand_row(s_line[(row + 1) & 1u], s_frame + (row + 1) * HDMI_PIC_W);
        }
    }
    if (s_v == V_TOTAL) {
        s_v = 0;
        frame_end();
    }
}

static void __not_in_flash_func(dma_irq)(void) {
    uint32_t t0 = time_us_32();
    if (hstx_fifo_hw->stat & HSTX_FIFO_STAT_EMPTY_BITS) {
        s_stats.fifo_empty++;
    }
    while (dma_hw->ints1 & (1u << s_ch[s_next_ch])) {
        uint ch = s_ch[s_next_ch];
        dma_hw->ints1 = 1u << ch;
        queue_next(ch);
        s_next_ch ^= 1u;
    }
    s_stats.irqs++;
    uint32_t us = time_us_32() - t0 + 1u;
    if (us > s_stats.irq_max_us) {
        s_stats.irq_max_us = us;
    }
}

/* ---- setup -------------------------------------------------------------------------------- */

/* p / n: the pair's pins; lane 0-2 = TMDS data lane, 3 = clock. */
static void set_pair(unsigned p, unsigned n, unsigned lane) {
    uint32_t v;
    if (lane == 3) {
        v = HSTX_CTRL_BIT0_CLK_BITS;
    } else {
        /* Two bits per HSTX clock (DDR): first lane bit 2k, then 2k + 1. */
        v = ((lane * 10u) << HSTX_CTRL_BIT0_SEL_P_LSB) |
            ((lane * 10u + 1u) << HSTX_CTRL_BIT0_SEL_N_LSB);
    }
    hstx_ctrl_hw->bit[p - 12u] = v;
    hstx_ctrl_hw->bit[n - 12u] = v | HSTX_CTRL_BIT0_INV_BITS;
}

void hdmi_set_drive(unsigned strength, bool fast_slew) {
    static const unsigned pins[] = {PIN_HDMI_D0P, PIN_HDMI_D0N, PIN_HDMI_CKP, PIN_HDMI_CKN,
                                    PIN_HDMI_D2P, PIN_HDMI_D2N, PIN_HDMI_D1P, PIN_HDMI_D1N};
    for (unsigned i = 0; i < 8; i++) {
        gpio_set_drive_strength(pins[i], (enum gpio_drive_strength)(strength & 3u));
        gpio_set_slew_rate(pins[i], fast_slew ? GPIO_SLEW_RATE_FAST : GPIO_SLEW_RATE_SLOW);
    }
}

bool hdmi_init(const uint8_t *frame, const uint16_t *palette) {
    if (clock_get_hz(clk_sys) != 252000000u) {
        return false; /* 640 x 480 needs clk_hstx = 126 MHz exactly */
    }
    int c0 = dma_claim_unused_channel(false), c1 = dma_claim_unused_channel(false);
    if (c0 < 0 || c1 < 0) {
        return false;
    }
    s_ch[0] = (uint)c0;
    s_ch[1] = (uint)c1;
    s_lock = spin_lock_init(spin_lock_claim_unused(true));
    s_frame = frame;
    s_frame_next = frame;
    load_palette(palette);

    /* clk_hstx = 126 MHz: 5 clocks per pixel at 2 bits per clock = one 10-bit TMDS symbol. */
    clock_configure_int_divider(clk_hstx, 0, CLOCKS_CLK_HSTX_CTRL_AUXSRC_VALUE_CLK_SYS,
                                clock_get_hz(clk_sys), 2);

    /* TMDS from RGB565: lane 2 (red) bits 15:11, lane 1 (green) 10:5, lane 0 (blue) 4:0.
     * Each lane takes its NBITS + 1 bits from bits 7 down after rotating right by ROT. */
    hstx_ctrl_hw->expand_tmds = (4u << HSTX_CTRL_EXPAND_TMDS_L2_NBITS_LSB) |
                                (8u << HSTX_CTRL_EXPAND_TMDS_L2_ROT_LSB) |
                                (5u << HSTX_CTRL_EXPAND_TMDS_L1_NBITS_LSB) |
                                (3u << HSTX_CTRL_EXPAND_TMDS_L1_ROT_LSB) |
                                (4u << HSTX_CTRL_EXPAND_TMDS_L0_NBITS_LSB) |
                                (29u << HSTX_CTRL_EXPAND_TMDS_L0_ROT_LSB);
    /* Pixels: two 16-bit halves per word (the same pixel twice). Raw words: one per symbol. */
    hstx_ctrl_hw->expand_shift = (2u << HSTX_CTRL_EXPAND_SHIFT_ENC_N_SHIFTS_LSB) |
                                 (16u << HSTX_CTRL_EXPAND_SHIFT_ENC_SHIFT_LSB) |
                                 (1u << HSTX_CTRL_EXPAND_SHIFT_RAW_N_SHIFTS_LSB) |
                                 (0u << HSTX_CTRL_EXPAND_SHIFT_RAW_SHIFT_LSB);
    hstx_ctrl_hw->csr = 0;
    hstx_ctrl_hw->csr = HSTX_CTRL_CSR_EXPAND_EN_BITS | (5u << HSTX_CTRL_CSR_CLKDIV_LSB) |
                        (5u << HSTX_CTRL_CSR_N_SHIFTS_LSB) | (2u << HSTX_CTRL_CSR_SHIFT_LSB) |
                        HSTX_CTRL_CSR_EN_BITS;

    set_pair(PIN_HDMI_CKP, PIN_HDMI_CKN, 3);
    set_pair(PIN_HDMI_D0P, PIN_HDMI_D0N, 0);
    set_pair(PIN_HDMI_D1P, PIN_HDMI_D1N, 1);
    set_pair(PIN_HDMI_D2P, PIN_HDMI_D2N, 2);
    for (unsigned pin = 12; pin <= 19; pin++) {
        gpio_set_function(pin, GPIO_FUNC_HSTX);
    }

    /* DMA: two channels in turn, each chained to the other, paced by the HSTX FIFO. */
    for (int i = 0; i < 2; i++) {
        dma_channel_config cfg = dma_channel_get_default_config(s_ch[i]);
        channel_config_set_transfer_data_size(&cfg, DMA_SIZE_32);
        channel_config_set_read_increment(&cfg, true);
        channel_config_set_write_increment(&cfg, false);
        channel_config_set_dreq(&cfg, DREQ_HSTX);
        channel_config_set_chain_to(&cfg, s_ch[i ^ 1]);
        dma_channel_configure(s_ch[i], &cfg, &hstx_fifo_hw->fifo, s_list_blank,
                              LIST_LEN(s_list_blank), false);
    }
    /* Lines 0 and 1 are queued now; the interrupt queues from line 2 on. */
    s_v = 2;
    s_next_ch = 0;
    s_list_queued = false;
    expand_row(s_line[0], s_frame);
    bus_ctrl_hw->priority = BUSCTRL_BUS_PRIORITY_DMA_W_BITS | BUSCTRL_BUS_PRIORITY_DMA_R_BITS;
    dma_hw->ints1 = (1u << s_ch[0]) | (1u << s_ch[1]);
    dma_channel_set_irq1_enabled(s_ch[0], true);
    dma_channel_set_irq1_enabled(s_ch[1], true);
    irq_set_exclusive_handler(DMA_IRQ_1, dma_irq);
    irq_set_priority(DMA_IRQ_1, 0); /* highest: a late line is a broken picture */
    irq_set_enabled(DMA_IRQ_1, true);
    dma_channel_start(s_ch[0]);
    return true;
}

void hdmi_show(const uint8_t *frame, const uint16_t *palette) {
    uint32_t save = spin_lock_blocking(s_lock);
    if (frame != NULL) {
        s_frame_next = frame;
    }
    if (palette != NULL) {
        memcpy(s_pal_next, palette, sizeof(s_pal_next));
        s_pal_pending = true;
    }
    spin_unlock(s_lock, save);
}

void hdmi_wait_vblank(void) {
    uint32_t f = s_stats.frames;
    while (s_stats.frames == f) {
        tight_loop_contents();
    }
}

void hdmi_get_stats(hdmi_stats_t *out) {
    uint32_t save = save_and_disable_interrupts();
    out->frames = s_stats.frames;
    out->irqs = s_stats.irqs;
    out->irq_max_us = s_stats.irq_max_us;
    out->fifo_empty = s_stats.fifo_empty;
    out->swaps = s_stats.swaps;
    restore_interrupts(save);
}
