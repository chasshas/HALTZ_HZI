/*
 * PC test for mifare.c and cart_card.c against a simulated MIFARE Classic 1K card.
 *
 * The simulated card speaks ISO 14443A frames as a card would after the reader chip's
 * Crypto1 layer: WUPA/REQA, anticollision and SELECT over one or two cascade levels (4- and
 * 7-byte UIDs), key A authentication against the sector trailers, READ (with CRC_A), the
 * two-step WRITE with 4-bit ACK/NAK, HALT. It can drop or damage answers, so the retry paths
 * run, and it counts every write so the tests can prove block 0 and the trailers are never
 * touched.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "burn_rx.h"
#include "cart_card.h"
#include "mifare.h"

static int g_checks, g_fails;

#define CHECK(cond)                                                                            \
    do {                                                                                       \
        g_checks++;                                                                            \
        if (!(cond)) {                                                                         \
            g_fails++;                                                                         \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                           \
        }                                                                                      \
    } while (0)

/* ---- the simulated card ------------------------------------------------------------------ */

typedef enum { ST_IDLE, ST_READY, ST_ACTIVE, ST_HALT } card_state_t;

typedef struct {
    uint8_t mem[64][16];
    uint8_t uid[7];
    int uid_len; /* 4 or 7 */
    bool present;
    card_state_t state;
    int level;       /* cascade level being resolved */
    int auth_sector; /* -1: not authenticated */
    int write_block; /* -1: no WRITE in progress */
    unsigned writes[64];
    unsigned drop_pct, corrupt_pct; /* faults per answer, in percent */
    unsigned answers, faults;
} card_t;

static uint32_t g_rng = 99;

static unsigned rnd(unsigned n) {
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 17;
    g_rng ^= g_rng << 5;
    return g_rng % n;
}

static void card_init(card_t *c, const uint8_t *uid, int uid_len) {
    memset(c, 0, sizeof(*c));
    memcpy(c->uid, uid, (size_t)uid_len);
    c->uid_len = uid_len;
    c->present = true;
    c->auth_sector = -1;
    c->write_block = -1;
    /* Block 0: UID and manufacturer data. Trailers: transport configuration. */
    memcpy(c->mem[0], uid, (size_t)uid_len);
    for (int s = 0; s < 16; s++) {
        static const uint8_t trailer[16] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x07,
                                            0x80, 0x69, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
        memcpy(c->mem[s * 4 + 3], trailer, 16);
    }
}

static bool frame_crc_ok(const uint8_t *f, size_t n) {
    uint16_t crc = mifare_crc_a(f, n - 2);
    return n >= 3 && f[n - 2] == (uint8_t)crc && f[n - 1] == (uint8_t)(crc >> 8);
}

static int answer(card_t *c, uint8_t *rx, const uint8_t *data, size_t n, bool add_crc,
                  uint8_t *rx_bits, uint8_t bits) {
    memcpy(rx, data, n);
    if (add_crc) {
        uint16_t crc = mifare_crc_a(rx, n);
        rx[n++] = (uint8_t)crc;
        rx[n++] = (uint8_t)(crc >> 8);
    }
    *rx_bits = bits;
    c->answers++;
    if (c->corrupt_pct && rnd(100) < c->corrupt_pct) {
        rx[rnd((unsigned)n)] ^= (uint8_t)(1u << rnd(8));
        c->faults++;
    }
    return (int)n;
}

static int nak(card_t *c, uint8_t *rx, uint8_t *rx_bits) {
    const uint8_t v = 0x04;
    c->state = ST_IDLE;
    c->auth_sector = -1;
    return answer(c, rx, &v, 1, false, rx_bits, 4);
}

