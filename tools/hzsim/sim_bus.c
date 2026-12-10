/*
 * hzsim: the HZI+ bus knob (haltz/linkrate.h). At FAST the links take no time, as before. At
 * SLOW and VISIBLE every frame takes its real time on its wire: each link is one wire that
 * sends one frame after the other, so a frame waits for the ones before it. The VM's drawing
 * and sound calls wait until their frame has arrived (what the S3 driver does when its buffers
 * are full); keys from the Bluetooth keyboard arrive at the S3 after the I/O link (the radio
 * part isn't slowed by the bus knob). The wires' current bits are kept for the LEDs under the screen.
 *
 * The launcher's own drawing (the main thread) doesn't wait: the window must stay alive.
 */
#include <pthread.h>
#include <string.h>

#include "haltz/linkrate.h"
#include "haltz/packet.h"
#include "sim.h"

#define WIRE_LOG 32 /* frames remembered per wire, for the LEDs */

typedef struct {
    uint32_t start_ms, end_ms; /* on the wire */
    uint16_t n;
    uint8_t bytes[HALTZ_MAX_FRAME];
} wire_frame_t;

typedef struct {
    uint32_t busy_until; /* ms: the last frame is out by then */
    wire_frame_t log[WIRE_LOG];
    unsigned next;
} wire_t;

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static uint8_t s_knob = 255;
static haltz_bus_rate_t s_rate;
static bool s_rate_ok;
static wire_t s_wires[SIM_BUS_WIRES];
static uint64_t s_bytes[SIM_BUS_WIRES];

static const bool k_spi[SIM_BUS_WIRES] = {true, false, false};

static haltz_bus_rate_t rate_locked(void) {
    if (!s_rate_ok) {
        s_rate = haltz_bus_rate(s_knob);
        s_rate_ok = true;
    }
    return s_rate;
}

void sim_bus_set_knob(uint8_t knob) {
    pthread_mutex_lock(&s_lock);
    s_knob = knob;
    s_rate_ok = false;
    pthread_mutex_unlock(&s_lock);
}

uint8_t sim_bus_knob(void) {
    return s_knob;
}

haltz_bus_rate_t sim_bus_rate(void) {
    pthread_mutex_lock(&s_lock);
    haltz_bus_rate_t r = rate_locked();
    pthread_mutex_unlock(&s_lock);
    return r;
}

uint32_t sim_bus_send(int wire, uint8_t type, const uint8_t *payload, size_t len,
                      uint32_t not_before_ms) {
    uint32_t now = sim_ms();
    if (not_before_ms < now) {
        not_before_ms = now;
    }
    pthread_mutex_lock(&s_lock);
    haltz_bus_rate_t r = rate_locked();
    if (r.mode == HALTZ_LINK_FAST) {
        pthread_mutex_unlock(&s_lock);
        return not_before_ms; /* microseconds: nothing to see or wait for */
    }
    wire_t *w = &s_wires[wire];
    wire_frame_t *f = &w->log[w->next++ % WIRE_LOG];
    size_t n = 0;
    if (haltz_frame_encode(type, payload, len, f->bytes, sizeof f->bytes, &n) != HALTZ_OK) {
        n = len + HALTZ_FRAME_OVERHEAD;
        memset(f->bytes, 0, sizeof f->bytes);
    }
    f->n = (uint16_t)n;
    uint32_t bps = k_spi[wire] ? r.spi_hz : r.uart_baud;
    f->start_ms = w->busy_until > not_before_ms ? w->busy_until : not_before_ms;
    f->end_ms = f->start_ms + haltz_link_send_ms(bps, (uint32_t)n, k_spi[wire]);
    w->busy_until = f->end_ms;
    s_bytes[wire] += n;
    uint32_t arrive = f->end_ms;
    pthread_mutex_unlock(&s_lock);
    return arrive;
}

int sim_bus_level(int wire, uint32_t now_ms) {
    pthread_mutex_lock(&s_lock);
    haltz_bus_rate_t r = rate_locked();
    int level = 1; /* idle: a UART line and SPI's MOSI rest high */
    if (r.mode != HALTZ_LINK_FAST) {
        const wire_t *w = &s_wires[wire];
        for (int i = 0; i < WIRE_LOG; i++) {
            const wire_frame_t *f = &w->log[i];
            if (f->n == 0 || (int32_t)(now_ms - f->start_ms) < 0 ||
                (int32_t)(now_ms - f->end_ms) >= 0) {
                continue;
            }
            bool spi = k_spi[wire];
            uint32_t bps = spi ? r.spi_hz : r.uart_baud;
            uint64_t bit = (uint64_t)(now_ms - f->start_ms) * bps / 1000u;
            unsigned per = spi ? 8u : 10u;
            unsigned byte = (unsigned)(bit / per), b = (unsigned)(bit % per);
            if (byte >= f->n) {
                break;
            }
            uint8_t v = f->bytes[byte];
            if (spi) {
                level = (v >> (7 - b)) & 1; /* MSB first */
            } else {
                level = b == 0 ? 0 : (b == 9 ? 1 : (v >> (b - 1)) & 1); /* start, LSB first, stop */
            }
            break;
        }
    }
    pthread_mutex_unlock(&s_lock);
    return level;
}

uint32_t sim_bus_busy_until(int wire) {
    pthread_mutex_lock(&s_lock);
    uint32_t t = s_wires[wire].busy_until;
    pthread_mutex_unlock(&s_lock);
    return t;
}
