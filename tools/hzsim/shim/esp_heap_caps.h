/* hzsim: heap_caps_malloc() is plain malloc() on the PC. */
#ifndef HZSIM_ESP_HEAP_CAPS_H
#define HZSIM_ESP_HEAP_CAPS_H

#include <stdlib.h>

#define MALLOC_CAP_8BIT     (1u << 2)
#define MALLOC_CAP_SPIRAM   (1u << 10)
#define MALLOC_CAP_INTERNAL (1u << 11)

static inline void *heap_caps_malloc(size_t size, unsigned caps) {
    (void)caps;
    return malloc(size);
}

#endif