static int sim_transceive(void *ctx, const uint8_t *tx, size_t tx_len, uint8_t tx_bits,
                          uint8_t *rx, size_t rx_max, uint8_t *rx_bits) {
    card_t *c = ctx;
    (void)rx_max;
    if (!c->present) {
        return -1;
    }
    if (c->drop_pct && rnd(100) < c->drop_pct) {
        c->faults++;
        c->state = ST_IDLE; /* a lost frame leaves the card out of step, like the real one */
        c->auth_sector = -1;
        return -1;
    }
    /* Short frames: REQA (idle cards only) and WUPA (idle or halted). */
    if (tx_bits == 7 && tx_len == 1 && (tx[0] == 0x26 || tx[0] == 0x52)) {
        if (c->state == ST_IDLE || (tx[0] == 0x52 && c->state == ST_HALT) ||
            c->state == ST_READY || c->state == ST_ACTIVE) {
            if (c->state == ST_HALT && tx[0] == 0x26) {
                return -1;
            }
            c->state = ST_READY;
            c->level = 0;
            c->auth_sector = -1;
            c->write_block = -1;
            const uint8_t atqa[2] = {c->uid_len == 4 ? 0x04 : 0x44, 0x00};
            return answer(c, rx, atqa, 2, false, rx_bits, 0);
        }
        return -1;
    }
    if (c->state == ST_READY && tx_len >= 2 && tx[0] == 0x93 + 2 * c->level) {
        uint8_t part[5];
        bool last = c->uid_len == 4 || c->level == 1;
        if (last) {
            memcpy(part, c->uid + (c->uid_len == 4 ? 0 : 3), 4);
        } else {
            part[0] = 0x88;
            memcpy(part + 1, c->uid, 3);
        }
        part[4] = part[0] ^ part[1] ^ part[2] ^ part[3];
        if (tx[1] == 0x20 && tx_len == 2) {
            return answer(c, rx, part, 5, false, rx_bits, 0);
        }
        if (tx[1] == 0x70 && tx_len == 9 && frame_crc_ok(tx, 9) && memcmp(tx + 2, part, 5) == 0) {
            uint8_t sak = last ? 0x08 : 0x04;
            if (last) {
                c->state = ST_ACTIVE;
            } else {
                c->level++;
            }
            return answer(c, rx, &sak, 1, true, rx_bits, 0);
        }
        c->state = ST_IDLE;
        return -1;
    }
    if (c->state != ST_ACTIVE) {
        return -1;
    }
    if (c->write_block >= 0) { /* second step of WRITE: 16 bytes + CRC */
        int b = c->write_block;
        c->write_block = -1;
        if (tx_len != 18 || !frame_crc_ok(tx, 18)) {
            return nak(c, rx, rx_bits);
        }
        memcpy(c->mem[b], tx, 16);
        c->writes[b]++;
        const uint8_t ack = 0x0A;
        return answer(c, rx, &ack, 1, false, rx_bits, 4);
    }
    if (tx_len == 4 && frame_crc_ok(tx, 4)) {
        uint8_t block = tx[1];
        bool authed = block < 64 && c->auth_sector == block / 4;
        switch (tx[0]) {
        case 0x30: {
            if (!authed) {
                return nak(c, rx, rx_bits);
            }
            uint8_t data[16];
            memcpy(data, c->mem[block], 16);
            if ((block & 3) == 3) {
                memset(data, 0, 6); /* key A never reads back */
            }
            return answer(c, rx, data, 16, true, rx_bits, 0);
        }
        case 0xA0: {
            if (!authed) {
                return nak(c, rx, rx_bits);
            }
            c->write_block = block;
            const uint8_t ack = 0x0A;
            return answer(c, rx, &ack, 1, false, rx_bits, 4);
        }
        case 0x50:
            if (tx[1] == 0x00) {
                c->state = ST_HALT;
                c->auth_sector = -1;
                return -1; /* HALT has no answer */
            }
            break;
        default:
            break;
        }
    }
    return nak(c, rx, rx_bits);
}

