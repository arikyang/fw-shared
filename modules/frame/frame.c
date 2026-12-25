#include <stddef.h>
#include <stdint.h>
#include "crc16.h"
#include "frame.h"

size_t frame_build(uint8_t *out, size_t cap, uint8_t magic, const uint8_t *payload, uint8_t len, const crc16_spec_t *crc)
{
    size_t total = (size_t)len + FRAME_OVERHEAD;
    uint16_t c;
    unsigned i;

    if (cap < total) return 0u;
    out[0] = magic;
    out[1] = len;
    for (i = 0u; i < len; i++) out[2u + i] = payload[i];
    c = crc16_calc(crc, &out[1], (size_t)len + 1u);
    out[2u + len] = (uint8_t)(c >> 8);
    out[3u + len] = (uint8_t)(c & 0xFFu);
    return total;
}
