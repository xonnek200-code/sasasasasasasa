#ifndef OPENINGS_H
#define OPENINGS_H
#include <stdint.h>
/* Binary book built by tools/mkopenings from En Croissant's ECO tsv files.
 * Layout (all big-endian): "OPN1", u32 count, u32 strings_off, then count * {u64 key, u32 str_off}
 * sorted by key; strings are NUL-terminated "A00 Name". */
void        openings_load(const uint8_t *blob, uint32_t size);
const char *openings_lookup(uint64_t key);   /* NULL if unknown */
#endif