static bool sim_authenticate(void *ctx, uint8_t cmd, uint8_t block, const uint8_t key[6],
                             const uint8_t uid4[4]) {
    card_t *c = ctx;
    if (!c->present || c->state != ST_ACTIVE || cmd != 0x60 || block >= 64 ||
        memcmp(uid4, c->uid + c->uid_len - 4, 4) != 0) {
        c->state = ST_IDLE;
        return false;
    }
    if (c->drop_pct && rnd(100) < c->drop_pct) {
        c->faults++;
        c->state = ST_IDLE;
        return false;
    }
    if (memcmp(key, c->mem[(block / 4) * 4 + 3], 6) != 0) {
        c->state = ST_IDLE; /* a wrong key ends the conversation */
        return false;
    }
    c->auth_sector = block / 4;
    return true;
}

static void sim_stop_crypto(void *ctx) {
    ((card_t *)ctx)->auth_sector = -1;
}

static card_t g_card;
static const mifare_link_t g_link = {sim_transceive, sim_authenticate, sim_stop_crypto, &g_card};
static const uint8_t k_uid4[4] = {0xDE, 0xAD, 0xBE, 0xEF};
static const uint8_t k_uid7[7] = {0x04, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66};

/* ---- helpers ----------------------------------------------------------------------------- */

static uint8_t g_image[CART_IMAGE_MAX];

static size_t make_image(uint8_t type, const char *title, unsigned body_len, uint8_t seed) {
    haltz_cart_header_t h = {.type = type, .length = (uint16_t)body_len};
    snprintf(h.title, sizeof(h.title), "%s", title);
    uint8_t *body = g_image + HALTZ_CART_HEADER_LEN;
    for (unsigned i = 0; i < body_len; i++) {
        body[i] = (uint8_t)(i * 7 + seed);
    }
    if (haltz_cart_header_pack(&h, body, g_image) != HALTZ_OK) {
        return 0;
    }
    return HALTZ_CART_HEADER_LEN + body_len;
}

static bool special_blocks_untouched(const card_t *c) {
    if (c->writes[0] != 0) {
        return false;
    }
    for (int s = 0; s < 16; s++) {
        if (c->writes[s * 4 + 3] != 0) {
            return false;
        }
    }
    return true;
}

static cart_t g_cart;

/* ---- tests ------------------------------------------------------------------------------- */

static void test_crc(void) {
    CHECK(mifare_crc_a((const uint8_t[]){0x50, 0x00}, 2) == 0xCD57); /* HLTA: 50 00 57 CD */
    CHECK(mifare_crc_a((const uint8_t[]){0x30, 0x04}, 2) == 0xEE26); /* READ 4: 30 04 26 EE */
    CHECK(mifare_crc_a((const uint8_t[]){0x00, 0x00}, 2) == 0x1EA0);
    CHECK(mifare_crc_a((const uint8_t[]){0x12, 0x34}, 2) == 0xCF26);
}

static void test_select(void) {
    mifare_card_t m;
    card_init(&g_card, k_uid4, 4);
    CHECK(mifare_select(&g_link, &m) == HALTZ_OK);
    CHECK(m.uid_len == 4 && memcmp(m.uid, k_uid4, 4) == 0 && m.sak == 0x08 && m.atqa == 0x0004);
    card_init(&g_card, k_uid7, 7);
    CHECK(mifare_select(&g_link, &m) == HALTZ_OK);
    CHECK(m.uid_len == 7 && memcmp(m.uid, k_uid7, 7) == 0 && m.sak == 0x08);
    /* A halted card wakes up on WUPA. */
    mifare_halt(&g_link);
    CHECK(g_card.state == ST_HALT);
    CHECK(mifare_select(&g_link, &m) == HALTZ_OK);
    g_card.present = false;
    CHECK(mifare_select(&g_link, &m) == HALTZ_ERR_BUSY);
}

