/* PC unit tests for haltz_proto. No framework: each CHECK prints on failure; exit code = fails. */
#include <stdio.h>
#include <string.h>

#include "haltz/board_ids.h"
#include "haltz/cart.h"
#include "haltz/crc16.h"
#include "haltz/crc8.h"
#include "haltz/gpu.h"
#include "haltz/gpu_msgs.h"
#include "haltz/io.h"
#include "haltz/io_msgs.h"
#include "haltz/leds_plus.h"
#include "haltz/linkrate.h"
#include "haltz/softlink.h"
#include "haltz/msgs.h"
#include "haltz/packet.h"
#include "haltz/plustest.h"
#include "haltz/proto.h"
#include "haltz/speed.h"
#include "haltz/vm.h"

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

/* Collected decoder output for one test. */
typedef struct {
    int frames;
    int crc_errors;
    haltz_frame_t last[8];
} events_t;

static void on_result(haltz_decoder_t *d, haltz_dec_result_t r, events_t *ev) {
    for (; r != HALTZ_DEC_NEED_MORE; r = haltz_decoder_poll(d)) {
        if (r == HALTZ_DEC_FRAME) {
            if (ev->frames < 8) {
                ev->last[ev->frames] = *haltz_decoder_frame(d);
            }
            ev->frames++;
        } else if (r == HALTZ_DEC_CRC_ERROR) {
            ev->crc_errors++;
        }
    }
}

static void feed_all(haltz_decoder_t *d, const uint8_t *buf, size_t n, events_t *ev) {
    for (size_t i = 0; i < n; i++) {
        on_result(d, haltz_decoder_feed(d, buf[i]), ev);
    }
}

static size_t make_frame(uint8_t type, const uint8_t *payload, size_t len, uint8_t *out) {
    size_t n = 0;
    haltz_err_t err = haltz_frame_encode(type, payload, len, out, HALTZ_MAX_FRAME, &n);
    CHECK(err == HALTZ_OK);
    return n;
}

static int same_frame(const haltz_frame_t *f, uint8_t type, const uint8_t *payload, size_t len) {
    return f->type == type && f->len == len && (len == 0 || memcmp(f->payload, payload, len) == 0);
}

/* ---------------------------------------------------------------------------------------- */

static void test_crc8_vector(void) {
    const uint8_t check[] = "123456789";
    CHECK(haltz_crc8(check, 9) == HALTZ_CRC8_CHECK);
    CHECK(haltz_crc8(check, 9) == 0xF4);
    CHECK(haltz_crc8(NULL, 0) == 0x00);
    /* Byte-wise update gives the same result as the buffer version. */
    uint8_t crc = HALTZ_CRC8_INIT;
    for (int i = 0; i < 9; i++) {
        crc = haltz_crc8_update(crc, check[i]);
    }
    CHECK(crc == 0xF4);
    /* Single byte 0x01 with poly 0x07 -> 0x07. */
    const uint8_t one = 0x01;
    CHECK(haltz_crc8(&one, 1) == 0x07);
}

static void test_msg_tables(void) {
    CHECK(HALTZ_MSG_COUNT == 48); /* 50 with the HZI+ keyboard link (KB_KEYS, KB_STATUS), removed */
    CHECK(HALTZ_MSG_HELLO == 0x01 && HALTZ_MSG_ACK == 0x02 && HALTZ_MSG_NAK == 0x03);
    CHECK(HALTZ_MSG_HELLO_LEN == 7 && HALTZ_MSG_ACK_LEN == 1 && HALTZ_MSG_NAK_LEN == 2);
    CHECK(HALTZ_MSG_HELLO_MIN_LEN == 7 && HALTZ_MSG_HELLO_MAX_LEN == 7);
    CHECK(strcmp(haltz_msg_name(0x01), "HELLO") == 0);
    CHECK(strcmp(haltz_msg_name(0x03), "NAK") == 0);
    CHECK(strcmp(haltz_msg_name(0x7E), "?") == 0);
    CHECK(haltz_msg_min_len(0x02) == 1 && haltz_msg_max_len(0x02) == 1);
    CHECK(haltz_msg_min_len(0x00) == -1 && haltz_msg_max_len(0x00) == -1);
    CHECK(haltz_msg_check(HALTZ_MSG_HELLO, 7) == HALTZ_OK);
    CHECK(haltz_msg_check(HALTZ_MSG_HELLO, 6) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_msg_check(HALTZ_MSG_HELLO, 8) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_msg_check(0xEE, 0) == HALTZ_ERR_UNKNOWN_TYPE);
    CHECK(HALTZ_BOARD_CPU == 1 && HALTZ_BOARD_IO == 2 && HALTZ_BOARD_GPU == 3);
}

/* GPU link messages (docs/gpu-protocol-v1.md section 4). */
static void test_gpu_msg_table(void) {
    /* Every GPU_* message sits in the GPU range, everything else in the common range. */
    for (int i = 0; i < HALTZ_MSG_COUNT; i++) {
        int is_gpu = strncmp(haltz_msg_names[i], "GPU_", 4) == 0;
        int is_io = strncmp(haltz_msg_names[i], "IO_", 3) == 0;
        if (is_gpu) {
            CHECK(haltz_msg_ids[i] >= 0x10 && haltz_msg_ids[i] <= 0x3F);
        } else if (is_io) {
            CHECK(haltz_msg_ids[i] >= 0x40 && haltz_msg_ids[i] <= 0x6F);
        } else {
            CHECK(haltz_msg_ids[i] >= 0x01 && haltz_msg_ids[i] <= 0x0F);
        }
        CHECK(haltz_msg_ids[i] < 0x70 || haltz_msg_ids[i] > 0x7F); /* the old keyboard link's */
    }

    /* Variable-length messages: MAX_LEN = header + the most elements that fit in 255. */
    CHECK(HALTZ_MSG_GPU_PALETTE_MAX_LEN == 1 + 2 * 127);
    CHECK(HALTZ_MSG_GPU_TEXT_PUT_MAX_LEN == 4 + 251);
    CHECK(HALTZ_MSG_GPU_FONT_LOAD_MIN_LEN == 1 + HALTZ_GPU_GLYPH_BYTES);
    CHECK(HALTZ_MSG_GPU_FONT_LOAD_MAX_LEN == 1 + 31 * HALTZ_GPU_GLYPH_BYTES);
    CHECK(HALTZ_MSG_GPU_TILE_PUT_MAX_LEN == 2 + 2 * 126);
    CHECK(HALTZ_MSG_GPU_BMP_PIXELS_MAX_LEN == 4 + 251);
    CHECK(HALTZ_MSG_GPU_PATTERN_LOAD_LEN == 1 + HALTZ_GPU_PATTERN_BYTES);

    /* Fixed sizes from the summary table. */
    CHECK(HALTZ_MSG_GPU_INIT_LEN == 0 && HALTZ_MSG_GPU_PRESENT_LEN == 2);
    CHECK(HALTZ_MSG_GPU_SPRITE_SET_LEN == 7 && HALTZ_MSG_GPU_BMP_COPY_LEN == 12);
    CHECK(HALTZ_MSG_GPU_STATUS_LEN == 22);

    /* Range checks. */
    CHECK(haltz_msg_check(HALTZ_MSG_GPU_TEXT_PUT, 4) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_msg_check(HALTZ_MSG_GPU_TEXT_PUT, 5) == HALTZ_OK);
    CHECK(haltz_msg_check(HALTZ_MSG_GPU_TEXT_PUT, 255) == HALTZ_OK);
    CHECK(haltz_msg_check(HALTZ_MSG_GPU_FONT_LOAD, 250) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_msg_check(HALTZ_MSG_GPU_INIT, 0) == HALTZ_OK);
    CHECK(haltz_msg_check(HALTZ_MSG_GPU_INIT, 1) == HALTZ_ERR_BAD_LEN);
    CHECK(strcmp(haltz_msg_name(0x3F), "GPU_STATUS") == 0);

    /* Constants. */
    CHECK(HALTZ_GPU_TEXT_COLS * HALTZ_GPU_GLYPH_SIZE == HALTZ_GPU_SCREEN_W);
    CHECK(HALTZ_GPU_TEXT_ROWS * HALTZ_GPU_GLYPH_SIZE == HALTZ_GPU_SCREEN_H);
    CHECK(HALTZ_GPU_MAP_PX == 512);
    CHECK(HALTZ_GPU_RGB565(255, 255, 255) == 0xFFFF && HALTZ_GPU_RGB565(255, 0, 0) == 0xF800);
    CHECK(HALTZ_GPU_RGB565(0, 255, 0) == 0x07E0 && HALTZ_GPU_RGB565(0, 0, 255) == 0x001F);
    CHECK(HALTZ_GPU_TILE(0xAB, 5, HALTZ_GPU_TILE_VFLIP) == 0x25AB);
    CHECK((HALTZ_GPU_TILE(0xFF, 0xF, 0xFFFF) & HALTZ_GPU_TILE_RESERVED) == 0);
}

static void test_hello_roundtrip(void) {
    haltz_hello_t in = {.board_id = HALTZ_BOARD_GPU, .proto_version = 0x1234};
    CHECK(haltz_git_hash_parse("1a2B3c4d", in.git_hash) == HALTZ_OK);
    CHECK(in.git_hash[0] == 0x1a && in.git_hash[3] == 0x4d);

    uint8_t buf[HALTZ_MSG_HELLO_LEN];
    CHECK(haltz_hello_pack(&in, buf, sizeof(buf)) == HALTZ_OK);
    /* Exact wire bytes: board, version little-endian, hash bytes in order. */
    const uint8_t expect[] = {0x03, 0x34, 0x12, 0x1a, 0x2b, 0x3c, 0x4d};
    CHECK(memcmp(buf, expect, sizeof(expect)) == 0);

    haltz_hello_t out;
    memset(&out, 0xEE, sizeof(out));
    CHECK(haltz_hello_unpack(&out, buf, sizeof(buf)) == HALTZ_OK);
    CHECK(out.board_id == in.board_id);
    CHECK(out.proto_version == in.proto_version);
    CHECK(memcmp(out.git_hash, in.git_hash, 4) == 0);

    char hex[9];
    haltz_git_hash_format(out.git_hash, hex);
    CHECK(strcmp(hex, "1a2b3c4d") == 0);

    CHECK(haltz_hello_pack(&in, buf, 6) == HALTZ_ERR_NO_SPACE);
    CHECK(haltz_hello_unpack(&out, buf, 6) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_hello_unpack(&out, buf, 8) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_hello_pack(NULL, buf, sizeof(buf)) == HALTZ_ERR_ARG);

    uint8_t h[4];
    CHECK(haltz_git_hash_parse("00000000", h) == HALTZ_OK && h[0] == 0 && h[3] == 0);
    CHECK(haltz_git_hash_parse("1234", h) == HALTZ_ERR_BAD_VALUE);
    CHECK(haltz_git_hash_parse("1234567g", h) == HALTZ_ERR_BAD_VALUE);
}

static void test_ack_nak_roundtrip(void) {
    uint8_t buf[2];
    haltz_ack_t ack = {.type = HALTZ_MSG_HELLO}, ack2 = {0};
    CHECK(haltz_ack_pack(&ack, buf, sizeof(buf)) == HALTZ_OK && buf[0] == 0x01);
    CHECK(haltz_ack_unpack(&ack2, buf, HALTZ_MSG_ACK_LEN) == HALTZ_OK && ack2.type == 0x01);

    haltz_nak_t nak = {.type = HALTZ_MSG_HELLO, .error = HALTZ_ERR_VERSION}, nak2 = {0};
    CHECK(haltz_nak_pack(&nak, buf, sizeof(buf)) == HALTZ_OK);
    CHECK(buf[0] == 0x01 && buf[1] == HALTZ_ERR_VERSION);
    CHECK(haltz_nak_unpack(&nak2, buf, 2) == HALTZ_OK);
    CHECK(nak2.type == nak.type && nak2.error == nak.error);
}

static void test_encode_then_decode(void) {
    haltz_hello_t hello = {.board_id = HALTZ_BOARD_CPU, .proto_version = HALTZ_PROTO_VERSION,
                           .git_hash = {0xde, 0xad, 0xbe, 0xef}};
    uint8_t payload[HALTZ_MSG_HELLO_LEN];
    CHECK(haltz_hello_pack(&hello, payload, sizeof(payload)) == HALTZ_OK);

    uint8_t frame[HALTZ_MAX_FRAME];
    size_t n = make_frame(HALTZ_MSG_HELLO, payload, sizeof(payload), frame);
    CHECK(n == 7 + HALTZ_FRAME_OVERHEAD);
    CHECK(frame[0] == HALTZ_SYNC && frame[1] == HALTZ_MSG_HELLO && frame[2] == 7);
    CHECK(frame[n - 1] == haltz_crc8(&frame[1], n - 2));

    haltz_decoder_t d;
    haltz_decoder_init(&d);
    events_t ev = {0};
    feed_all(&d, frame, n, &ev);
    CHECK(ev.frames == 1 && ev.crc_errors == 0);
    CHECK(same_frame(&ev.last[0], HALTZ_MSG_HELLO, payload, sizeof(payload)));

    haltz_hello_t back;
    CHECK(haltz_msg_check(ev.last[0].type, ev.last[0].len) == HALTZ_OK);
    CHECK(haltz_hello_unpack(&back, ev.last[0].payload, ev.last[0].len) == HALTZ_OK);
    CHECK(back.board_id == HALTZ_BOARD_CPU && back.proto_version == HALTZ_PROTO_VERSION);
    CHECK(back.git_hash[0] == 0xde && back.git_hash[3] == 0xef);

    /* Encoder argument checks. */
    CHECK(haltz_frame_encode(1, payload, 7, frame, 10, NULL) == HALTZ_ERR_NO_SPACE);
    CHECK(haltz_frame_encode(1, payload, 256, frame, sizeof(frame), NULL) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_frame_encode(1, NULL, 3, frame, sizeof(frame), NULL) == HALTZ_ERR_ARG);
    CHECK(haltz_frame_encode(1, payload, 0, NULL, 0, NULL) == HALTZ_ERR_ARG);
}

static void test_resync_after_garbage(void) {
    const uint8_t p[] = {0x42};
    uint8_t frame[HALTZ_MAX_FRAME];
    size_t n = make_frame(HALTZ_MSG_ACK, p, 1, frame);

    /* Plain garbage without SYNC bytes. */
    haltz_decoder_t d;
    haltz_decoder_init(&d);
    events_t ev = {0};
    const uint8_t junk[] = {0x00, 0xFF, 0x13, 0x37, 0x5A};
    feed_all(&d, junk, sizeof(junk), &ev);
    feed_all(&d, frame, n, &ev);
    CHECK(ev.frames == 1 && same_frame(&ev.last[0], HALTZ_MSG_ACK, p, 1));
    CHECK(d.bytes_skipped == sizeof(junk));

    /* Garbage that contains SYNC (0xA5), directly followed by two real frames. The false
     * candidate reads TYPE=0x22, LEN=0xA5 (the real SYNC) and waits for 165 bytes that never
     * come, so the real frames are held back until the line goes idle and the transport calls
     * haltz_decoder_flush(). The decoder must then replay the bytes and find both frames. */
    haltz_decoder_init(&d);
    memset(&ev, 0, sizeof(ev));
    const uint8_t junk2[] = {0x11, HALTZ_SYNC, 0x22};
    feed_all(&d, junk2, sizeof(junk2), &ev);
    feed_all(&d, frame, n, &ev);
    feed_all(&d, frame, n, &ev);
    CHECK(ev.frames == 0); /* held back behind the false candidate */
    on_result(&d, haltz_decoder_flush(&d), &ev);
    CHECK(ev.frames == 2 && d.flushes == 1);
    CHECK(same_frame(&ev.last[0], HALTZ_MSG_ACK, p, 1));
    CHECK(same_frame(&ev.last[1], HALTZ_MSG_ACK, p, 1));
    on_result(&d, haltz_decoder_flush(&d), &ev); /* idle again: nothing in progress, no-op */
    CHECK(ev.frames == 2 && d.flushes == 1);

    /* Same garbage, but instead of an idle flush more line noise arrives (no SYNC in it).
     * The false candidate fails its CRC eventually and the replay still finds both frames. */
    haltz_decoder_init(&d);
    memset(&ev, 0, sizeof(ev));
    feed_all(&d, junk2, sizeof(junk2), &ev);
    feed_all(&d, frame, n, &ev);
    feed_all(&d, frame, n, &ev);
    uint8_t noise[200];
    memset(noise, 0x00, sizeof(noise));
    feed_all(&d, noise, sizeof(noise), &ev);
    CHECK(ev.frames == 2 && ev.crc_errors >= 1);

    /* A lone SYNC right before the frame: [A5][A5 02 01 42 crc]. The false candidate takes the
     * real SYNC as TYPE; after its CRC fails the real frame must be recovered. */
    haltz_decoder_init(&d);
    memset(&ev, 0, sizeof(ev));
    const uint8_t sync = HALTZ_SYNC;
    feed_all(&d, &sync, 1, &ev);
    feed_all(&d, frame, n, &ev);
    /* The false frame may still be waiting for bytes: flush it with idle-line garbage. */
    uint8_t idle[HALTZ_MAX_FRAME];
    memset(idle, 0x00, sizeof(idle));
    feed_all(&d, idle, sizeof(idle), &ev);
    CHECK(ev.frames == 1 && same_frame(&ev.last[0], HALTZ_MSG_ACK, p, 1));
    CHECK(ev.crc_errors >= 1);

    /* Long stream: random-ish noise containing many SYNCs, then a frame of every size. */
    haltz_decoder_init(&d);
    memset(&ev, 0, sizeof(ev));
    uint32_t x = 12345;
    for (int i = 0; i < 2000; i++) {
        x = x * 1103515245u + 12345u;
        uint8_t b = (uint8_t)(x >> 16);
        if ((i % 7) == 0) {
            b = HALTZ_SYNC;
        }
        on_result(&d, haltz_decoder_feed(&d, b), &ev);
    }
    feed_all(&d, idle, sizeof(idle), &ev); /* let any pending false frame time out */
    int before = ev.frames;
    uint8_t big[HALTZ_MAX_PAYLOAD];
    for (size_t i = 0; i < sizeof(big); i++) {
        big[i] = (uint8_t)(i * 7);
    }
    feed_all(&d, frame, n, &ev);
    uint8_t f2[HALTZ_MAX_FRAME];
    size_t n2 = make_frame(0x55, big, sizeof(big), f2);
    feed_all(&d, f2, n2, &ev);
    CHECK(ev.frames - before == 2);
}

