#ifndef BYTEPACK_H
#define BYTEPACK_H
#include <stdint.h>

/* Integers of 1 to 4 bytes. Writes keep only the low n bytes of v. Inline so that constant n folds away. */
static inline uint32_t bytes_get_le(const uint8_t *p, unsigned n)
{
    uint32_t v = 0;
    for (unsigned i = n; i-- > 0u;) v = (v << 8) | p[i];
    return v;
}

static inline uint32_t bytes_get_be(const uint8_t *p, unsigned n)
{
    uint32_t v = 0;
    for (unsigned i = 0; i < n; i++) v = (v << 8) | p[i];
    return v;
}

static inline void bytes_put_le(uint8_t *p, uint32_t v, unsigned n)
{
    for (unsigned i = 0; i < n; i++) p[i] = (uint8_t)(v >> (8u * i));
}

static inline void bytes_put_be(uint8_t *p, uint32_t v, unsigned n)
{
    for (unsigned i = 0; i < n; i++) p[i] = (uint8_t)(v >> (8u * (n - 1u - i)));
}

#endif