static void test_blocks(void) {
    mifare_card_t m;
    uint8_t buf[16], data[16];
    card_init(&g_card, k_uid4, 4);
    CHECK(mifare_select(&g_link, &m) == HALTZ_OK);
    CHECK(mifare_read(&g_link, 4, buf) == HALTZ_ERR_BAD_VALUE); /* not authenticated: NAK */
    CHECK(mifare_select(&g_link, &m) == HALTZ_OK);
    CHECK(mifare_auth(&g_link, &m, 4, cart_default_key, false) == HALTZ_OK);
    for (int i = 0; i < 16; i++) {
        data[i] = (uint8_t)(0xA0 + i);
    }
    CHECK(mifare_write(&g_link, 5, data) == HALTZ_OK);
    CHECK(mifare_read(&g_link, 5, buf) == HALTZ_OK && memcmp(buf, data, 16) == 0);
    CHECK(mifare_read(&g_link, 8, buf) == HALTZ_ERR_BAD_VALUE); /* other sector */
    /* Block 0 and trailers are refused before anything is sent. */
    CHECK(mifare_write(&g_link, 0, data) == HALTZ_ERR_ARG);
    CHECK(mifare_write(&g_link, 7, data) == HALTZ_ERR_ARG);
    CHECK(special_blocks_untouched(&g_card));
    /* Wrong key. */
    CHECK(mifare_select(&g_link, &m) == HALTZ_OK);
    const uint8_t wrong[6] = {1, 2, 3, 4, 5, 6};
    CHECK(mifare_auth(&g_link, &m, 4, wrong, false) == HALTZ_ERR_BAD_VALUE);
}

static void test_burn_and_read(void) {
    static const unsigned sizes[] = {0, 1, 15, 16, 17, 47, 48, 49, 122, 333, 623, 624};
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        card_init(&g_card, (i & 1) ? k_uid7 : k_uid4, (i & 1) ? 7 : 4);
        size_t len = make_image(HALTZ_CART_CODE, "TEST", sizes[i], (uint8_t)i);
        CHECK(len == HALTZ_CART_HEADER_LEN + sizes[i]);
        mifare_card_t m;
        CHECK(cart_write_image(&g_link, cart_default_key, g_image, len, &m) == HALTZ_OK);
        CHECK(m.uid_len == ((i & 1) ? 7 : 4));
        CHECK(special_blocks_untouched(&g_card));
        CHECK(g_card.state == ST_HALT);
        CHECK(cart_read(&g_link, cart_default_key, &g_cart) == HALTZ_OK);
        CHECK(g_cart.image_len == len && memcmp(g_cart.image, g_image, len) == 0);
        CHECK(strcmp(g_cart.header.title, "TEST") == 0 && g_cart.header.length == sizes[i]);
        /* Blocks the body doesn't need are not read: count blocks written = header + body. */
        unsigned written = 0;
        for (int b = 0; b < 64; b++) {
            written += g_card.writes[b] ? 1u : 0u;
        }
        CHECK(written == 2 + (sizes[i] + 15) / 16);
    }
    /* Too big for a card. */
    card_init(&g_card, k_uid4, 4);
    size_t len = make_image(HALTZ_CART_CODE, "BIG", 625, 1);
    CHECK(cart_write_image(&g_link, cart_default_key, g_image, len, NULL) == HALTZ_ERR_NO_SPACE);
    /* Not an image. */
    memset(g_image, 0x55, 64);
    CHECK(cart_write_image(&g_link, cart_default_key, g_image, 64, NULL) == HALTZ_ERR_BAD_VALUE);
}

static void test_bad_cards(void) {
    /* An empty card: not a HALTZ cartridge. */
    card_init(&g_card, k_uid4, 4);
    CHECK(cart_read(&g_link, cart_default_key, &g_cart) == HALTZ_ERR_BAD_VALUE);
    /* A damaged body byte: the image CRC catches it. */
    size_t len = make_image(HALTZ_CART_CODE, "DAMAGED", 100, 3);
    CHECK(cart_write_image(&g_link, cart_default_key, g_image, len, NULL) == HALTZ_OK);
    g_card.mem[haltz_cart_body_block(50)][50 % 16] ^= 0x10;
    CHECK(cart_read(&g_link, cart_default_key, &g_cart) == HALTZ_ERR_BAD_CRC);
    /* Another key on the card. */
    for (int s = 0; s < 16; s++) {
        g_card.mem[s * 4 + 3][0] = 0x12;
    }
    CHECK(cart_read(&g_link, cart_default_key, &g_cart) == HALTZ_ERR_BAD_VALUE);
    /* No card. */
    g_card.present = false;
    CHECK(cart_read(&g_link, cart_default_key, &g_cart) == HALTZ_ERR_BUSY);
}

