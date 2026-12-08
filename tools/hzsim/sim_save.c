/*
 * hzsim: save areas (save_store.h) in memory, and in a file with -s FILE, so a program's
 * saves outlive the simulator like they outlive a power-off on the board.
 * File: records of 16 bytes of title (zero-padded) + HALTZ_CART_SAVE_LEN bytes of area.
 */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "haltz/cart.h"
#include "save_store.h"
#include "sim.h"

#define MAX_AREAS 32

typedef struct {
    char title[HALTZ_CART_TITLE_LEN];
    uint8_t area[HALTZ_CART_SAVE_LEN];
} rec_t;

static rec_t s_recs[MAX_AREAS];
static size_t s_n;
static const char *s_path;

int sim_save_open(const char *path) {
    s_path = path;
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return 0; /* no file yet: every area reads as zeros */
    }
    s_n = fread(s_recs, sizeof s_recs[0], MAX_AREAS, f);
    fclose(f);
    return 0;
}

static void store(void) {
    if (s_path == NULL) {
        return;
    }
    FILE *f = fopen(s_path, "wb");
    if (f == NULL) {
        fprintf(stderr, "hzsim: can't write %s\n", s_path);
        return;
    }
    fwrite(s_recs, sizeof s_recs[0], s_n, f);
    fclose(f);
}

static rec_t *find(const char *title, bool make) {
    char t[HALTZ_CART_TITLE_LEN] = {0};
    strncpy(t, title, sizeof t);
    for (size_t i = 0; i < s_n; i++) {
        if (memcmp(s_recs[i].title, t, sizeof t) == 0) {
            return &s_recs[i];
        }
    }
    if (!make || s_n == MAX_AREAS) {
        return NULL;
    }
    rec_t *r = &s_recs[s_n++];
    memset(r, 0, sizeof *r);
    memcpy(r->title, t, sizeof t);
    return r;
}

static bool in_range(unsigned offset, size_t n) {
    return offset <= HALTZ_CART_SAVE_LEN && n <= HALTZ_CART_SAVE_LEN - offset;
}

void save_store_key(const char *title, char out[11]) {
    uint32_t h = 2166136261u; /* FNV-1a, as save_nvs.c */
    for (const char *p = title; *p != '\0'; p++) {
        h = (h ^ (uint8_t)*p) * 16777619u;
    }
    snprintf(out, 11, "sv%08x", (unsigned)h);
}

haltz_err_t save_store_read(const char *title, unsigned offset, uint8_t *buf, size_t n) {
    if (title == NULL || (buf == NULL && n > 0) || !in_range(offset, n)) {
        return HALTZ_ERR_BAD_VALUE;
    }
    const rec_t *r = find(title, false);
    if (r == NULL) {
        memset(buf, 0, n);
    } else {
        memcpy(buf, r->area + offset, n);
    }
    return HALTZ_OK;
}

haltz_err_t save_store_write(const char *title, unsigned offset, const uint8_t *buf, size_t n) {
    if (title == NULL || (buf == NULL && n > 0) || !in_range(offset, n)) {
        return HALTZ_ERR_BAD_VALUE;
    }
    rec_t *r = find(title, true);
    if (r == NULL) {
        return HALTZ_ERR_BUSY; /* table full */
    }
    memcpy(r->area + offset, buf, n);
    store();
    return HALTZ_OK;
}
