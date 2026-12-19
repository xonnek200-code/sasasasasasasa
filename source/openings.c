#include "openings.h"
#include <string.h>

static const uint8_t *blob; static uint32_t blob_size, count, str_off;

static uint32_t be32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }
static uint64_t be64(const uint8_t *p) { return ((uint64_t)be32(p) << 32) | be32(p + 4); }

void openings_load(const uint8_t *b, uint32_t size)
{
    blob = NULL; count = 0;
    if (size < 12 || memcmp(b, "OPN1", 4)) return;
    blob = b; blob_size = size; count = be32(b + 4); str_off = be32(b + 8);
    if (12 + (uint64_t)count * 12 > size || str_off > size) { blob = NULL; count = 0; }
}

const char *openings_lookup(uint64_t key)
{
    uint32_t lo = 0, hi = count;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        const uint8_t *e = blob + 12 + (size_t)mid * 12;
        uint64_t k = be64(e);
        if (k == key) { uint32_t o = str_off + be32(e + 8); return o < blob_size ? (const char *)blob + o : NULL; }
        if (k < key) lo = mid + 1; else hi = mid;
    }
    return NULL;
}