static void test_bad_crc_rejected(void) {
    const uint8_t p[] = {0x01, 0x02, 0x03};
    uint8_t frame[HALTZ_MAX_FRAME];
    size_t n = make_frame(0x10, p, sizeof(p), frame);

    /* Corrupt the CRC byte. */
    uint8_t bad[HALTZ_MAX_FRAME];
    memcpy(bad, frame, n);
    bad[n - 1] ^= 0x01;
    haltz_decoder_t d;
    haltz_decoder_init(&d);
    events_t ev = {0};
    feed_all(&d, bad, n, &ev);
    CHECK(ev.frames == 0 && ev.crc_errors == 1 && d.crc_errors == 1);

    /* Corrupt a payload byte. */
    memcpy(bad, frame, n);
    bad[4] ^= 0x80;
    haltz_decoder_init(&d);
    memset(&ev, 0, sizeof(ev));
    feed_all(&d, bad, n, &ev);
    CHECK(ev.frames == 0 && ev.crc_errors == 1);

    /* The next good frame still decodes. */
    feed_all(&d, frame, n, &ev);
    CHECK(ev.frames == 1 && same_frame(&ev.last[0], 0x10, p, sizeof(p)));
}

static void test_split_feeds(void) {
    uint8_t p[40];
    for (int i = 0; i < 40; i++) {
        p[i] = (uint8_t)(0xA0 + i); /* includes 0xA5 inside the payload */
    }
    uint8_t frame[HALTZ_MAX_FRAME];
    size_t n = make_frame(0x20, p, sizeof(p), frame);

    haltz_decoder_t d;
    haltz_decoder_init(&d);
    events_t ev = {0};
    /* Chunks of 1, 2, 5, 13, rest; nothing must be reported before the last byte. */
    size_t cuts[] = {1, 3, 8, 21, n};
    size_t pos = 0;
    for (size_t c = 0; c < sizeof(cuts) / sizeof(cuts[0]); c++) {
        feed_all(&d, frame + pos, cuts[c] - pos, &ev);
        pos = cuts[c];
        if (pos < n) {
            CHECK(ev.frames == 0);
        }
    }
    CHECK(ev.frames == 1 && ev.crc_errors == 0);
    CHECK(same_frame(&ev.last[0], 0x20, p, sizeof(p)));
}

static void test_len_limits(void) {
    haltz_decoder_t d;
    uint8_t frame[HALTZ_MAX_FRAME];

    /* LEN = 0 */
    size_t n = make_frame(0x30, NULL, 0, frame);
    CHECK(n == HALTZ_FRAME_OVERHEAD && frame[2] == 0);
    haltz_decoder_init(&d);
    events_t ev = {0};
    feed_all(&d, frame, n, &ev);
    CHECK(ev.frames == 1 && ev.last[0].type == 0x30 && ev.last[0].len == 0);

    /* LEN = 255 */
    uint8_t p[255];
    for (int i = 0; i < 255; i++) {
        p[i] = (uint8_t)(255 - i);
    }
    n = make_frame(0x31, p, 255, frame);
    CHECK(n == HALTZ_MAX_FRAME && frame[2] == 255);
    haltz_decoder_init(&d);
    memset(&ev, 0, sizeof(ev));
    feed_all(&d, frame, n, &ev);
    CHECK(ev.frames == 1 && same_frame(&ev.last[0], 0x31, p, 255));

    /* Back to back: 0, 255, 0 */
    haltz_decoder_init(&d);
    memset(&ev, 0, sizeof(ev));
    uint8_t f0[8];
    size_t n0 = 0;
    CHECK(haltz_frame_encode(0x30, NULL, 0, f0, sizeof(f0), &n0) == HALTZ_OK);
    feed_all(&d, f0, n0, &ev);
    feed_all(&d, frame, n, &ev);
    feed_all(&d, f0, n0, &ev);
    CHECK(ev.frames == 3 && ev.crc_errors == 0);
}

/* ---- GPU messages ------------------------------------------------------------------------ */

/* pack -> length check -> haltz_gpu_cmd_unpack -> same struct. Inputs must be memset to 0
 * before their fields are set, so padding and unused array tails compare equal. */
#define CHECK_GPU_ROUNDTRIP(name, id, in)                                                      \
    do {                                                                                       \
        uint8_t buf_[HALTZ_MAX_PAYLOAD];                                                       \
        size_t n_ = 0;                                                                         \
        static haltz_gpu_cmd_t out_;                                                           \
        memset(&out_, 0, sizeof(out_));                                                        \
        CHECK(haltz_gpu_##name##_pack(&(in), buf_, sizeof(buf_), &n_) == HALTZ_OK);            \
        CHECK(haltz_msg_check((id), n_) == HALTZ_OK);                                          \
        CHECK(haltz_gpu_cmd_unpack(&out_, (id), buf_, n_) == HALTZ_OK);                        \
        CHECK(out_.type == (id));                                                              \
        CHECK(memcmp(&out_.u.name, &(in), sizeof(in)) == 0);                                   \
        /* and back through the generic packer: the same bytes */                             \
        uint8_t again_[HALTZ_MAX_PAYLOAD];                                                     \
        size_t m_ = 0;                                                                         \
        CHECK(haltz_gpu_cmd_pack(&out_, again_, sizeof(again_), &m_) == HALTZ_OK);             \
        CHECK(m_ == n_ && memcmp(again_, buf_, n_) == 0);                                      \
    } while (0)

static void test_gpu_wire_layout(void) {
    uint8_t buf[HALTZ_MAX_PAYLOAD];
    size_t n = 0;

    haltz_gpu_sprite_set_t s;
    memset(&s, 0, sizeof(s));
    s.id = 5;
    s.x = -3;
    s.y = 300;
    s.pattern = 7;
    s.attr = HALTZ_GPU_SPR_VISIBLE | 1;
    CHECK(haltz_gpu_sprite_set_pack(&s, buf, sizeof(buf), &n) == HALTZ_OK);
    const uint8_t want_sprite[] = {0x05, 0xFD, 0xFF, 0x2C, 0x01, 0x07, 0x81};
    CHECK(n == sizeof(want_sprite) && memcmp(buf, want_sprite, n) == 0);

    haltz_gpu_palette_t p;
    memset(&p, 0, sizeof(p));
    p.first = 16;
    p.count = 2;
    p.colors[0] = 0xF800;
    p.colors[1] = 0x1234;
    CHECK(haltz_gpu_palette_pack(&p, buf, sizeof(buf), &n) == HALTZ_OK);
    const uint8_t want_palette[] = {0x10, 0x00, 0xF8, 0x34, 0x12};
    CHECK(n == sizeof(want_palette) && memcmp(buf, want_palette, n) == 0);

    haltz_gpu_text_scroll_t sc;
    memset(&sc, 0, sizeof(sc));
    sc.top = 1;
    sc.height = 28;
    sc.rows = -2;
    sc.ch = ' ';
    sc.fg = 1;
    CHECK(haltz_gpu_text_scroll_pack(&sc, buf, sizeof(buf), &n) == HALTZ_OK);
    const uint8_t want_scroll[] = {0x01, 0x1C, 0xFE, 0x20, 0x01, 0x00};
    CHECK(n == sizeof(want_scroll) && memcmp(buf, want_scroll, n) == 0);

    haltz_gpu_status_t st;
    memset(&st, 0, sizeof(st));
    st.present_id = 0x0102;
    st.frames = 0x0304;
    st.render_us = 0x0506;
    st.rx_free_kb = 0x07;
    st.flags = HALTZ_GPU_STATUS_BUSY;
    st.crc_errors = 0x0908;
    st.cmd_errors = 0x0B0A;
    st.rx_overruns = 0x0D0C;
    st.uptime_ms = 0x11100F0Eu;
    st.tris = 0x1312;
    st.tri_drops = 0x1514;
    CHECK(haltz_gpu_status_pack(&st, buf, sizeof(buf), &n) == HALTZ_OK);
    const uint8_t want_status[] = {0x02, 0x01, 0x04, 0x03, 0x06, 0x05, 0x07, 0x01,
                                   0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F,
                                   0x10, 0x11, 0x12, 0x13, 0x14, 0x15};
    CHECK(n == HALTZ_MSG_GPU_STATUS_LEN && memcmp(buf, want_status, n) == 0);
    haltz_gpu_status_t st2;
    memset(&st2, 0, sizeof(st2));
    CHECK(haltz_gpu_status_unpack(&st2, buf, n) == HALTZ_OK);
    CHECK(memcmp(&st, &st2, sizeof(st)) == 0);
}

static void test_gpu_roundtrip_all(void) {
    static haltz_gpu_present_t present;
    present.id = 0xBEEF;
    CHECK_GPU_ROUNDTRIP(present, HALTZ_MSG_GPU_PRESENT, present);

    static haltz_gpu_backlight_t backlight;
    backlight.level = 200;
    CHECK_GPU_ROUNDTRIP(backlight, HALTZ_MSG_GPU_BACKLIGHT, backlight);

    static haltz_gpu_layers_t layers;
    layers.mask = HALTZ_GPU_LAYERS_ALL;
    CHECK_GPU_ROUNDTRIP(layers, HALTZ_MSG_GPU_LAYERS, layers);

    static haltz_gpu_palette_t palette; /* full-size message: 127 colours ending at 255 */
    palette.first = 129;
    palette.count = HALTZ_GPU_PALETTE_MAX;
    for (int i = 0; i < palette.count; i++) {
        palette.colors[i] = (uint16_t)(i * 517);
    }
    CHECK_GPU_ROUNDTRIP(palette, HALTZ_MSG_GPU_PALETTE, palette);

    static haltz_gpu_text_put_t text_put;
    text_put.col = 39;
    text_put.row = 29;
    text_put.fg = HALTZ_COLOR_YELLOW;
    text_put.bg = HALTZ_COLOR_DARK_BLUE;
    text_put.count = HALTZ_GPU_TEXT_PUT_MAX;
    for (int i = 0; i < text_put.count; i++) {
        text_put.chars[i] = (uint8_t)(255 - i);
    }
    CHECK_GPU_ROUNDTRIP(text_put, HALTZ_MSG_GPU_TEXT_PUT, text_put);

    static haltz_gpu_text_fill_t text_fill = {0, 0, 40, 30, ' ', 1, 0};
    CHECK_GPU_ROUNDTRIP(text_fill, HALTZ_MSG_GPU_TEXT_FILL, text_fill);

    static haltz_gpu_text_scroll_t text_scroll = {0, 29, 1, ' ', 1, 0};
    CHECK_GPU_ROUNDTRIP(text_scroll, HALTZ_MSG_GPU_TEXT_SCROLL, text_scroll);
    text_scroll.rows = -128;
    CHECK_GPU_ROUNDTRIP(text_scroll, HALTZ_MSG_GPU_TEXT_SCROLL, text_scroll);

    static haltz_gpu_text_cursor_t text_cursor = {10, 5,
                                                  HALTZ_GPU_CURSOR_BLOCK | HALTZ_GPU_CURSOR_BLINK};
    CHECK_GPU_ROUNDTRIP(text_cursor, HALTZ_MSG_GPU_TEXT_CURSOR, text_cursor);

    static haltz_gpu_font_load_t font_load; /* last 31 glyphs */
    font_load.first = 256 - HALTZ_GPU_FONT_LOAD_MAX;
    font_load.count = HALTZ_GPU_FONT_LOAD_MAX;
    memcpy(font_load.glyphs, haltz_gpu_default_font['A'], sizeof(font_load.glyphs));
    CHECK_GPU_ROUNDTRIP(font_load, HALTZ_MSG_GPU_FONT_LOAD, font_load);

    static haltz_gpu_pattern_load_t pattern_load;
    pattern_load.index = 255;
    for (int i = 0; i < HALTZ_GPU_PATTERN_BYTES; i++) {
        pattern_load.data[i] = (uint8_t)(i * 3);
    }
    CHECK_GPU_ROUNDTRIP(pattern_load, HALTZ_MSG_GPU_PATTERN_LOAD, pattern_load);

    static haltz_gpu_tile_put_t tile_put;
    tile_put.x = 31;
    tile_put.y = 31;
    tile_put.count = HALTZ_GPU_TILE_PUT_MAX;
    for (int i = 0; i < tile_put.count; i++) {
        tile_put.entries[i] = HALTZ_GPU_TILE(i, i & 15, (i & 1) ? HALTZ_GPU_TILE_HFLIP : 0);
    }
    CHECK_GPU_ROUNDTRIP(tile_put, HALTZ_MSG_GPU_TILE_PUT, tile_put);

    static haltz_gpu_tile_fill_t tile_fill = {0, 0, 32, 32, 0};
    tile_fill.entry = HALTZ_GPU_TILE(3, 2, HALTZ_GPU_TILE_HFLIP | HALTZ_GPU_TILE_VFLIP);
    CHECK_GPU_ROUNDTRIP(tile_fill, HALTZ_MSG_GPU_TILE_FILL, tile_fill);

    static haltz_gpu_tile_scroll_t tile_scroll = {511, 65535};
    CHECK_GPU_ROUNDTRIP(tile_scroll, HALTZ_MSG_GPU_TILE_SCROLL, tile_scroll);

    static haltz_gpu_sprite_set_t sprite_set;
    sprite_set.id = HALTZ_GPU_SPRITE_CURSOR;
    sprite_set.x = -32768;
    sprite_set.y = 32767;
    sprite_set.pattern = 9;
    sprite_set.attr = HALTZ_GPU_SPR_VISIBLE | HALTZ_GPU_SPR_ABOVE_TEXT | HALTZ_GPU_SPR_VFLIP;
    CHECK_GPU_ROUNDTRIP(sprite_set, HALTZ_MSG_GPU_SPRITE_SET, sprite_set);

    static haltz_gpu_bmp_pixels_t bmp_pixels;
    bmp_pixels.x = 300;
    bmp_pixels.y = 239;
    bmp_pixels.count = 1;
    bmp_pixels.pixels[0] = 42;
    CHECK_GPU_ROUNDTRIP(bmp_pixels, HALTZ_MSG_GPU_BMP_PIXELS, bmp_pixels);

    static haltz_gpu_bmp_fill_t bmp_fill;
    bmp_fill.x = 10;
    bmp_fill.y = 20;
    bmp_fill.w = 320;
    bmp_fill.h = 240;
    bmp_fill.color = 77;
    CHECK_GPU_ROUNDTRIP(bmp_fill, HALTZ_MSG_GPU_BMP_FILL, bmp_fill);

    static haltz_gpu_bmp_line_t bmp_line;
    bmp_line.x0 = -10;
    bmp_line.y0 = -20;
    bmp_line.x1 = 400;
    bmp_line.y1 = 300;
    bmp_line.color = 1;
    CHECK_GPU_ROUNDTRIP(bmp_line, HALTZ_MSG_GPU_BMP_LINE, bmp_line);

    static haltz_gpu_bmp_copy_t bmp_copy;
    bmp_copy.sx = 0;
    bmp_copy.sy = 8;
    bmp_copy.w = 320;
    bmp_copy.h = 232;
    bmp_copy.dx = 0;
    bmp_copy.dy = -1;
    CHECK_GPU_ROUNDTRIP(bmp_copy, HALTZ_MSG_GPU_BMP_COPY, bmp_copy);

    /* No-payload commands. */
    static haltz_gpu_cmd_t cmd;
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_INIT, NULL, 0) == HALTZ_OK);
    CHECK(cmd.type == HALTZ_MSG_GPU_INIT);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_STATUS_REQ, NULL, 0) == HALTZ_OK);
    size_t n = 99;
    CHECK(haltz_gpu_cmd_pack(&cmd, NULL, 0, &n) == HALTZ_OK && n == 0);

    /* Generic packer: same value rules, unknown types refused. */
    uint8_t buf[HALTZ_MAX_PAYLOAD];
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = HALTZ_MSG_GPU_SPRITE_SET;
    cmd.u.sprite_set.id = HALTZ_GPU_SPRITES; /* 64: out of range */
    CHECK(haltz_gpu_cmd_pack(&cmd, buf, sizeof(buf), &n) == HALTZ_ERR_BAD_VALUE);
    cmd.type = HALTZ_MSG_GPU_STATUS; /* goes the other way */
    CHECK(haltz_gpu_cmd_pack(&cmd, buf, sizeof(buf), &n) == HALTZ_ERR_UNKNOWN_TYPE);
    cmd.type = HALTZ_MSG_HELLO;
    CHECK(haltz_gpu_cmd_pack(&cmd, buf, sizeof(buf), &n) == HALTZ_ERR_UNKNOWN_TYPE);
    CHECK(haltz_gpu_cmd_pack(NULL, buf, sizeof(buf), &n) == HALTZ_ERR_ARG);
}