static void test_save_area(void) {
    card_init(&g_card, k_uid4, 4);
    size_t len = make_image(HALTZ_CART_CODE, "SAVER", 40, 9);
    mifare_card_t m;
    CHECK(cart_write_image(&g_link, cart_default_key, g_image, len, &m) == HALTZ_OK);
    uint8_t model[HALTZ_CART_SAVE_LEN] = {0}, buf[HALTZ_CART_SAVE_LEN];
    for (int round = 0; round < 200; round++) {
        unsigned off = rnd(HALTZ_CART_SAVE_LEN + 1);
        size_t n = rnd(HALTZ_CART_SAVE_LEN - off + 1);
        uint8_t data[HALTZ_CART_SAVE_LEN];
        for (size_t i = 0; i < n; i++) {
            data[i] = (uint8_t)rnd(256);
        }
        CHECK(cart_save_write(&g_link, cart_default_key, &m, off, data, n) == HALTZ_OK);
        memcpy(model + off, data, n);
        CHECK(cart_save_read(&g_link, cart_default_key, &m, 0, buf, sizeof(buf)) == HALTZ_OK);
        if (memcmp(buf, model, sizeof(buf)) != 0) {
            CHECK(!"save area differs from the model");
            break;
        }
    }
    CHECK(special_blocks_untouched(&g_card));
    /* The program's own image is still intact (saves stay in sectors 14-15). */
    CHECK(cart_read(&g_link, cart_default_key, &g_cart) == HALTZ_OK);
    CHECK(memcmp(g_cart.image, g_image, len) == 0);
    /* Out of range, and another card in the slot. */
    CHECK(cart_save_read(&g_link, cart_default_key, &m, 90, buf, 7) == HALTZ_ERR_BAD_VALUE);
    mifare_card_t other = m;
    other.uid[0] ^= 1;
    CHECK(cart_save_write(&g_link, cart_default_key, &other, 0, buf, 4) == HALTZ_ERR_BAD_VALUE);
}

static void test_presence(void) {
    card_init(&g_card, k_uid7, 7);
    mifare_card_t m;
    CHECK(mifare_select(&g_link, &m) == HALTZ_OK);
    mifare_halt(&g_link);
    CHECK(cart_present(&g_link, &m) == HALTZ_OK);
    CHECK(g_card.state == ST_HALT); /* left quiet again */
    CHECK(cart_present(&g_link, NULL) == HALTZ_OK);
    mifare_card_t other = m;
    other.uid[6] ^= 0x80;
    CHECK(cart_present(&g_link, &other) == HALTZ_ERR_BAD_VALUE);
    g_card.present = false;
    CHECK(cart_present(&g_link, &m) == HALTZ_ERR_BUSY);
}

static burn_rx_t g_rx;

/* Feed a whole string; returns the last result. */
static burn_rx_result_t feed(const char *s) {
    burn_rx_result_t r = BURN_RX_IGNORED;
    for (; *s; s++) {
        r = burn_rx_feed(&g_rx, (unsigned char)*s);
    }
    return r;
}

/* "HZB1:" + the image in hex (mixed case) + newline. Returns the length. */
static int make_line(char *line, size_t len) {
    int k = sprintf(line, "%s", BURN_RX_MAGIC);
    for (size_t i = 0; i < len; i++) {
        k += sprintf(line + k, (i & 1) ? "%02x" : "%02X", g_image[i]);
    }
    return k + sprintf(line + k, "\n");
}

