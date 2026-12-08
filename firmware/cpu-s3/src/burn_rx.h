/*
 * HALTZ CPU: receive a program image from the PC for the burner (tools/hzburn.py).
 *
 * The PC sends one line on the S3's console port: "HZB1:" then the image (header + body) as
 * hex, then a newline. The bring-up loop feeds every key byte here while a line is coming
 * (it starts at 'H', which is no bring-up key), then writes the image to the card in the slot
 * and answers with one line starting "burn: ", which the tool waits for.
 * Portable C (PC test in firmware/cpu-s3/test/test_cart.c).
 */
#ifndef HALTZ_CPU_BURN_RX_H
#define HALTZ_CPU_BURN_RX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cart_card.h"

#define BURN_RX_MAGIC "HZB1:"

typedef enum {
    BURN_RX_IGNORED, /* not part of a burn line: the caller handles the byte as a key */
    BURN_RX_MORE,    /* taken; the line goes on */
    BURN_RX_DONE,    /* a whole, intact image is in image[0..len) */
    BURN_RX_ERROR,   /* a burn line, but broken (odd hex, too long, not an image) */
} burn_rx_result_t;

typedef struct {
    size_t matched;               /* characters of BURN_RX_MAGIC seen */
    bool in_hex;
    int hi;                       /* first hex digit of a byte, -1: none */
    bool bad;
    size_t len;
    uint8_t image[CART_IMAGE_MAX];
} burn_rx_t;

void burn_rx_init(burn_rx_t *r);
/* True while a line is coming (every byte must go to burn_rx_feed then). */
bool burn_rx_active(const burn_rx_t *r);
burn_rx_result_t burn_rx_feed(burn_rx_t *r, int c);

#endif /* HALTZ_CPU_BURN_RX_H */