/* Through the real frame encoder and decoder, several commands back to back with filler. */
static void test_gpu_stream(void) {
    static uint8_t stream[1024];
    size_t len = 0;
    uint8_t payload[HALTZ_MAX_PAYLOAD];
    size_t n = 0;

    static haltz_gpu_text_put_t tp;
    memset(&tp, 0, sizeof(tp));
    tp.col = 2;
    tp.row = 3;
    tp.fg = HALTZ_COLOR_WHITE;
    tp.count = 5;
    memcpy(tp.chars, "HALTZ", 5);

    CHECK(haltz_frame_encode(HALTZ_MSG_GPU_INIT, NULL, 0, &stream[len], sizeof(stream) - len,
                             &n) == HALTZ_OK);
    len += n;
    stream[len++] = HALTZ_GPU_FILLER;
    stream[len++] = HALTZ_GPU_FILLER;
    CHECK(haltz_gpu_text_put_pack(&tp, payload, sizeof(payload), &n) == HALTZ_OK);
    CHECK(haltz_frame_encode(HALTZ_MSG_GPU_TEXT_PUT, payload, n, &stream[len],
                             sizeof(stream) - len, &n) == HALTZ_OK);
    len += n;
    haltz_gpu_present_t pr = {.id = 7};
    CHECK(haltz_gpu_present_pack(&pr, payload, sizeof(payload), &n) == HALTZ_OK);
    CHECK(haltz_frame_encode(HALTZ_MSG_GPU_PRESENT, payload, n, &stream[len],
                             sizeof(stream) - len, &n) == HALTZ_OK);
    len += n;

    static haltz_decoder_t d;
    haltz_decoder_init(&d);
    events_t ev = {0};
    feed_all(&d, stream, len, &ev);
    CHECK(ev.frames == 3 && ev.crc_errors == 0);

    static haltz_gpu_cmd_t cmd;
    CHECK(haltz_gpu_cmd_unpack(&cmd, ev.last[0].type, ev.last[0].payload, ev.last[0].len) ==
          HALTZ_OK);
    CHECK(cmd.type == HALTZ_MSG_GPU_INIT);
    CHECK(haltz_gpu_cmd_unpack(&cmd, ev.last[1].type, ev.last[1].payload, ev.last[1].len) ==
          HALTZ_OK);
    CHECK(cmd.type == HALTZ_MSG_GPU_TEXT_PUT && cmd.u.text_put.count == 5 &&
          memcmp(cmd.u.text_put.chars, "HALTZ", 5) == 0 && cmd.u.text_put.row == 3);
    CHECK(haltz_gpu_cmd_unpack(&cmd, ev.last[2].type, ev.last[2].payload, ev.last[2].len) ==
          HALTZ_OK);
    CHECK(cmd.type == HALTZ_MSG_GPU_PRESENT && cmd.u.present.id == 7);
}

static void test_gpu_bad_len(void) {
    static uint8_t z[HALTZ_MAX_PAYLOAD]; /* all zero */
    static haltz_gpu_cmd_t cmd;
    /* Outside the MIN..MAX range from msg_ids.def. */
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_INIT, z, 1) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_PRESENT, z, 3) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_TEXT_PUT, z, 4) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_PATTERN_LOAD, z, 128) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_BMP_PIXELS, z, 4) == HALTZ_ERR_BAD_LEN);
    /* Inside the range but the wrong shape. */
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_PALETTE, z, 4) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_PALETTE, z, 5) == HALTZ_OK);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_FONT_LOAD, z, 10) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_FONT_LOAD, z, 17) == HALTZ_OK);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_TILE_PUT, z, 5) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_TILE_PUT, z, 6) == HALTZ_OK);
    /* Not S3 -> GPU commands. */
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_HELLO, z, 7) == HALTZ_ERR_UNKNOWN_TYPE);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_STATUS, z, 18) == HALTZ_ERR_UNKNOWN_TYPE);
    CHECK(haltz_gpu_cmd_unpack(&cmd, 0x16, z, 0) == HALTZ_ERR_UNKNOWN_TYPE);
    CHECK(haltz_gpu_cmd_unpack(NULL, HALTZ_MSG_GPU_INIT, NULL, 0) == HALTZ_ERR_ARG);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_PRESENT, NULL, 2) == HALTZ_ERR_ARG);
}

static void test_gpu_bad_value(void) {
    static haltz_gpu_cmd_t cmd;
    uint8_t buf[HALTZ_MAX_PAYLOAD];
    size_t n = 0;

    /* unpack side: raw payloads that break one rule each */
    const uint8_t layers[] = {0x20}; /* bit 4 is the 3D layer; bit 5 is reserved */
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_LAYERS, layers, 1) == HALTZ_ERR_BAD_VALUE);
    const uint8_t palette[] = {255, 0, 0, 0, 0}; /* 2 colours from 255: past the end */
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_PALETTE, palette, 5) == HALTZ_ERR_BAD_VALUE);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_PALETTE, palette, 3) == HALTZ_OK);
    const uint8_t text_col[] = {40, 0, 1, 0, 'x'};
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_TEXT_PUT, text_col, 5) ==
          HALTZ_ERR_BAD_VALUE);
    const uint8_t text_row[] = {0, 30, 1, 0, 'x'};
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_TEXT_PUT, text_row, 5) ==
          HALTZ_ERR_BAD_VALUE);
    const uint8_t cursor[] = {0, 0, 0x03};
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_TEXT_CURSOR, cursor, 3) ==
          HALTZ_ERR_BAD_VALUE);
    const uint8_t cursor_hidden[] = {200, 200, HALTZ_GPU_CURSOR_UNDERLINE}; /* off screen: ok */
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_TEXT_CURSOR, cursor_hidden, 3) == HALTZ_OK);
    static uint8_t font[1 + 2 * HALTZ_GPU_GLYPH_BYTES];
    font[0] = 255; /* 2 glyphs from 255 */
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_FONT_LOAD, font, sizeof(font)) ==
          HALTZ_ERR_BAD_VALUE);
    const uint8_t tile_x[] = {32, 0, 0, 0};
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_TILE_PUT, tile_x, 4) == HALTZ_ERR_BAD_VALUE);
    const uint8_t tile_bits[] = {0, 0, 0x00, 0x00, 0x00, 0x40}; /* 2nd entry: reserved bit */
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_TILE_PUT, tile_bits, 6) ==
          HALTZ_ERR_BAD_VALUE);
    const uint8_t fill_bits[] = {0, 0, 1, 1, 0x00, 0x80};
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_TILE_FILL, fill_bits, 6) ==
          HALTZ_ERR_BAD_VALUE);
    const uint8_t fill_clip[] = {200, 200, 255, 255, 0x01, 0x00}; /* off the map: clipped */
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_TILE_FILL, fill_clip, 6) == HALTZ_OK);
    const uint8_t sprite[] = {64, 0, 0, 0, 0, 0, 0};
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_SPRITE_SET, sprite, 7) ==
          HALTZ_ERR_BAD_VALUE);

    /* pack side refuses the same values before writing anything */
    haltz_gpu_layers_t l = {.mask = 0x80};
    CHECK(haltz_gpu_layers_pack(&l, buf, sizeof(buf), &n) == HALTZ_ERR_BAD_VALUE);
    static haltz_gpu_text_put_t tp;
    memset(&tp, 0, sizeof(tp));
    CHECK(haltz_gpu_text_put_pack(&tp, buf, sizeof(buf), &n) == HALTZ_ERR_BAD_VALUE); /* 0 chars */
    static haltz_gpu_palette_t pal;
    memset(&pal, 0, sizeof(pal));
    pal.count = HALTZ_GPU_PALETTE_MAX + 1;
    CHECK(haltz_gpu_palette_pack(&pal, buf, sizeof(buf), &n) == HALTZ_ERR_BAD_VALUE);
    static haltz_gpu_tile_put_t tput;
    memset(&tput, 0, sizeof(tput));
    tput.count = 2;
    tput.entries[1] = 0x8000;
    CHECK(haltz_gpu_tile_put_pack(&tput, buf, sizeof(buf), &n) == HALTZ_ERR_BAD_VALUE);
    haltz_gpu_sprite_set_t sp = {.id = 64};
    CHECK(haltz_gpu_sprite_set_pack(&sp, buf, sizeof(buf), &n) == HALTZ_ERR_BAD_VALUE);
    static haltz_gpu_bmp_pixels_t px;
    memset(&px, 0, sizeof(px));
    px.count = HALTZ_GPU_BMP_PIXELS_MAX + 1;
    CHECK(haltz_gpu_bmp_pixels_pack(&px, buf, sizeof(buf), &n) == HALTZ_ERR_BAD_VALUE);

    /* buffer too small, NULL arguments, out_len optional */
    haltz_gpu_present_t pr = {.id = 1};
    CHECK(haltz_gpu_present_pack(&pr, buf, 1, &n) == HALTZ_ERR_NO_SPACE);
    CHECK(haltz_gpu_present_pack(&pr, buf, 2, NULL) == HALTZ_OK);
    CHECK(haltz_gpu_present_pack(NULL, buf, 2, &n) == HALTZ_ERR_ARG);
    CHECK(haltz_gpu_present_pack(&pr, NULL, 2, &n) == HALTZ_ERR_ARG);
    tp.count = 10;
    CHECK(haltz_gpu_text_put_pack(&tp, buf, 13, &n) == HALTZ_ERR_NO_SPACE);
    CHECK(haltz_gpu_text_put_pack(&tp, buf, 14, &n) == HALTZ_OK && n == 14);
}

/* ---- GPU 3D layer messages (docs/gpu-hdmi-3d-v1.md section 6) ---------------------------- */