static void test_burn_rx(void) {
    static char line[8 + 2 * CART_IMAGE_MAX + 4];
    size_t len = make_image(HALTZ_CART_CODE, "BURNME", 200, 4);
    int k = make_line(line, len);
    burn_rx_init(&g_rx);
    CHECK(burn_rx_feed(&g_rx, 's') == BURN_RX_IGNORED && !burn_rx_active(&g_rx));
    CHECK(feed(line) == BURN_RX_DONE);
    CHECK(g_rx.len == len && memcmp(g_rx.image, g_image, len) == 0 && !burn_rx_active(&g_rx));
    /* Broken lines; each ends as ERROR and the receiver is ready again. */
    line[20] = line[20] == '0' ? '1' : '0'; /* one byte damaged: the image CRC */
    CHECK(feed(line) == BURN_RX_ERROR);
    make_line(line, len);
    strcpy(line + k - 1, "A\n"); /* an odd number of hex digits */
    CHECK(feed(line) == BURN_RX_ERROR);
    CHECK(feed("HZB1:00zz\n") == BURN_RX_ERROR); /* not hex */
    make_line(line, len);
    strcpy(line + k - 3, "\n"); /* the last byte missing */
    CHECK(feed(line) == BURN_RX_ERROR);
    /* 'H' that isn't a burn line: the next byte ends it. */
    CHECK(burn_rx_feed(&g_rx, 'H') == BURN_RX_MORE && burn_rx_active(&g_rx));
    CHECK(burn_rx_feed(&g_rx, 'x') == BURN_RX_ERROR && !burn_rx_active(&g_rx));
    CHECK(burn_rx_feed(&g_rx, 'u') == BURN_RX_IGNORED);
    /* A good line again, and it burns onto the simulated card. */
    make_line(line, len);
    CHECK(feed(line) == BURN_RX_DONE);
    card_init(&g_card, k_uid4, 4);
    CHECK(cart_write_image(&g_link, cart_default_key, g_rx.image, g_rx.len, NULL) == HALTZ_OK);
    CHECK(cart_read(&g_link, cart_default_key, &g_cart) == HALTZ_OK);
    CHECK(strcmp(g_cart.header.title, "BURNME") == 0 && g_cart.image_len == len);
}

static void test_faults(void) {
    /* Lost and damaged answers: the retries get through (or the call fails cleanly; it must
     * never return OK with wrong data). */
    card_init(&g_card, k_uid7, 7);
    size_t len = make_image(HALTZ_CART_CODE, "NOISY", 500, 5);
    CHECK(cart_write_image(&g_link, cart_default_key, g_image, len, NULL) == HALTZ_OK);
    g_card.drop_pct = 3;
    g_card.corrupt_pct = 3;
    int ok = 0, failed_cleanly = 0, wrong = 0;
    for (int i = 0; i < 300; i++) {
        haltz_err_t err = cart_read(&g_link, cart_default_key, &g_cart);
        if (err == HALTZ_OK) {
            ok++;
            wrong += g_cart.image_len != len || memcmp(g_cart.image, g_image, len) != 0;
        } else {
            failed_cleanly++;
        }
    }
    printf("  faults: %u of %u answers lost or damaged; %d reads OK, %d failed, %d wrong\n",
           g_card.faults, g_card.answers, ok, failed_cleanly, wrong);
    CHECK(wrong == 0);
    CHECK(ok >= 270); /* most reads survive 6 % bad answers */
    CHECK(special_blocks_untouched(&g_card));
}

int main(void) {
    struct {
        const char *name;
        void (*fn)(void);
    } tests[] = {
        {"CRC_A test vectors", test_crc},
        {"select: 4- and 7-byte UIDs, halt and wake, no card", test_select},
        {"blocks: auth, read, write, NAK, block 0 and trailers refused", test_blocks},
        {"burn and read images of every size, nothing else touched", test_burn_and_read},
        {"empty, damaged, other-key and missing cards", test_bad_cards},
        {"save area against a model", test_save_area},
        {"presence: same card, another card, no card", test_presence},
        {"burn lines from the PC", test_burn_rx},
        {"lost and damaged answers", test_faults},
    };
    for (size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
        int before = g_fails;
        tests[i].fn();
        printf("%s %s\n", g_fails == before ? "PASS" : "FAIL", tests[i].name);
    }
    printf("\n%d checks, %d failed\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
