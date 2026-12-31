/* Any spec, any length: same result as the plain bit-by-bit definition */
#include <stdint.h>
#include "crc16.h"
#include "check.h"

static uint16_t plain(const crc16_spec_t *s, const uint8_t *p, size_t n)
{
    uint32_t crc = s->init;
    while (n--) {
        for (unsigned b = 0; b < 8u; b++) {
            unsigned in = s->reflected ? (*p >> b) & 1u : (*p >> (7u - b)) & 1u;
            unsigned out = s->reflected ? crc & 1u : crc >> 15;
            crc = s->reflected ? crc >> 1 : (crc << 1) & 0xFFFFu;
            if (in != out) crc ^= s->poly;
        }
        p++;
    }
    return (uint16_t)(crc ^ s->xorout);
}

int main(void)
{
    static uint8_t d[600];
    uint32_t r = 1;
#define RND() (r = r * 1664525u + 1013904223u, r >> 16)
    int bad = 0, split = 0;
    for (unsigned i = 0; i < 6000u; i++) {
        crc16_spec_t s = { .poly = (uint16_t)RND(), .init = (uint16_t)RND(), .xorout = (uint16_t)RND(), .reflected = i & 1u };
        if (i < 1000u) s = i & 1u ? CRC16_MODBUS : CRC16_CCITT_FALSE;
        size_t n = i < 200u ? i / 2u : RND() % 513u, at = RND() % 8u;
        for (unsigned k = 0; k < sizeof d; k++) d[k] = (uint8_t)RND();
        uint16_t got = crc16_calc(&s, d + at, n);
        bad += got != plain(&s, d + at, n);
        /* continuing in two pieces, with init carried over and xorout only at the end */
        size_t cut = n ? RND() % n : 0;
        crc16_spec_t a = s, b = s;
        a.xorout = 0; b.init = crc16_calc(&a, d + at, cut);
        split += crc16_calc(&b, d + at + cut, n - cut) != got;
    }
    CHECK_AS(!bad, "same as bit by bit, random poly, init, xorout, length 0 to 512, alignment");
    CHECK_AS(!split, "same when computed in two pieces");
    return 0;
}