/* Like CHECK_GPU_ROUNDTRIP, for the 3D messages (union member g3d_<name>). */
#define CHECK_GPU3D_ROUNDTRIP(name, id, in)                                                    \
    do {                                                                                       \
        uint8_t buf_[HALTZ_MAX_PAYLOAD];                                                       \
        size_t n_ = 0;                                                                         \
        static haltz_gpu_cmd_t out_;                                                           \
        memset(&out_, 0, sizeof(out_));                                                        \
        CHECK(haltz_gpu_3d_##name##_pack(&(in), buf_, sizeof(buf_), &n_) == HALTZ_OK);         \
        CHECK(haltz_msg_check((id), n_) == HALTZ_OK);                                          \
        CHECK(haltz_gpu_cmd_unpack(&out_, (id), buf_, n_) == HALTZ_OK);                        \
        CHECK(out_.type == (id));                                                              \
        CHECK(memcmp(&out_.u.g3d_##name, &(in), sizeof(in)) == 0);                             \
        uint8_t again_[HALTZ_MAX_PAYLOAD];                                                     \
        size_t m_ = 0;                                                                         \
        CHECK(haltz_gpu_cmd_pack(&out_, again_, sizeof(again_), &m_) == HALTZ_OK);             \
        CHECK(m_ == n_ && memcmp(again_, buf_, n_) == 0);                                      \
    } while (0)

static void test_gpu_3d_wire_layout(void) {
    uint8_t buf[HALTZ_MAX_PAYLOAD];
    size_t n = 0;

    CHECK(HALTZ_MSG_GPU_3D_RESET == 0x34 && HALTZ_MSG_GPU_3D_OBJECT == 0x3C);
    CHECK(HALTZ_MSG_GPU_3D_VIEWPORT_LEN == 8 && HALTZ_MSG_GPU_3D_CAMERA_LEN == 17);
    CHECK(HALTZ_MSG_GPU_3D_LIGHT_LEN == 6 && HALTZ_MSG_GPU_3D_MATERIAL_LEN == 6);
    CHECK(HALTZ_MSG_GPU_3D_MESH_LEN == 5 && HALTZ_MSG_GPU_3D_OBJECT_LEN == 17);

    haltz_gpu_3d_viewport_t vp;
    memset(&vp, 0, sizeof(vp));
    vp.x = 8;
    vp.y = 16;
    vp.w = 304;
    vp.h = 208;
    CHECK(haltz_gpu_3d_viewport_pack(&vp, buf, sizeof(buf), &n) == HALTZ_OK);
    const uint8_t want_vp[] = {0x08, 0x00, 0x10, 0x00, 0x30, 0x01, 0xD0, 0x00};
    CHECK(n == sizeof(want_vp) && memcmp(buf, want_vp, n) == 0);

    haltz_gpu_3d_camera_t cam;
    memset(&cam, 0, sizeof(cam));
    cam.x = -2;
    cam.y = 0x0102;
    cam.z = 32767;
    cam.yaw = 0xC000;
    cam.pitch = 0x1234;
    cam.roll = 0xABCD;
    cam.fov = 90;
    cam.near = 16;
    cam.far = 4096;
    CHECK(haltz_gpu_3d_camera_pack(&cam, buf, sizeof(buf), &n) == HALTZ_OK);
    const uint8_t want_cam[] = {0xFE, 0xFF, 0x02, 0x01, 0xFF, 0x7F, 0x00, 0xC0, 0x34,
                                0x12, 0xCD, 0xAB, 0x5A, 0x10, 0x00, 0x00, 0x10};
    CHECK(n == sizeof(want_cam) && memcmp(buf, want_cam, n) == 0);

    haltz_gpu_3d_light_t li = {HALTZ_GPU_3D_DEF_LIGHT_YAW, HALTZ_GPU_3D_DEF_LIGHT_PITCH,
                               HALTZ_GPU_3D_DEF_AMBIENT, HALTZ_GPU_3D_DEF_DIFFUSE};
    CHECK(haltz_gpu_3d_light_pack(&li, buf, sizeof(buf), &n) == HALTZ_OK);
    const uint8_t want_li[] = {0x00, 0xE0, 0x00, 0x20, 0x40, 0xBF};
    CHECK(n == sizeof(want_li) && memcmp(buf, want_li, n) == 0);

    haltz_gpu_3d_material_t mat = {63,
                                   HALTZ_GPU_3D_KIND_TEXTURE | HALTZ_GPU_3D_DOUBLE_SIDED |
                                       HALTZ_GPU_3D_UNLIT,
                                   5, 0, 0xF0, 2};
    CHECK(haltz_gpu_3d_material_pack(&mat, buf, sizeof(buf), &n) == HALTZ_OK);
    const uint8_t want_mat[] = {0x3F, 0xC2, 0x05, 0x00, 0xF0, 0x02};
    CHECK(n == sizeof(want_mat) && memcmp(buf, want_mat, n) == 0);

    haltz_gpu_3d_mesh_t me;
    memset(&me, 0, sizeof(me));
    me.id = 7;
    me.verts = 2048;
    me.tris = 0x0123;
    CHECK(haltz_gpu_3d_mesh_pack(&me, buf, sizeof(buf), &n) == HALTZ_OK);
    const uint8_t want_me[] = {0x07, 0x00, 0x08, 0x23, 0x01};
    CHECK(n == sizeof(want_me) && memcmp(buf, want_me, n) == 0);

    static haltz_gpu_3d_verts_t vs;
    memset(&vs, 0, sizeof(vs));
    vs.mesh = 2;
    vs.first = 0x0102;
    vs.count = 2;
    vs.v[0] = (haltz_gpu_3d_vertex_t){-1, 0x0203, -32768, -127, 0, 127};
    vs.v[1] = (haltz_gpu_3d_vertex_t){1, 2, 3, -1, -2, -3};
    CHECK(haltz_gpu_3d_verts_pack(&vs, buf, sizeof(buf), &n) == HALTZ_OK);
    const uint8_t want_vs[] = {0x02, 0x02, 0x01,                                     /* head */
                               0xFF, 0xFF, 0x03, 0x02, 0x00, 0x80, 0x81, 0x00, 0x7F, /* v0 */
                               0x01, 0x00, 0x02, 0x00, 0x03, 0x00, 0xFF, 0xFE, 0xFD};
    CHECK(n == sizeof(want_vs) && n == 3 + 9 * 2 && memcmp(buf, want_vs, n) == 0);

    static haltz_gpu_3d_tris_t ts;
    memset(&ts, 0, sizeof(ts));
    ts.mesh = 63;
    ts.first = 5;
    ts.count = 1;
    ts.t[0].a = 0x0102;
    ts.t[0].b = 0x07FF;
    ts.t[0].c = 0;
    ts.t[0].material = 63;
    for (int i = 0; i < 6; i++) {
        ts.t[0].uv[i] = (uint8_t)(i + 1);
    }
    CHECK(haltz_gpu_3d_tris_pack(&ts, buf, sizeof(buf), &n) == HALTZ_OK);
    const uint8_t want_ts[] = {0x3F, 0x05, 0x00, 0x02, 0x01, 0xFF, 0x07, 0x00,
                               0x00, 0x3F, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
    CHECK(n == sizeof(want_ts) && n == 3 + 13 && memcmp(buf, want_ts, n) == 0);

    haltz_gpu_3d_object_t ob;
    memset(&ob, 0, sizeof(ob));
    ob.id = 1;
    ob.mesh = 2;
    ob.flags = HALTZ_GPU_3D_OBJ_VISIBLE;
    ob.x = -2;
    ob.y = 0x0304;
    ob.z = 0x0506;
    ob.yaw = 0x0708;
    ob.pitch = 0x090A;
    ob.roll = 0x0B0C;
    ob.scale = HALTZ_GPU_3D_SCALE_ONE;
    CHECK(haltz_gpu_3d_object_pack(&ob, buf, sizeof(buf), &n) == HALTZ_OK);
    const uint8_t want_ob[] = {0x01, 0x02, 0x80, 0xFE, 0xFF, 0x04, 0x03, 0x06, 0x05,
                               0x08, 0x07, 0x0A, 0x09, 0x0C, 0x0B, 0x00, 0x01};
    CHECK(n == sizeof(want_ob) && memcmp(buf, want_ob, n) == 0);
}

static void test_gpu_3d_roundtrip(void) {
    static haltz_gpu_3d_viewport_t viewport;
    viewport = (haltz_gpu_3d_viewport_t){0, 0, HALTZ_GPU_SCREEN_W, HALTZ_GPU_SCREEN_H};
    CHECK_GPU3D_ROUNDTRIP(viewport, HALTZ_MSG_GPU_3D_VIEWPORT, viewport);
    viewport = (haltz_gpu_3d_viewport_t){312, 232, 8, 8}; /* smallest, bottom-right corner */
    CHECK_GPU3D_ROUNDTRIP(viewport, HALTZ_MSG_GPU_3D_VIEWPORT, viewport);

    static haltz_gpu_3d_camera_t camera;
    camera.x = -32768;
    camera.y = 32767;
    camera.z = -1;
    camera.yaw = 65535;
    camera.pitch = 16384;
    camera.roll = 1;
    camera.fov = HALTZ_GPU_3D_FOV_MAX;
    camera.near = 65534;
    camera.far = 65535;
    CHECK_GPU3D_ROUNDTRIP(camera, HALTZ_MSG_GPU_3D_CAMERA, camera);
    camera.fov = HALTZ_GPU_3D_FOV_MIN;
    camera.near = 1;
    camera.far = 2;
    CHECK_GPU3D_ROUNDTRIP(camera, HALTZ_MSG_GPU_3D_CAMERA, camera);

    static haltz_gpu_3d_light_t light = {1, 65535, 255, 255}; /* sum above 255 is allowed */
    CHECK_GPU3D_ROUNDTRIP(light, HALTZ_MSG_GPU_3D_LIGHT, light);

    static haltz_gpu_3d_material_t material = {0, HALTZ_GPU_3D_KIND_SMOOTH, 192, 64, 0, 0};
    CHECK_GPU3D_ROUNDTRIP(material, HALTZ_MSG_GPU_3D_MATERIAL, material);
    material = (haltz_gpu_3d_material_t){5, HALTZ_GPU_3D_KIND_FLAT | HALTZ_GPU_3D_UNLIT, 255, 1,
                                         0, 0};
    CHECK_GPU3D_ROUNDTRIP(material, HALTZ_MSG_GPU_3D_MATERIAL, material);
    material = (haltz_gpu_3d_material_t){63, HALTZ_GPU_3D_KIND_TEXTURE, 15, 0, 255, 0};
    CHECK_GPU3D_ROUNDTRIP(material, HALTZ_MSG_GPU_3D_MATERIAL, material);
    material = (haltz_gpu_3d_material_t){1, HALTZ_GPU_3D_KIND_TEXTURE, 0, 0, 252, 1};
    CHECK_GPU3D_ROUNDTRIP(material, HALTZ_MSG_GPU_3D_MATERIAL, material);

    static haltz_gpu_3d_mesh_t mesh;
    mesh.id = 63;
    mesh.verts = HALTZ_GPU_3D_POOL_VERTS;
    mesh.tris = 1;
    CHECK_GPU3D_ROUNDTRIP(mesh, HALTZ_MSG_GPU_3D_MESH, mesh);

    static haltz_gpu_3d_verts_t verts; /* full-size message, ending at the last pool entry */
    verts.mesh = 63;
    verts.first = HALTZ_GPU_3D_POOL_VERTS - HALTZ_GPU_3D_VERTS_MAX;
    verts.count = HALTZ_GPU_3D_VERTS_MAX;
    for (int i = 0; i < verts.count; i++) {
        verts.v[i] = (haltz_gpu_3d_vertex_t){(int16_t)(i * 1000 - 13000), (int16_t)(-i * 77),
                                             (int16_t)(i * 1213), (int8_t)(i * 9 - 128),
                                             (int8_t)(127 - i), (int8_t)(-i)};
    }
    CHECK_GPU3D_ROUNDTRIP(verts, HALTZ_MSG_GPU_3D_VERTS, verts);

    static haltz_gpu_3d_tris_t tris;
    tris.mesh = 0;
    tris.first = HALTZ_GPU_3D_POOL_TRIS - HALTZ_GPU_3D_TRIS_MAX;
    tris.count = HALTZ_GPU_3D_TRIS_MAX;
    for (int i = 0; i < tris.count; i++) {
        haltz_gpu_3d_triangle_t *t = &tris.t[i];
        t->a = (uint16_t)(i * 100);
        t->b = (uint16_t)(HALTZ_GPU_3D_POOL_VERTS - 1 - i);
        t->c = (uint16_t)(i + 1);
        t->material = (uint8_t)(63 - i);
        for (int k = 0; k < 6; k++) {
            t->uv[k] = (uint8_t)(i * 13 + k * 41);
        }
    }
    CHECK_GPU3D_ROUNDTRIP(tris, HALTZ_MSG_GPU_3D_TRIS, tris);

    static haltz_gpu_3d_object_t object;
    object.id = 63;
    object.mesh = 63;
    object.flags = HALTZ_GPU_3D_OBJ_VISIBLE;
    object.x = -32768;
    object.y = 32767;
    object.z = 100;
    object.yaw = 0xFFFF;
    object.pitch = 0x8000;
    object.roll = 0x4000;
    object.scale = 0xFFFF;
    CHECK_GPU3D_ROUNDTRIP(object, HALTZ_MSG_GPU_3D_OBJECT, object);
    object.flags = 0; /* hidden */
    object.scale = 0;
    CHECK_GPU3D_ROUNDTRIP(object, HALTZ_MSG_GPU_3D_OBJECT, object);

    /* GPU_3D_RESET: no payload, like GPU_INIT. */
    static haltz_gpu_cmd_t cmd;
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_RESET, NULL, 0) == HALTZ_OK);
    CHECK(cmd.type == HALTZ_MSG_GPU_3D_RESET);
    size_t n = 99;
    CHECK(haltz_gpu_cmd_pack(&cmd, NULL, 0, &n) == HALTZ_OK && n == 0);

    /* Generic packer applies the 3D value rules too. */
    uint8_t buf[HALTZ_MAX_PAYLOAD];
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = HALTZ_MSG_GPU_3D_OBJECT;
    cmd.u.g3d_object.id = HALTZ_GPU_3D_OBJECTS;
    CHECK(haltz_gpu_cmd_pack(&cmd, buf, sizeof(buf), &n) == HALTZ_ERR_BAD_VALUE);
    cmd.type = HALTZ_MSG_GPU_3D_MESH; /* all zero: 0 vertices */
    CHECK(haltz_gpu_cmd_pack(&cmd, buf, sizeof(buf), &n) == HALTZ_ERR_BAD_VALUE);
}

static void test_gpu_3d_bad_len(void) {
    static uint8_t z[HALTZ_MAX_PAYLOAD]; /* all zero: valid values where the length is right */
    static haltz_gpu_cmd_t cmd;
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_RESET, z, 1) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_VIEWPORT, z, 7) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_VIEWPORT, z, 9) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_CAMERA, z, 16) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_CAMERA, z, 18) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_LIGHT, z, 5) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_LIGHT, z, 6) == HALTZ_OK);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_MATERIAL, z, 7) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_MESH, z, 4) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_OBJECT, z, 16) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_OBJECT, z, 17) == HALTZ_OK);
    /* VERTS: 3 + 9n, n = 1..27 */
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_VERTS, z, 3) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_VERTS, z, 11) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_VERTS, z, 12) == HALTZ_OK);
    CHECK(cmd.u.g3d_verts.count == 1);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_VERTS, z, 13) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_VERTS, z, 20) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_VERTS, z, 21) == HALTZ_OK);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_VERTS, z, 246) == HALTZ_OK);
    CHECK(cmd.u.g3d_verts.count == HALTZ_GPU_3D_VERTS_MAX);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_VERTS, z, 255) == HALTZ_ERR_BAD_LEN);
    /* TRIS: 3 + 13n, n = 1..19 */
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_TRIS, z, 15) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_TRIS, z, 16) == HALTZ_OK);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_TRIS, z, 17) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_TRIS, z, 28) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_TRIS, z, 29) == HALTZ_OK);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_TRIS, z, 250) == HALTZ_OK);
    CHECK(cmd.u.g3d_tris.count == HALTZ_GPU_3D_TRIS_MAX);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_TRIS, z, 251) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_TRIS, z, 255) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_VIEWPORT, NULL, 8) == HALTZ_ERR_ARG);
}

/* One raw payload and the result unpack must give. */
typedef struct {
    uint8_t type;
    uint8_t len;
    uint8_t bytes[17];
    haltz_err_t want;
} raw3d_t;

#define VP HALTZ_MSG_GPU_3D_VIEWPORT
#define CAM HALTZ_MSG_GPU_3D_CAMERA
#define MAT HALTZ_MSG_GPU_3D_MATERIAL
#define MESH HALTZ_MSG_GPU_3D_MESH
#define VTX HALTZ_MSG_GPU_3D_VERTS
#define TRI HALTZ_MSG_GPU_3D_TRIS
#define OBJ HALTZ_MSG_GPU_3D_OBJECT
#define BAD HALTZ_ERR_BAD_VALUE
#define OK HALTZ_OK

static const raw3d_t g_raw3d[] = {
    /* VIEWPORT: x, y, w, h u16; on screen, w and h >= 8 */
    {VP, 8, {0, 0, 0, 0, 0x40, 1, 0xF0, 0}, OK},       /* 320 x 240 */
    {VP, 8, {0x38, 1, 0xE8, 0, 8, 0, 8, 0}, OK},       /* (312, 232) 8 x 8 */
    {VP, 8, {0, 0, 0, 0, 7, 0, 8, 0}, BAD},            /* w < 8 */
    {VP, 8, {0, 0, 0, 0, 8, 0, 7, 0}, BAD},            /* h < 8 */
    {VP, 8, {1, 0, 0, 0, 0x40, 1, 8, 0}, BAD},         /* x + w = 321 */
    {VP, 8, {0, 0, 1, 0, 8, 0, 0xF0, 0}, BAD},         /* y + h = 241 */
    {VP, 8, {0xFF, 0xFF, 0, 0, 8, 0, 8, 0}, BAD},      /* x = 65535: no wrap-around */
    {VP, 8, {0, 0, 0, 0, 0xFF, 0xFF, 8, 0}, BAD},      /* w = 65535 */
    /* CAMERA: x, y, z, yaw, pitch, roll, fov u8 @12, near @13, far @15 */
    {CAM, 17, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 20, 1, 0, 2, 0}, OK},
    {CAM, 17, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 160, 1, 0, 2, 0}, OK},
    {CAM, 17, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 19, 1, 0, 2, 0}, BAD},  /* fov < 20 */
    {CAM, 17, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 161, 1, 0, 2, 0}, BAD}, /* fov > 160 */
    {CAM, 17, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 90, 0, 0, 2, 0}, BAD},  /* near 0 */
    {CAM, 17, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 90, 2, 0, 2, 0}, BAD},  /* near = far */
    {CAM, 17, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 90, 3, 0, 2, 0}, BAD},  /* near > far */
    {CAM, 17, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 90, 1, 1, 0, 1}, BAD},  /* 257 > 256 */
    {CAM, 17, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 90, 0, 1, 1, 1}, OK},   /* 256 < 257 */
    /* MATERIAL: id, kind_flags, colour, shades, pattern, tex_size */
    {MAT, 6, {63, 0xC0, 232, 24, 0, 0}, OK},  /* FLAT, double-sided, unlit */
    {MAT, 6, {64, 0x00, 232, 24, 0, 0}, BAD}, /* id */
    {MAT, 6, {0, 0x04, 232, 24, 0, 0}, BAD},  /* reserved bit 2 */
    {MAT, 6, {0, 0x20, 232, 24, 0, 0}, BAD},  /* reserved bit 5 */
    {MAT, 6, {0, 0x03, 232, 24, 0, 0}, BAD},  /* kind 3 */
    {MAT, 6, {0, 0x01, 0, 0, 0, 0}, BAD},     /* SMOOTH, 0 shades */
    {MAT, 6, {0, 0x01, 0, 65, 0, 0}, BAD},    /* 65 shades */
    {MAT, 6, {0, 0x01, 192, 64, 0, 0}, OK},   /* ends at 255 */
    {MAT, 6, {0, 0x00, 232, 25, 0, 0}, BAD},  /* colour + shades = 257 */
    {MAT, 6, {0, 0x00, 232, 24, 1, 0}, BAD},  /* FLAT with a pattern */
    {MAT, 6, {0, 0x00, 232, 24, 0, 1}, BAD},  /* FLAT with a tex_size */
    {MAT, 6, {0, 0x02, 15, 0, 255, 0}, OK},   /* TEXTURE 1 x 1, last pattern */
    {MAT, 6, {0, 0x02, 0x10, 0, 0, 0}, BAD},  /* bank > 15 */
    {MAT, 6, {0, 0x02, 0, 1, 0, 0}, BAD},     /* TEXTURE with shades */
    {MAT, 6, {0, 0x02, 0, 0, 0, 3}, BAD},     /* tex_size 3 */
    {MAT, 6, {0, 0x02, 0, 0, 252, 1}, OK},    /* 2 x 2 from 252: 252..255 */
    {MAT, 6, {0, 0x02, 0, 0, 253, 1}, BAD},   /* 253..256 */
    {MAT, 6, {0, 0x02, 0, 0, 240, 2}, OK},    /* 4 x 4 from 240: 240..255 */
    {MAT, 6, {0, 0x02, 0, 0, 241, 2}, BAD},
    /* MESH: id, verts u16, tris u16 */
    {MESH, 5, {63, 0, 8, 0, 8}, OK}, /* 2048, 2048 */
    {MESH, 5, {64, 1, 0, 1, 0}, BAD},
    {MESH, 5, {0, 0, 0, 1, 0}, BAD},  /* 0 vertices */
    {MESH, 5, {0, 1, 8, 1, 0}, BAD},  /* 2049 vertices */
    {MESH, 5, {0, 1, 0, 0, 0}, BAD},  /* 0 triangles */
    {MESH, 5, {0, 1, 0, 1, 8}, BAD},  /* 2049 triangles */
    /* VERTS: mesh, first u16, one vertex */
    {VTX, 12, {63, 0xFF, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0}, OK}, /* entry 2047 */
    {VTX, 12, {64, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, BAD},   /* mesh id */
    {VTX, 12, {0, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0}, BAD},    /* entry 2048: no mesh has it */
    {VTX, 12, {0, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0, 0}, BAD},
    /* TRIS: mesh, first u16, a, b, c u16, material, 6 x uv */
    {TRI, 16, {63, 0xFF, 7, 0xFF, 7, 0xFF, 7, 0xFF, 7, 63, 1, 2, 3, 4, 5, 6}, OK},
    {TRI, 16, {64, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, BAD}, /* mesh id */
    {TRI, 16, {0, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, BAD},  /* entry 2048 */
    {TRI, 16, {0, 0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, BAD},  /* a = 2048 */
    {TRI, 16, {0, 0, 0, 0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0}, BAD},  /* b = 2048 */
    {TRI, 16, {0, 0, 0, 0, 0, 0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 0}, BAD},  /* c = 2048 */
    {TRI, 16, {0, 0, 0, 0, 0, 0, 0, 0, 0, 64, 0, 0, 0, 0, 0, 0}, BAD}, /* material 64 */
    /* OBJECT: id, mesh, flags, ... */
    {OBJ, 17, {63, 63, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}, OK},
    {OBJ, 17, {64, 0, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}, BAD}, /* id */
    {OBJ, 17, {0, 64, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}, BAD}, /* mesh */
    {OBJ, 17, {0, 0, 0x81, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}, BAD},  /* flag bit 0 */
    {OBJ, 17, {0, 0, 0x40, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}, BAD},  /* flag bit 6 */
};

#undef VP
#undef CAM
#undef MAT
#undef MESH
#undef VTX
#undef TRI
#undef OBJ
#undef BAD
#undef OK

static void test_gpu_3d_bad_value(void) {
    static haltz_gpu_cmd_t cmd;
    uint8_t buf[HALTZ_MAX_PAYLOAD];
    size_t n = 0;

    /* unpack: every rule; pack refuses the same struct (repacking what unpack decoded) */
    for (size_t i = 0; i < sizeof(g_raw3d) / sizeof(g_raw3d[0]); i++) {
        const raw3d_t *r = &g_raw3d[i];
        haltz_err_t got = haltz_gpu_cmd_unpack(&cmd, r->type, r->bytes, r->len);
        if (got != r->want) {
            printf("  case %u (type 0x%02X): got %d, want %d\n", (unsigned)i, r->type, got,
                   r->want);
        }
        CHECK(got == r->want);
        CHECK(haltz_gpu_cmd_pack(&cmd, buf, sizeof(buf), &n) == r->want);
        if (r->want == HALTZ_OK) {
            CHECK(n == r->len && memcmp(buf, r->bytes, n) == 0);
        }
    }

    /* a bad entry later in a message spoils the whole message */
    static haltz_gpu_3d_tris_t ts;
    memset(&ts, 0, sizeof(ts));
    ts.count = 3;
    ts.t[2].c = HALTZ_GPU_3D_POOL_VERTS;
    CHECK(haltz_gpu_3d_tris_pack(&ts, buf, sizeof(buf), &n) == HALTZ_ERR_BAD_VALUE);
    ts.t[2].c = 0;
    ts.t[1].material = HALTZ_GPU_3D_MATERIALS;
    CHECK(haltz_gpu_3d_tris_pack(&ts, buf, sizeof(buf), &n) == HALTZ_ERR_BAD_VALUE);
    ts.t[1].material = 0;
    CHECK(haltz_gpu_3d_tris_pack(&ts, buf, sizeof(buf), &n) == HALTZ_OK && n == 3 + 3 * 13);
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_TRIS, buf, n) == HALTZ_OK);
    buf[3 + 2 * 13 + 5] = 0x08; /* high byte of the third triangle's c: 2048 */
    CHECK(haltz_gpu_cmd_unpack(&cmd, HALTZ_MSG_GPU_3D_TRIS, buf, n) == HALTZ_ERR_BAD_VALUE);

    /* pack-only: element counts the length would rule out */
    CHECK(haltz_gpu_3d_tris_pack(&ts, buf, 3 + 3 * 13 - 1, &n) == HALTZ_ERR_NO_SPACE);
    ts.count = 0;
    CHECK(haltz_gpu_3d_tris_pack(&ts, buf, sizeof(buf), &n) == HALTZ_ERR_BAD_VALUE);
    ts.count = HALTZ_GPU_3D_TRIS_MAX + 1;
    CHECK(haltz_gpu_3d_tris_pack(&ts, buf, sizeof(buf), &n) == HALTZ_ERR_BAD_VALUE);
    static haltz_gpu_3d_verts_t vs;
    memset(&vs, 0, sizeof(vs));
    vs.count = 0;
    CHECK(haltz_gpu_3d_verts_pack(&vs, buf, sizeof(buf), &n) == HALTZ_ERR_BAD_VALUE);
    vs.count = HALTZ_GPU_3D_VERTS_MAX + 1;
    CHECK(haltz_gpu_3d_verts_pack(&vs, buf, sizeof(buf), &n) == HALTZ_ERR_BAD_VALUE);
    vs.count = 2;
    vs.first = HALTZ_GPU_3D_POOL_VERTS - 1;
    CHECK(haltz_gpu_3d_verts_pack(&vs, buf, sizeof(buf), &n) == HALTZ_ERR_BAD_VALUE);
    vs.first = 0;
    CHECK(haltz_gpu_3d_verts_pack(&vs, buf, 3 + 9 * 2 - 1, &n) == HALTZ_ERR_NO_SPACE);
    CHECK(haltz_gpu_3d_verts_pack(&vs, buf, 3 + 9 * 2, NULL) == HALTZ_OK);

    /* buffer too small and NULL arguments, every fixed-size 3D message */
    haltz_gpu_3d_viewport_t vp = {0, 0, 8, 8};
    CHECK(haltz_gpu_3d_viewport_pack(&vp, buf, 7, &n) == HALTZ_ERR_NO_SPACE);
    CHECK(haltz_gpu_3d_viewport_pack(&vp, NULL, 8, &n) == HALTZ_ERR_ARG);
    CHECK(haltz_gpu_3d_viewport_pack(NULL, buf, 8, &n) == HALTZ_ERR_ARG);
    haltz_gpu_3d_camera_t cam = {0, 0, 0, 0, 0, 0, 90, 16, 4096};
    CHECK(haltz_gpu_3d_camera_pack(&cam, buf, 16, &n) == HALTZ_ERR_NO_SPACE);
    haltz_gpu_3d_light_t li = {0, 0, 0, 0};
    CHECK(haltz_gpu_3d_light_pack(&li, buf, 5, &n) == HALTZ_ERR_NO_SPACE);
    CHECK(haltz_gpu_3d_light_pack(NULL, buf, 6, &n) == HALTZ_ERR_ARG);
    haltz_gpu_3d_material_t mat = {0, 0, 232, 24, 0, 0};
    CHECK(haltz_gpu_3d_material_pack(&mat, buf, 5, &n) == HALTZ_ERR_NO_SPACE);
    haltz_gpu_3d_mesh_t me = {0, 1, 1};
    CHECK(haltz_gpu_3d_mesh_pack(&me, buf, 4, &n) == HALTZ_ERR_NO_SPACE);
    haltz_gpu_3d_object_t ob = {0, 0, 0, 0, 0, 0, 0, 0, 0, 256};
    CHECK(haltz_gpu_3d_object_pack(&ob, buf, 16, &n) == HALTZ_ERR_NO_SPACE);
    CHECK(haltz_gpu_3d_object_unpack(NULL, buf, 17) == HALTZ_ERR_ARG);
}

static int glyph_blank(const uint8_t *g) {
    for (int i = 0; i < HALTZ_GPU_GLYPH_BYTES; i++) {
        if (g[i] != 0) {
            return 0;
        }
    }
    return 1;
}

static void test_gpu_tables(void) {
    const uint16_t *pal = haltz_gpu_default_palette;
    CHECK(pal[HALTZ_COLOR_BACKDROP] == 0x0000);
    CHECK(pal[HALTZ_COLOR_WHITE] == 0xFFFF);
    CHECK(pal[HALTZ_COLOR_BLACK] == 0x0000);          /* cube 0,0,0 */
    CHECK(pal[HALTZ_COLOR_CUBE_FIRST + 215] == 0xFFFF); /* cube 5,5,5 */
    CHECK(pal[HALTZ_COLOR_CUBE_FIRST + 36 * 5] == 0xF800); /* cube 5,0,0 = pure red */
    CHECK(pal[HALTZ_COLOR_GREY_FIRST] == HALTZ_GPU_RGB565(8, 8, 8));
    CHECK(pal[255] == HALTZ_GPU_RGB565(238, 238, 238));
    /* System colours are all different and none is black. */
    for (int i = 1; i <= 15; i++) {
        CHECK(pal[i] != 0);
        for (int j = 1; j < i; j++) {
            CHECK(pal[i] != pal[j]);
        }
    }

    const uint8_t (*font)[HALTZ_GPU_GLYPH_BYTES] = haltz_gpu_default_font;
    for (int c = 0; c < 0x20; c++) {
        CHECK(glyph_blank(font[c]));
    }
    CHECK(glyph_blank(font[' ']) && glyph_blank(font[0x7F]));
    int ascii_ok = 1;
    for (int c = 0x21; c <= 0x7E; c++) {
        /* Visible, unique, and inside columns 1-5 so neighbours never touch. */
        ascii_ok &= !glyph_blank(font[c]);
        for (int r = 0; r < HALTZ_GPU_GLYPH_BYTES; r++) {
            ascii_ok &= (font[c][r] & 0x83) == 0;
        }
        for (int d = 0x21; d < c; d++) {
            ascii_ok &= memcmp(font[c], font[d], HALTZ_GPU_GLYPH_BYTES) != 0;
        }
    }
    CHECK(ascii_ok);
    CHECK(font[HALTZ_GLYPH_BOX_H][3] == 0xFF);
    CHECK(font[HALTZ_GLYPH_BOX_V][0] == 0x10 && font[HALTZ_GLYPH_BOX_V][7] == 0x10);
    CHECK(font[HALTZ_GLYPH_BOX_CROSS][3] == 0xFF && font[HALTZ_GLYPH_BOX_CROSS][0] == 0x10);
    CHECK(font[HALTZ_GLYPH_BLOCK_FULL][0] == 0xFF && font[HALTZ_GLYPH_BLOCK_FULL][7] == 0xFF);
    CHECK(font[HALTZ_GLYPH_BLOCK_LEFT][4] == 0xF0 && font[HALTZ_GLYPH_BLOCK_LOWER][3] == 0x00);
    CHECK(font[HALTZ_GLYPH_SHADE_MEDIUM][0] == 0xAA && font[HALTZ_GLYPH_SHADE_MEDIUM][1] == 0x55);
    for (int c = HALTZ_GLYPH_SHADE_DARK + 1; c < 256; c++) {
        CHECK(glyph_blank(font[c]));
    }
}

/* ---- I/O link (docs/io-protocol-v1.md) --------------------------------------------------- */

static void test_io_msg_table(void) {
    CHECK(HALTZ_PROTO_VERSION == 5);
    /* I/O board -> S3 in 0x40-0x4F, S3 -> I/O board in 0x50-0x6F. */
    const uint8_t up[] = {HALTZ_MSG_IO_KEYS, HALTZ_MSG_IO_STICK, HALTZ_MSG_IO_KNOB,
                          HALTZ_MSG_IO_DEVICE, HALTZ_MSG_IO_STATUS};
    const uint8_t down[] = {HALTZ_MSG_IO_LED,     HALTZ_MSG_IO_TONE,   HALTZ_MSG_IO_NOTES,
                            HALTZ_MSG_IO_SFX,     HALTZ_MSG_IO_STOP,   HALTZ_MSG_IO_VOLUME,
                            HALTZ_MSG_IO_STICK_CAL, HALTZ_MSG_IO_BT};
    for (size_t i = 0; i < sizeof(up); i++) {
        CHECK(up[i] >= 0x40 && up[i] <= 0x4F);
    }
    for (size_t i = 0; i < sizeof(down); i++) {
        CHECK(down[i] >= 0x50 && down[i] <= 0x6F);
    }
    CHECK(HALTZ_MSG_IO_KEYS_MIN_LEN == 1 && HALTZ_MSG_IO_KEYS_MAX_LEN == 11);
    CHECK(HALTZ_MSG_IO_STICK_LEN == 5 && HALTZ_MSG_IO_KNOB_LEN == 1);
    CHECK(HALTZ_MSG_IO_DEVICE_LEN == 8 && HALTZ_MSG_IO_STATUS_LEN == 16);
    CHECK(HALTZ_MSG_IO_LED_LEN == 7 && HALTZ_MSG_IO_TONE_LEN == 5);
    CHECK(HALTZ_MSG_IO_NOTES_MIN_LEN == 5 && HALTZ_MSG_IO_NOTES_MAX_LEN == 3 + 2 * 126);
    CHECK(HALTZ_MSG_IO_SFX_LEN == 2 && HALTZ_MSG_IO_STOP_LEN == 1);
    CHECK(HALTZ_MSG_IO_VOLUME_LEN == 2 && HALTZ_MSG_IO_STICK_CAL_LEN == 0);
    CHECK(HALTZ_MSG_IO_BT_LEN == 1);
    CHECK(strcmp(haltz_msg_name(0x4F), "IO_STATUS") == 0);
    CHECK(strcmp(haltz_msg_name(0x57), "IO_BT") == 0);
    CHECK(haltz_msg_check(HALTZ_MSG_IO_KEYS, 0) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_msg_check(HALTZ_MSG_IO_KEYS, 12) == HALTZ_ERR_BAD_LEN);
    CHECK(HALTZ_IO_SFX_COUNT == 13);
    /* The longest frame fits the decoder and the idle-flush time is far above a byte time. */
    CHECK(HALTZ_MSG_IO_NOTES_MAX_LEN + HALTZ_FRAME_OVERHEAD <= HALTZ_MAX_FRAME);
    CHECK(HALTZ_IO_IDLE_FLUSH_MS * HALTZ_IO_BAUD / 10 / 1000 > 50); /* > 50 byte times */
}

static void test_io_wire_layout(void) {
    uint8_t b[HALTZ_MAX_PAYLOAD];
    size_t n = 0;

    haltz_io_stick_t st = {.x = -2, .y = 1000, .buttons = HALTZ_IO_BTN_STICK};
    CHECK(haltz_io_stick_pack(&st, b, sizeof(b), &n) == HALTZ_OK && n == 5);
    CHECK(b[0] == 0xFE && b[1] == 0xFF && b[2] == 0xE8 && b[3] == 0x03 && b[4] == 0x01);

    haltz_io_keys_t k = {.modifiers = HALTZ_IO_MOD_LSHIFT, .count = 2, .usages = {0x04, 0x2C}};
    CHECK(haltz_io_keys_pack(&k, b, sizeof(b), &n) == HALTZ_OK && n == 3);
    CHECK(b[0] == 0x02 && b[1] == 0x04 && b[2] == 0x2C);

    haltz_io_led_t led = {.mode = HALTZ_IO_LED_CODE, .r = 255, .g = 1, .b = 2,
                          .period_ms = 0x1234, .count = 3};
    CHECK(haltz_io_led_pack(&led, b, sizeof(b), &n) == HALTZ_OK && n == 7);
    CHECK(b[0] == 5 && b[1] == 255 && b[2] == 1 && b[3] == 2 && b[4] == 0x34 && b[5] == 0x12 &&
          b[6] == 3);

    haltz_io_notes_t nt = {.voice = 1, .flags = HALTZ_IO_NOTES_REPLACE | HALTZ_IO_NOTES_LOOP,
                           .tick_ms = 50, .count = 2,
                           .notes = {{.note = 69, .ticks = 4}, {.note = 0, .ticks = 1}}};
    CHECK(haltz_io_notes_pack(&nt, b, sizeof(b), &n) == HALTZ_OK && n == 7);
    CHECK(b[0] == 1 && b[1] == 3 && b[2] == 50 && b[3] == 69 && b[4] == 4 && b[5] == 0 &&
          b[6] == 1);

    haltz_io_status_t s = {.uptime_ms = 0x01020304, .rx_frames = 0x0506, .crc_errors = 7,
                           .cmd_errors = 8, .rx_overruns = 9, .flags = 0x11, .devices = 0x01,
                           .tune_free = {255, 10}};
    CHECK(haltz_io_status_pack(&s, b, sizeof(b), &n) == HALTZ_OK && n == 16);
    const uint8_t want[16] = {0x04, 0x03, 0x02, 0x01, 0x06, 0x05, 7, 0, 8, 0, 9, 0,
                              0x11, 0x01, 255,  10};
    CHECK(memcmp(b, want, 16) == 0);

    haltz_io_device_t d = {.slot = 3, .state = 1, .kind = HALTZ_IO_DEV_KEYBOARD, .battery = 200,
                           .vendor_id = 0xABCD, .product_id = 0x0102};
    CHECK(haltz_io_device_pack(&d, b, sizeof(b), &n) == HALTZ_OK && n == 8);
    CHECK(b[0] == 3 && b[1] == 1 && b[2] == 1 && b[3] == 200 && b[4] == 0xCD && b[5] == 0xAB &&
          b[6] == 0x02 && b[7] == 0x01);
}

static void test_io_roundtrip(void) {
    uint8_t b[HALTZ_MAX_PAYLOAD];
    size_t n = 0;

    haltz_io_keys_t k = {.modifiers = 0xA5, .count = 10,
                         .usages = {4, 5, 6, 7, 0x28, 0x2C, 0x3A, 0x4F, 0x52, 0xDF}};
    haltz_io_keys_t k2;
    CHECK(haltz_io_keys_pack(&k, b, sizeof(b), &n) == HALTZ_OK && n == 11);
    CHECK(haltz_io_keys_unpack(&k2, b, n) == HALTZ_OK);
    CHECK(k2.modifiers == 0xA5 && k2.count == 10 && memcmp(k2.usages, k.usages, 10) == 0);
    haltz_io_keys_t none = {.modifiers = HALTZ_IO_MOD_RCTRL, .count = 0};
    CHECK(haltz_io_keys_pack(&none, b, sizeof(b), &n) == HALTZ_OK && n == 1);
    CHECK(haltz_io_keys_unpack(&k2, b, n) == HALTZ_OK && k2.count == 0 && k2.modifiers == 0x10);

    haltz_io_stick_t st = {.x = -1000, .y = 345, .buttons = HALTZ_IO_BTN_ALL}, st2;
    CHECK(haltz_io_stick_pack(&st, b, sizeof(b), &n) == HALTZ_OK);
    CHECK(haltz_io_stick_unpack(&st2, b, n) == HALTZ_OK);
    CHECK(st2.x == -1000 && st2.y == 345 && st2.buttons == 3);

    haltz_io_knob_t kn = {.value = 200}, kn2;
    CHECK(haltz_io_knob_pack(&kn, b, sizeof(b), &n) == HALTZ_OK);
    CHECK(haltz_io_knob_unpack(&kn2, b, n) == HALTZ_OK && kn2.value == 200);

    haltz_io_status_t s = {.uptime_ms = 123456789u, .rx_frames = 65535, .flags = 0x1F,
                           .devices = 0x0F, .tune_free = {1, 2}}, s2;
    CHECK(haltz_io_status_pack(&s, b, sizeof(b), &n) == HALTZ_OK);
    CHECK(haltz_io_status_unpack(&s2, b, n) == HALTZ_OK);
    CHECK(s2.uptime_ms == 123456789u && s2.rx_frames == 65535 && s2.flags == 0x1F &&
          s2.devices == 0x0F && s2.tune_free[0] == 1 && s2.tune_free[1] == 2);

    haltz_io_device_t d = {.slot = 0, .state = 0, .kind = HALTZ_IO_DEV_GAMEPAD}, d2;
    CHECK(haltz_io_device_pack(&d, b, sizeof(b), &n) == HALTZ_OK);
    CHECK(haltz_io_device_unpack(&d2, b, n) == HALTZ_OK && d2.kind == 3 && d2.state == 0);

    /* Every S3 -> I/O command through the union, both ways. */
    haltz_io_cmd_t cmds[9];
    memset(cmds, 0, sizeof(cmds));
    cmds[0].type = HALTZ_MSG_IO_LED;
    cmds[0].u.led = (haltz_io_led_t){.mode = HALTZ_IO_LED_BREATHE, .b = 255, .period_ms = 2000};
    cmds[1].type = HALTZ_MSG_IO_TONE;
    cmds[1].u.tone = (haltz_io_tone_t){.voice = 1, .hz = 20000, .ms = 65535};
    cmds[2].type = HALTZ_MSG_IO_NOTES;
    cmds[2].u.notes.voice = 0;
    cmds[2].u.notes.flags = HALTZ_IO_NOTES_FLAGS;
    cmds[2].u.notes.tick_ms = 255;
    cmds[2].u.notes.count = HALTZ_IO_NOTES_MAX;
    for (int i = 0; i < HALTZ_IO_NOTES_MAX; i++) {
        cmds[2].u.notes.notes[i].note = (uint8_t)(i % 3 == 0 ? 0 : 12 + i % 116);
        cmds[2].u.notes.notes[i].ticks = (uint8_t)(1 + i);
    }
    cmds[3].type = HALTZ_MSG_IO_SFX;
    cmds[3].u.sfx = (haltz_io_sfx_msg_t){.id = HALTZ_IO_SFX_HIT, .voice = 1};
    cmds[4].type = HALTZ_MSG_IO_STOP;
    cmds[4].u.stop.voices = HALTZ_IO_VOICES_ALL;
    cmds[5].type = HALTZ_MSG_IO_VOLUME;
    cmds[5].u.volume = (haltz_io_volume_t){.voices = 2, .level = 77};
    cmds[6].type = HALTZ_MSG_IO_STICK_CAL;
    cmds[7].type = HALTZ_MSG_IO_BT;
    cmds[7].u.bt.action = HALTZ_IO_BT_FORGET;
    cmds[8].type = HALTZ_MSG_IO_LED;
    cmds[8].u.led = (haltz_io_led_t){.mode = HALTZ_IO_LED_FADE, .period_ms = 0};
    for (size_t i = 0; i < sizeof(cmds) / sizeof(cmds[0]); i++) {
        haltz_io_cmd_t back;
        memset(&back, 0xEE, sizeof(back));
        CHECK(haltz_io_cmd_pack(&cmds[i], b, sizeof(b), &n) == HALTZ_OK);
        CHECK(haltz_msg_check(cmds[i].type, n) == HALTZ_OK);
        CHECK(haltz_io_cmd_unpack(&back, cmds[i].type, n ? b : NULL, n) == HALTZ_OK);
        CHECK(back.type == cmds[i].type);
        uint8_t b2[HALTZ_MAX_PAYLOAD];
        size_t n2 = 0;
        CHECK(haltz_io_cmd_pack(&back, b2, sizeof(b2), &n2) == HALTZ_OK);
        CHECK(n2 == n && memcmp(b, b2, n) == 0);
    }
    CHECK(cmds[2].u.notes.count == 126);
}

static void test_io_bad(void) {
    uint8_t b[HALTZ_MAX_PAYLOAD];
    size_t n = 0;
    haltz_io_cmd_t c;

    /* Values that pack refuses (and unpack would too). */
    haltz_io_keys_t k = {.count = 1, .usages = {0x03}};
    CHECK(haltz_io_keys_pack(&k, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE); /* rollover code */
    k.usages[0] = 0xE0;
    CHECK(haltz_io_keys_pack(&k, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE); /* a modifier */
    k = (haltz_io_keys_t){.count = 2, .usages = {0x04, 0x04}};
    CHECK(haltz_io_keys_pack(&k, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE); /* duplicate */
    k.count = 11;
    CHECK(haltz_io_keys_pack(&k, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);

    haltz_io_stick_t st = {.x = 1001};
    CHECK(haltz_io_stick_pack(&st, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);
    st = (haltz_io_stick_t){.y = -1001};
    CHECK(haltz_io_stick_pack(&st, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);
    st = (haltz_io_stick_t){.buttons = 0x04};
    CHECK(haltz_io_stick_pack(&st, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);

    haltz_io_device_t d = {.slot = 4};
    CHECK(haltz_io_device_pack(&d, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);
    d = (haltz_io_device_t){.kind = 4};
    CHECK(haltz_io_device_pack(&d, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);

    haltz_io_led_t led = {.mode = 6};
    CHECK(haltz_io_led_pack(&led, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);
    led = (haltz_io_led_t){.mode = HALTZ_IO_LED_BLINK, .period_ms = 19};
    CHECK(haltz_io_led_pack(&led, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);
    led = (haltz_io_led_t){.mode = HALTZ_IO_LED_CODE, .period_ms = 400, .count = 0};
    CHECK(haltz_io_led_pack(&led, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);
    led.count = 16;
    CHECK(haltz_io_led_pack(&led, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);
    led = (haltz_io_led_t){.mode = HALTZ_IO_LED_SOLID, .count = 1};
    CHECK(haltz_io_led_pack(&led, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);
    led = (haltz_io_led_t){.mode = HALTZ_IO_LED_FLASH, .period_ms = 0};
    CHECK(haltz_io_led_pack(&led, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);
    led = (haltz_io_led_t){.mode = HALTZ_IO_LED_SOLID, .period_ms = 999}; /* ignored: OK */
    CHECK(haltz_io_led_pack(&led, b, sizeof(b), &n) == HALTZ_OK);

    haltz_io_tone_t t = {.voice = 2, .hz = 440};
    CHECK(haltz_io_tone_pack(&t, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);
    t = (haltz_io_tone_t){.hz = 19};
    CHECK(haltz_io_tone_pack(&t, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);
    t.hz = 20001;
    CHECK(haltz_io_tone_pack(&t, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);
    t.hz = 0;
    CHECK(haltz_io_tone_pack(&t, b, sizeof(b), &n) == HALTZ_OK);

    haltz_io_notes_t nt = {.tick_ms = 10, .count = 1, .notes = {{.note = 11, .ticks = 1}}};
    CHECK(haltz_io_notes_pack(&nt, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE); /* below C0 */
    nt.notes[0] = (haltz_io_note_t){.note = 128, .ticks = 1};
    CHECK(haltz_io_notes_pack(&nt, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);
    nt.notes[0] = (haltz_io_note_t){.note = 60, .ticks = 0};
    CHECK(haltz_io_notes_pack(&nt, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);
    nt.notes[0].ticks = 1;
    nt.tick_ms = 0;
    CHECK(haltz_io_notes_pack(&nt, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);
    nt.tick_ms = 1;
    nt.flags = 0x08;
    CHECK(haltz_io_notes_pack(&nt, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);
    nt.flags = 0;
    nt.count = 0;
    CHECK(haltz_io_notes_pack(&nt, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);
    nt.count = 1;
    CHECK(haltz_io_notes_pack(&nt, b, 4, &n) == HALTZ_ERR_NO_SPACE);
    CHECK(haltz_io_notes_pack(&nt, b, 5, &n) == HALTZ_OK && n == 5);

    haltz_io_sfx_msg_t sfx = {.id = HALTZ_IO_SFX_COUNT};
    CHECK(haltz_io_sfx_pack(&sfx, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);
    haltz_io_stop_t stop = {.voices = 0};
    CHECK(haltz_io_stop_pack(&stop, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);
    stop.voices = 0x04;
    CHECK(haltz_io_stop_pack(&stop, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);
    haltz_io_volume_t vol = {.voices = 0x83, .level = 1};
    CHECK(haltz_io_volume_pack(&vol, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);
    haltz_io_bt_t bt = {.action = 3};
    CHECK(haltz_io_bt_pack(&bt, b, sizeof(b), &n) == HALTZ_ERR_BAD_VALUE);

    /* Lengths. IO_NOTES needs an odd length (3 header bytes + 2 per note). */
    const uint8_t six[6] = {0, 0, 10, 60, 1, 0};
    CHECK(haltz_io_cmd_unpack(&c, HALTZ_MSG_IO_NOTES, six, 6) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_io_cmd_unpack(&c, HALTZ_MSG_IO_NOTES, six, 5) == HALTZ_OK);
    CHECK(c.u.notes.count == 1 && c.u.notes.notes[0].note == 60);
    CHECK(haltz_io_cmd_unpack(&c, HALTZ_MSG_IO_LED, six, 6) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_io_cmd_unpack(&c, HALTZ_MSG_IO_STICK_CAL, six, 1) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_io_cmd_unpack(&c, HALTZ_MSG_IO_STICK_CAL, NULL, 0) == HALTZ_OK);

    /* Unpack applies the value rules too. */
    const uint8_t bad_led[7] = {HALTZ_IO_LED_BLINK, 1, 2, 3, 5, 0, 0}; /* period 5 */
    CHECK(haltz_io_cmd_unpack(&c, HALTZ_MSG_IO_LED, bad_led, 7) == HALTZ_ERR_BAD_VALUE);
    const uint8_t bad_stick[5] = {0xE9, 0x03, 0, 0, 0}; /* x = 1001 */
    haltz_io_stick_t st2;
    CHECK(haltz_io_stick_unpack(&st2, bad_stick, 5) == HALTZ_ERR_BAD_VALUE);
    const uint8_t dup_keys[3] = {0, 0x10, 0x10};
    haltz_io_keys_t k2;
    CHECK(haltz_io_keys_unpack(&k2, dup_keys, 3) == HALTZ_ERR_BAD_VALUE);

    /* Types the command unpacker doesn't take. */
    CHECK(haltz_io_cmd_unpack(&c, HALTZ_MSG_IO_KEYS, b, 1) == HALTZ_ERR_UNKNOWN_TYPE);
    CHECK(haltz_io_cmd_unpack(&c, HALTZ_MSG_HELLO, b, 7) == HALTZ_ERR_UNKNOWN_TYPE);
    CHECK(haltz_io_cmd_unpack(&c, HALTZ_MSG_GPU_INIT, NULL, 0) == HALTZ_ERR_UNKNOWN_TYPE);
    c.type = HALTZ_MSG_IO_STATUS;
    CHECK(haltz_io_cmd_pack(&c, b, sizeof(b), &n) == HALTZ_ERR_UNKNOWN_TYPE);

    /* Arguments and space. */
    CHECK(haltz_io_cmd_unpack(NULL, HALTZ_MSG_IO_STOP, b, 1) == HALTZ_ERR_ARG);
    CHECK(haltz_io_stop_unpack(&stop, NULL, 1) == HALTZ_ERR_ARG);
    stop.voices = 1;
    CHECK(haltz_io_stop_pack(&stop, NULL, 8, &n) == HALTZ_ERR_ARG);
    haltz_io_status_t s = {0};
    CHECK(haltz_io_status_pack(&s, b, 15, &n) == HALTZ_ERR_NO_SPACE);
    haltz_io_keys_t k3 = {.count = 3, .usages = {4, 5, 6}};
    CHECK(haltz_io_keys_pack(&k3, b, 3, &n) == HALTZ_ERR_NO_SPACE);
    CHECK(haltz_io_keys_pack(&k3, b, 4, &n) == HALTZ_OK && n == 4);
}

/* Frames through the encoder and decoder, with the UART idle flush after a false SYNC. */
static void test_io_stream(void) {
    uint8_t stream[1024];
    size_t len = 0;
    uint8_t p[HALTZ_MAX_PAYLOAD];
    size_t n = 0;

    /* A false SYNC announcing a long frame that never comes (line noise), then silence. */
    const uint8_t noise[] = {0x00, HALTZ_SYNC, 0x41, 200, 0x12};
    haltz_decoder_t dec;
    haltz_decoder_init(&dec);
    events_t ev = {0};
    feed_all(&dec, noise, sizeof(noise), &ev);
    CHECK(ev.frames == 0);
    on_result(&dec, haltz_decoder_flush(&dec), &ev); /* the receiver's 10 ms idle flush */
    CHECK(dec.flushes == 1);

    haltz_io_stick_t st = {.x = 500, .y = -500, .buttons = 1};
    CHECK(haltz_io_stick_pack(&st, p, sizeof(p), &n) == HALTZ_OK);
    len += make_frame(HALTZ_MSG_IO_STICK, p, n, stream + len);
    haltz_io_keys_t k = {.modifiers = 0, .count = 1, .usages = {0x0B}};
    CHECK(haltz_io_keys_pack(&k, p, sizeof(p), &n) == HALTZ_OK);
    len += make_frame(HALTZ_MSG_IO_KEYS, p, n, stream + len);
    haltz_io_notes_t nt = {.voice = 0, .tick_ms = 1, .count = HALTZ_IO_NOTES_MAX};
    for (int i = 0; i < nt.count; i++) {
        nt.notes[i] = (haltz_io_note_t){.note = (uint8_t)(48 + i % 24), .ticks = 2};
    }
    CHECK(haltz_io_notes_pack(&nt, p, sizeof(p), &n) == HALTZ_OK && n == 255);
    len += make_frame(HALTZ_MSG_IO_NOTES, p, n, stream + len);
    len += make_frame(HALTZ_MSG_IO_STICK_CAL, NULL, 0, stream + len);

    feed_all(&dec, stream, len, &ev);
    CHECK(ev.frames == 4 && ev.crc_errors == 0);
    haltz_io_stick_t st2;
    CHECK(ev.last[0].type == HALTZ_MSG_IO_STICK &&
          haltz_io_stick_unpack(&st2, ev.last[0].payload, ev.last[0].len) == HALTZ_OK &&
          st2.x == 500 && st2.y == -500);
    CHECK(ev.last[1].type == HALTZ_MSG_IO_KEYS && ev.last[1].payload[1] == 0x0B);
    haltz_io_cmd_t c;
    CHECK(ev.last[2].type == HALTZ_MSG_IO_NOTES &&
          haltz_io_cmd_unpack(&c, ev.last[2].type, ev.last[2].payload, ev.last[2].len) ==
              HALTZ_OK &&
          c.u.notes.count == 126 && c.u.notes.notes[125].note == 48 + 125 % 24);
    CHECK(ev.last[3].type == HALTZ_MSG_IO_STICK_CAL && ev.last[3].len == 0);
}

#include "test_vm.inc"

/* ---- SPEED and the knob curve (HZI+) ---------------------------------------------------- */

static void test_speed_msg(void) {
    CHECK(HALTZ_MSG_SPEED == 0x05 && HALTZ_MSG_SPEED_LEN == 4);
    CHECK(strcmp(haltz_msg_name(0x05), "SPEED") == 0);
    CHECK(HALTZ_PROTO_VERSION == 5);
    haltz_speed_t a = {.knob = 200, .flags = HALTZ_SPEED_PAUSED, .interval_ms = 0x1234}, b = {0};
    uint8_t p[HALTZ_MSG_SPEED_LEN];
    CHECK(haltz_speed_pack(&a, p, sizeof p) == HALTZ_OK);
    CHECK(p[0] == 200 && p[1] == 0x01 && p[2] == 0x34 && p[3] == 0x12);
    CHECK(haltz_speed_unpack(&b, p, sizeof p) == HALTZ_OK);
    CHECK(b.knob == 200 && b.flags == HALTZ_SPEED_PAUSED && b.interval_ms == 0x1234);
    CHECK(haltz_speed_unpack(&b, p, 3) == HALTZ_ERR_BAD_LEN);
    CHECK(haltz_speed_pack(&a, p, 3) == HALTZ_ERR_NO_SPACE);
}

static void test_knob_curve(void) {
    CHECK(haltz_knob_bottom(0) && haltz_knob_bottom(7) && !haltz_knob_bottom(8));
    CHECK(haltz_knob_full(248) && haltz_knob_full(255) && !haltz_knob_full(247));
    const uint32_t ranges[][2] = {{1, 100000}, {5, 600}, {2, 100}, {17, 2000}, {1, 2}, {7, 7}};
    for (size_t r = 0; r < sizeof ranges / sizeof ranges[0]; r++) {
        uint32_t lo = ranges[r][0], hi = ranges[r][1];
        CHECK(haltz_knob_curve(0, lo, hi) == lo && haltz_knob_curve(8, lo, hi) == lo);
        CHECK(haltz_knob_curve(247, lo, hi) == hi && haltz_knob_curve(255, lo, hi) == hi);
        uint32_t prev = 0;
        for (int k = 0; k < 256; k++) {
            uint32_t v = haltz_knob_curve((uint8_t)k, lo, hi);
            CHECK(v >= prev && v >= lo && v <= hi);
            prev = v;
        }
    }
    /* Geometric: the middle of 1..100000 is about 316 (sqrt), a quarter in about 17.8. */
    uint32_t mid = haltz_knob_curve(8 + 239 / 2, 1, 100000);
    CHECK(mid >= 300 && mid <= 335);
    /* Each step of 1..100000 is x1.0493: check the ratio over 40 steps (x6.86) to 1 %. */
    uint32_t a = haltz_knob_curve(100, 1, 100000), b = haltz_knob_curve(140, 1, 100000);
    CHECK(b * 100u >= a * 679u && b * 100u <= a * 693u);
    CHECK(haltz_speed_interval_ms(600) == 17 && haltz_speed_interval_ms(5) == 2000);
    CHECK(haltz_speed_interval_ms(100000000) == 1 && haltz_speed_interval_ms(0) == 0xFFFF);
}

static void test_leds_plus(void) {
    /* shift order: the farthest chip first */
    const uint8_t chips[3] = {0x11, 0x22, 0x33};
    uint8_t o[3] = {0};
    haltz_leds_shift_order(chips, 3, o);
    CHECK(o[0] == 0x33 && o[1] == 0x22 && o[2] == 0x11);
    /* a model of a 595 chain: 24 bits MSB first land where they belong */
    uint32_t chain = 0; /* bit 8*k+i = chip k, QA+i */
    for (int b = 0; b < 3; b++) {
        for (int i = 7; i >= 0; i--) {
            uint32_t ser = (o[b] >> i) & 1u;
            /* each clock: chip k's QH moves to chip k+1's QA, everything up one */
            uint32_t next = 0;
            for (int k = 0; k < 3; k++) {
                uint32_t byte = (chain >> (8 * k)) & 0xFFu;
                uint32_t in = k == 0 ? ser : ((chain >> (8 * (k - 1) + 7)) & 1u);
                byte = ((byte << 1) | in) & 0xFFu;
                next |= byte << (8 * k);
            }
            chain = next;
        }
    }
    CHECK((chain & 0xFF) == 0x11 && ((chain >> 8) & 0xFF) == 0x22 && ((chain >> 16) & 0xFF) == 0x33);

    CHECK(haltz_leds_bar(0, 100) == 0x00 && haltz_leds_bar(1, 100) == 0x01);
    CHECK(haltz_leds_bar(50, 100) == 0x0F && haltz_leds_bar(51, 100) == 0x1F);
    CHECK(haltz_leds_bar(99, 100) == 0xFF && haltz_leds_bar(100, 100) == 0xFF);
    CHECK(haltz_leds_bar(200, 100) == 0xFF && haltz_leds_bar(5, 0) == 0x00);

    CHECK(haltz_leds_gpu_kind(HALTZ_MSG_GPU_PRESENT) == HALTZ_LEDS_GPU_PRESENT);
    CHECK(haltz_leds_gpu_kind(HALTZ_MSG_GPU_TEXT_PUT) == HALTZ_LEDS_GPU_TEXT);
    CHECK(haltz_leds_gpu_kind(HALTZ_MSG_GPU_TILE_PUT) == HALTZ_LEDS_GPU_TILE);
    CHECK(haltz_leds_gpu_kind(HALTZ_MSG_GPU_SPRITE_SET) == HALTZ_LEDS_GPU_SPRITE);
    CHECK(haltz_leds_gpu_kind(HALTZ_MSG_GPU_BMP_LINE) == HALTZ_LEDS_GPU_BITMAP);
    CHECK(haltz_leds_gpu_kind(HALTZ_MSG_GPU_3D_OBJECT) == HALTZ_LEDS_GPU_3D);
    CHECK(haltz_leds_gpu_kind(HALTZ_MSG_GPU_STATUS_REQ) == 0 && haltz_leds_gpu_kind(0x01) == 0);

    CHECK(haltz_leds_stick(0, 0, 0) == 0);
    CHECK(haltz_leds_stick(0, 1000, 0) == HALTZ_LEDS_IO_UP);
    CHECK(haltz_leds_stick(-1000, -1000, 1) ==
          (HALTZ_LEDS_IO_LEFT | HALTZ_LEDS_IO_DOWN | HALTZ_LEDS_IO_BUTTON));
    CHECK(haltz_leds_stick(400, 0, 0) == 0 && haltz_leds_stick(401, 0, 0) == HALTZ_LEDS_IO_RIGHT);

    haltz_leds_hold_t h = {0};
    haltz_leds_hold_hit(&h, 0x05, 1000, 80);
    CHECK(haltz_leds_hold_bits(&h, 1000) == 0x05 && haltz_leds_hold_bits(&h, 1079) == 0x05);
    haltz_leds_hold_hit(&h, 0x01, 1050, 80);
    CHECK(haltz_leds_hold_bits(&h, 1080) == 0x01 && haltz_leds_hold_bits(&h, 1130) == 0x00);
    haltz_leds_hold_hit(&h, 0x80, 0xFFFFFFF0u, 80); /* across the wrap */
    CHECK(haltz_leds_hold_bits(&h, 0x10) == 0x80 && haltz_leds_hold_bits(&h, 0x40) == 0x00);
    /* the I/O module's keyboard LEDs: five different bits next to the CPU link's */
    CHECK((HALTZ_LEDS_IO_KBD | HALTZ_LEDS_IO_KB_KEYS | HALTZ_LEDS_IO_SHIFT | HALTZ_LEDS_IO_CTRL |
           HALTZ_LEDS_IO_ALT | HALTZ_LEDS_IO_CPU | HALTZ_LEDS_IO_VOICE_A | HALTZ_LEDS_IO_VOICE_B) ==
          0xFF);
}

/* Two software UARTs wired TX -> RX both ways, ticked together. */
static void suart_run(haltz_suart_t *a, haltz_suart_t *b, int ticks) {
    int la = 1, lb = 1;
    for (int i = 0; i < ticks; i++) {
        int na = haltz_suart_tick(a, lb);
        int nb = haltz_suart_tick(b, la);
        la = na;
        lb = nb;
    }
}

static void test_soft_uart(void) {
    static haltz_suart_t a, b;
    haltz_suart_init(&a);
    haltz_suart_init(&b);
    CHECK(haltz_suart_tx_idle(&a) && haltz_suart_tx_free(&a) == HALTZ_SUART_RING);
    /* every byte value, both ways at once */
    uint8_t all[256], back[256];
    for (int i = 0; i < 256; i++) {
        all[i] = (uint8_t)i;
    }
    CHECK(haltz_suart_write(&a, all, 256) == 256);
    CHECK(haltz_suart_write(&b, all + 100, 50) == 50);
    suart_run(&a, &b, 256 * 10 * HALTZ_SUART_OVERSAMPLE + 8);
    CHECK(haltz_suart_tx_idle(&a) && haltz_suart_tx_idle(&b));
    CHECK(haltz_suart_read(&b, back, sizeof back) == 256 && memcmp(back, all, 256) == 0);
    CHECK(haltz_suart_read(&a, back, sizeof back) == 50 && memcmp(back, all + 100, 50) == 0);
    CHECK(b.rx_framing_errors == 0 && a.rx_framing_errors == 0);
    /* one byte takes exactly 10 bits: 0x55 = start 0, 1 0 1 0 1 0 1 0 (LSB first), stop 1 */
    haltz_suart_init(&a);
    uint8_t x = 0x55;
    haltz_suart_write(&a, &x, 1);
    int levels[11];
    for (int bit = 0; bit < 11; bit++) {
        for (int t = 0; t < HALTZ_SUART_OVERSAMPLE; t++) {
            int l = haltz_suart_tick(&a, 1);
            if (t == 0) {
                levels[bit] = l;
            }
        }
    }
    const int want[11] = {0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 1};
    CHECK(memcmp(levels, want, sizeof want) == 0);
    /* a missing stop bit: framing error, the byte is dropped, the next one is fine */
    haltz_suart_init(&b);
    const int bad[10] = {0, 1, 1, 1, 1, 1, 1, 1, 1, 0};
    for (int bit = 0; bit < 10; bit++) {
        for (int t = 0; t < HALTZ_SUART_OVERSAMPLE; t++) {
            haltz_suart_tick(&b, bad[bit]);
        }
    }
    for (int t = 0; t < 8; t++) {
        haltz_suart_tick(&b, 1);
    }
    CHECK(b.rx_framing_errors == 1 && b.rx_bytes == 0);
    /* a glitch shorter than half a bit is not a start bit */
    haltz_suart_tick(&b, 0);
    for (int t = 0; t < 20; t++) {
        haltz_suart_tick(&b, 1);
    }
    CHECK(b.rx_bytes == 0 && b.rx_framing_errors == 1);
    /* the ring is full: write takes what fits */
    haltz_suart_init(&a);
    CHECK(haltz_suart_write(&a, all, 256) == 256 && haltz_suart_write(&a, all, 256) == 256);
    CHECK(haltz_suart_write(&a, all, 1) == 0 && haltz_suart_tx_free(&a) == 0);
    /* a receiver whose clock is 3 % slow still reads every byte (re-syncs on each start bit):
     * modelled by the sender holding every 33rd tick one tick longer */
    haltz_suart_init(&a);
    haltz_suart_init(&b);
    haltz_suart_write(&a, all, 64);
    int la = 1;
    for (int i = 0; i < 64 * 10 * HALTZ_SUART_OVERSAMPLE * 2; i++) {
        haltz_suart_tick(&b, la);
        if (i % 33 != 0) {
            la = haltz_suart_tick(&a, 1);
        }
    }
    CHECK(haltz_suart_read(&b, back, sizeof back) == 64 && memcmp(back, all, 64) == 0);
}

/* A mode 3 SPI slave model: shifts MISO out on the falling edge, samples MOSI on the rising. */
typedef struct {
    const uint8_t *out;
    uint8_t got[8];
    int bitpos; /* bits done */
    int miso;
    int last_sck;
} spi_slave_t;

static void slave_see(spi_slave_t *sl, int cs, int sck, int mosi) {
    if (cs) {
        sl->last_sck = sck;
        return;
    }
    if (sl->last_sck == 1 && sck == 0) { /* falling: next bit out */
        sl->miso = (sl->out[sl->bitpos / 8] >> (7 - sl->bitpos % 8)) & 1;
    } else if (sl->last_sck == 0 && sck == 1) { /* rising: sample */
        sl->got[sl->bitpos / 8] |= (uint8_t)(mosi << (7 - sl->bitpos % 8));
        sl->bitpos++;
    }
    sl->last_sck = sck;
}

static void test_bbspi(void) {
    haltz_bbspi_t m;
    haltz_bbspi_init(&m);
    CHECK(!haltz_bbspi_busy(&m) && m.cs == 1 && m.sck == 1);
    const uint8_t tx[4] = {0xA5, 0x01, 0x80, 0xFF}, sl_out[4] = {0x3C, 0xFE, 0x00, 0x81};
    uint8_t rx[4] = {0};
    spi_slave_t sl = {.out = sl_out, .last_sck = 1, .miso = 0};
    haltz_bbspi_start(&m, tx, rx, 4);
    int ticks = 0, cs_low_ticks = 0;
    while (haltz_bbspi_busy(&m) && ticks < 1000) {
        haltz_bbspi_tick(&m, sl.miso);
        slave_see(&sl, m.cs, m.sck, m.mosi);
        cs_low_ticks += m.cs == 0;
        ticks++;
    }
    CHECK(ticks == 4 * 8 * 2 + 2); /* two ticks per bit, CS low and CS high */
    CHECK(m.cs == 1 && m.sck == 1);
    CHECK(memcmp(sl.got, tx, 4) == 0 && sl.bitpos == 32);
    CHECK(memcmp(rx, sl_out, 4) == 0);
    CHECK(cs_low_ticks == 4 * 8 * 2 + 1);
    /* NULL buffers: zeros out, input dropped */
    memset(&sl, 0, sizeof sl);
    sl.out = sl_out;
    sl.last_sck = 1;
    haltz_bbspi_start(&m, NULL, NULL, 2);
    while (haltz_bbspi_busy(&m)) {
        haltz_bbspi_tick(&m, sl.miso);
        slave_see(&sl, m.cs, m.sck, m.mosi);
    }
    CHECK(sl.got[0] == 0 && sl.got[1] == 0 && sl.bitpos == 16);
    haltz_bbspi_start(&m, tx, rx, 0);
    CHECK(!haltz_bbspi_busy(&m));
}

static void test_link_rate(void) {
    /* the message */
    CHECK(HALTZ_MSG_LINK_RATE == 0x04 && HALTZ_MSG_LINK_RATE_LEN == 5);
    haltz_link_rate_t a = {.mode = HALTZ_LINK_VISIBLE, .bits_per_s = 0x01020304u}, b = {0};
    uint8_t p[HALTZ_MSG_LINK_RATE_LEN];
    CHECK(haltz_link_rate_pack(&a, p, sizeof p) == HALTZ_OK);
    CHECK(p[0] == 2 && p[1] == 0x04 && p[4] == 0x01);
    CHECK(haltz_link_rate_unpack(&b, p, sizeof p) == HALTZ_OK && b.mode == 2 &&
          b.bits_per_s == 0x01020304u);
    p[0] = 3;
    CHECK(haltz_link_rate_unpack(&b, p, sizeof p) == HALTZ_ERR_BAD_VALUE);
    p[0] = 1;
    p[1] = p[2] = p[3] = p[4] = 0;
    CHECK(haltz_link_rate_unpack(&b, p, sizeof p) == HALTZ_ERR_BAD_VALUE);
    CHECK(haltz_link_rate_unpack(&b, p, 4) == HALTZ_ERR_BAD_LEN);

    /* knob ranges */
    haltz_bus_rate_t r = haltz_bus_rate(255);
    CHECK(r.mode == HALTZ_LINK_FAST && r.spi_hz == 10000000u && r.uart_baud == 115200u);
    CHECK(haltz_bus_rate(240).mode == HALTZ_LINK_FAST && haltz_bus_rate(240).step == 30);
    r = haltz_bus_rate(239);
    CHECK(r.mode == HALTZ_LINK_SLOW && r.spi_hz == HALTZ_BUS_SPI_SLOW_MAX &&
          r.uart_baud == HALTZ_BUS_UART_SLOW_MAX);
    r = haltz_bus_rate(120);
    CHECK(r.mode == HALTZ_LINK_SLOW && r.spi_hz == HALTZ_BUS_SPI_SLOW_MIN &&
          r.uart_baud == HALTZ_BUS_UART_SLOW_MIN);
    r = haltz_bus_rate(119);
    CHECK(r.mode == HALTZ_LINK_VISIBLE && r.spi_hz == 50 && r.uart_baud == 50);
    r = haltz_bus_rate(0);
    CHECK(r.mode == HALTZ_LINK_VISIBLE && r.spi_hz == 2 && r.uart_baud == 2);
    /* steps of 8: noise inside a step changes nothing; never faster when turned down */
    CHECK(haltz_bus_rate(64).spi_hz == haltz_bus_rate(71).spi_hz);
    uint32_t prev = 0;
    for (int k = 0; k < 256; k++) {
        haltz_bus_rate_t q = haltz_bus_rate((uint8_t)k);
        uint32_t v = q.mode == HALTZ_LINK_VISIBLE ? q.uart_baud : q.uart_baud + 100u;
        CHECK(v >= prev);
        prev = v;
    }
    haltz_link_rate_t l = haltz_bus_link_rate(&r, true);
    CHECK(l.mode == HALTZ_LINK_VISIBLE && l.bits_per_s == 2);

    /* timing */
    CHECK(haltz_link_send_ms(115200, 64, false) == 6);
    CHECK(haltz_link_send_ms(10, 1, false) == 1000 && haltz_link_send_ms(8, 1, true) == 1000);
    CHECK(haltz_link_fallback_ms(HALTZ_LINK_FAST, 2, 100, false) == 0);
    CHECK(haltz_link_fallback_ms(HALTZ_LINK_SLOW, 57600, 64, false) == 3000);
    CHECK(haltz_link_fallback_ms(HALTZ_LINK_VISIBLE, 2, 20, false) == 400000); /* 4 x 100 s */

    /* switching: master and peer, then a silent link falls back */
    haltz_lr_t m, pe;
    haltz_lr_init(&m, 115200, 20, false, 0);
    haltz_lr_init(&pe, 115200, 20, false, 0);
    haltz_link_rate_t fast = {HALTZ_LINK_FAST, 115200}, slow = {HALTZ_LINK_SLOW, 1200};
    CHECK(!haltz_lr_request(&m, &fast, 10)); /* already */
    CHECK(haltz_lr_request(&m, &slow, 10) && m.pending && m.now.mode == HALTZ_LINK_FAST);
    CHECK(!haltz_lr_request(&m, &slow, 20)); /* asked already */
    haltz_lr_peer_set(&pe, &slow, 30);
    CHECK(pe.now.mode == HALTZ_LINK_SLOW && pe.switches == 1);
    CHECK(haltz_lr_acked(&m, 40) && m.now.bits_per_s == 1200 && !m.pending);
    CHECK(!haltz_lr_acked(&m, 41));
    CHECK(haltz_lr_slack_ms(&m) == haltz_link_send_ms(1200, 20, false));
    haltz_lr_good_frame(&m, 1000);
    CHECK(!haltz_lr_fallback(&m, 3999)); /* 3 s since the last good frame */
    CHECK(haltz_lr_fallback(&m, 4000) && m.now.mode == HALTZ_LINK_FAST &&
          m.now.bits_per_s == 115200 && m.fallbacks == 1);
    CHECK(!haltz_lr_fallback(&m, 9000) && haltz_lr_slack_ms(&m) == 0);
    /* an unanswered request is given up */
    CHECK(haltz_lr_request(&m, &slow, 10000));
    CHECK(!haltz_lr_fallback(&m, 12999) && m.pending);
    CHECK(!haltz_lr_fallback(&m, 13000) && !m.pending && m.now.mode == HALTZ_LINK_FAST);
}

/* ---- the HZI+ all-in-one wiring test's conversation (haltz/plustest.h) ---- */
static void test_plustest(void) {
    /* SPI blocks */
    uint8_t blk[HALTZ_PT_BLOCK];
    const uint8_t args[3] = {1, 2, 3};
    haltz_pt_block_make(blk, HALTZ_PT_LEDS, args, 3);
    CHECK(blk[0] == HALTZ_PT_LEDS && blk[1] == 1 && blk[2] == 2 && blk[3] == 3 && blk[4] == 0 &&
          blk[7] == 0);
    haltz_pt_block_make(blk, HALTZ_PT_ECHO, (const uint8_t[10]){1, 2, 3, 4, 5, 6, 7, 8, 9, 10}, 10);
    CHECK(blk[7] == 7); /* only 7 argument bytes fit */
    uint8_t rep[HALTZ_PT_BLOCK] = {(uint8_t)~HALTZ_PT_ECHO};
    CHECK(haltz_pt_block_is_reply(rep, HALTZ_PT_ECHO) && !haltz_pt_block_is_reply(rep, HALTZ_PT_INFO));
    haltz_pt_block_make(blk, HALTZ_PT_NOP, NULL, 0);
    CHECK(blk[0] == 0 && blk[1] == 0);

    /* frames: round trip for every payload length */
    haltz_pt_parser_t p;
    haltz_pt_parser_init(&p, HALTZ_PT_SOF_REQ);
    uint8_t payload[HALTZ_PT_MAX_PAYLOAD], buf[HALTZ_PT_MAX_PAYLOAD + 4];
    for (size_t i = 0; i < sizeof(payload); i++) {
        payload[i] = (uint8_t)(i * 37 + 11);
    }
    for (size_t len = 0; len <= HALTZ_PT_MAX_PAYLOAD; len++) {
        size_t n = haltz_pt_frame_encode(HALTZ_PT_SOF_REQ, HALTZ_PT_ANALOG, payload, len, buf);
        CHECK(n == len + 4);
        bool got = false;
        for (size_t i = 0; i < n; i++) {
            bool done = haltz_pt_parser_feed(&p, buf[i]);
            CHECK(done == (i == n - 1));
            got = done;
        }
        CHECK(got && p.cmd == HALTZ_PT_ANALOG && p.len == len && memcmp(p.payload, payload, len) == 0);
    }
    CHECK(haltz_pt_frame_encode(HALTZ_PT_SOF_REQ, 1, payload, HALTZ_PT_MAX_PAYLOAD + 1, buf) == 0);

    /* garbage before a frame, a bad checksum, a bad length, replies' SOF is not a request */
    haltz_pt_parser_init(&p, HALTZ_PT_SOF_REQ);
    size_t n = haltz_pt_frame_encode(HALTZ_PT_SOF_REQ, HALTZ_PT_INFO, NULL, 0, buf);
    bool got = false;
    const uint8_t junk[] = {0x00, 0xFF, 0x5A, 0x13, 0xA5, 0x01, 0xFF}; /* ends in SOF, cmd, a too long LEN */
    for (size_t i = 0; i < sizeof(junk); i++) {
        got |= haltz_pt_parser_feed(&p, junk[i]);
    }
    CHECK(!got && p.bad == 1);
    for (size_t i = 0; i < n; i++) {
        got = haltz_pt_parser_feed(&p, buf[i]);
    }
    CHECK(got && p.cmd == HALTZ_PT_INFO && p.len == 0);
    buf[n - 1] ^= 0x01; /* flip a checksum bit */
    got = false;
    for (size_t i = 0; i < n; i++) {
        got |= haltz_pt_parser_feed(&p, buf[i]);
    }
    CHECK(!got && p.bad == 2);
    n = haltz_pt_frame_encode(HALTZ_PT_SOF_REP, HALTZ_PT_INFO, NULL, 0, buf);
    for (size_t i = 0; i < n; i++) {
        got |= haltz_pt_parser_feed(&p, buf[i]);
    }
    CHECK(!got); /* a reply is not a request */
    uint8_t zeros[8] = {0};
    for (size_t i = 0; i < sizeof(zeros); i++) {
        got |= haltz_pt_parser_feed(&p, zeros[i]);
    }
    CHECK(!got);

    /* the walking light */
    uint8_t chips[3];
    for (unsigned s = 0; s < 24; s++) {
        haltz_pt_walk(chips, 3, s);
        CHECK(chips[s / 8] == (1u << (s % 8)) && chips[(s / 8 + 1) % 3] == 0 &&
              chips[(s / 8 + 2) % 3] == 0);
    }
    haltz_pt_walk(chips, 3, 24);
    CHECK(chips[0] == 0 && chips[1] == 0 && chips[2] == 0);

    /* a knob must be seen at both ends */
    haltz_pt_span_t sp;
    haltz_pt_span_init(&sp);
    CHECK(!haltz_pt_span_full(&sp, HALTZ_PT_KNOB_LO, HALTZ_PT_KNOB_HI));
    haltz_pt_span_add(&sp, 2000);
    haltz_pt_span_add(&sp, 100);
    CHECK(!haltz_pt_span_full(&sp, HALTZ_PT_KNOB_LO, HALTZ_PT_KNOB_HI) && sp.min == 100 && sp.max == 2000);
    haltz_pt_span_add(&sp, 4090);
    CHECK(haltz_pt_span_full(&sp, HALTZ_PT_KNOB_LO, HALTZ_PT_KNOB_HI) && sp.n == 3);

    /* resting verdicts */
    CHECK(haltz_pt_analog_verdict(2048, 10) == HALTZ_PT_AN_OK);
    CHECK(haltz_pt_analog_verdict(2048, 500) == HALTZ_PT_AN_NOISY);
    CHECK(haltz_pt_analog_verdict(5, 3) == HALTZ_PT_AN_ZERO);
    CHECK(haltz_pt_analog_verdict(4095, 3) == HALTZ_PT_AN_FULL);
}

int main(void) {
    struct {
        const char *name;
        void (*fn)(void);
    } tests[] = {
        {"crc8 test vector", test_crc8_vector},
        {"message tables", test_msg_tables},
        {"GPU message table and constants", test_gpu_msg_table},
        {"HELLO pack/unpack round trip", test_hello_roundtrip},
        {"ACK/NAK pack/unpack round trip", test_ack_nak_roundtrip},
        {"SPEED message (protocol v5)", test_speed_msg},
        {"knob curve", test_knob_curve},
        {"module LEDs through 595 chains (HZI+)", test_leds_plus},
        {"software UART for the VISIBLE bus (HZI+)", test_soft_uart},
        {"bit-banged SPI master, mode 3 (HZI+)", test_bbspi},
        {"LINK_RATE, bus knob ranges, switching and fallback (HZI+)", test_link_rate},
        {"encode then decode", test_encode_then_decode},
        {"decoder resync after garbage", test_resync_after_garbage},
        {"bad CRC rejected", test_bad_crc_rejected},
        {"frame split across feeds", test_split_feeds},
        {"LEN = 0 and LEN = 255", test_len_limits},
        {"GPU wire layout (bytes)", test_gpu_wire_layout},
        {"GPU pack/unpack round trip, every command", test_gpu_roundtrip_all},
        {"GPU commands through encoder and decoder", test_gpu_stream},
        {"GPU bad lengths and types", test_gpu_bad_len},
        {"GPU bad values, buffer space, arguments", test_gpu_bad_value},
        {"GPU default palette and font", test_gpu_tables},
        {"GPU 3D wire layout (bytes)", test_gpu_3d_wire_layout},
        {"GPU 3D pack/unpack round trip, every message", test_gpu_3d_roundtrip},
        {"GPU 3D bad lengths", test_gpu_3d_bad_len},
        {"GPU 3D bad values, buffer space, arguments", test_gpu_3d_bad_value},
        {"I/O message table and constants", test_io_msg_table},
        {"I/O wire layout (bytes)", test_io_wire_layout},
        {"I/O pack/unpack round trip, every message", test_io_roundtrip},
        {"I/O bad values, lengths, types, space", test_io_bad},
        {"I/O frames through encoder, decoder and idle flush", test_io_stream},
        {"crc16 test vector", test_crc16_vector},
        {"VM opcode and syscall tables", test_vm_tables},
        {"VM ALU results and flags against a reference", test_vm_alu},
        {"VM branch conditions after CMP", test_vm_branches},
        {"VM small and 16-bit immediates", test_vm_immediates},
        {"VM loads, stores, wrap-around", test_vm_memory},
        {"VM stack, calls, jumps, DBNZ", test_vm_stack_calls},
        {"VM faults and stop reasons", test_vm_stops},
        {"VM system calls", test_vm_syscalls},
        {"VM disassembler", test_vm_disasm},
        {"cartridge header and block map", test_cart},
        {"HZI+ all-in-one wiring test: blocks, frames, helpers", test_plustest},
    };
    for (size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
        int before = g_fails;
        tests[i].fn();
        printf("%s %s\n", g_fails == before ? "PASS" : "FAIL", tests[i].name);
    }
    printf("\n%d checks, %d failed\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
