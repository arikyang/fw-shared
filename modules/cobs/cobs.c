#include <string.h>
#include "cobs.h"
#include "bytepack.h"
#include "crc16.h"

size_t cobs_put(uint8_t *out, size_t size, uint8_t type, const void *body, size_t n)
{
    size_t raw = n + 3u, shift = raw / 254u + 1u;       /* the raw bytes sit at the end, so encoding in place never catches up */
    size_t dst = 1u, code_at = 0u;
    uint8_t code = 1u;

    if (n > size || size < COBS_ENC(n)) return 0;
    if (n) memmove(out + shift + 1u, body, n);
    out[shift] = type;
    bytes_put_le(out + shift + n + 1u, crc16_calc(&CRC16_CCITT_FALSE, out + shift, n + 1u), 2u);

    for (size_t src = shift; src < shift + raw; src++) {
        uint8_t b = out[src];
        if (b != 0u) { out[dst++] = b; code++; }
        if (b == 0u || code == 0xFFu) {
            out[code_at] = code;
            code = 1u;
            code_at = dst++;
        }
    }
    out[code_at] = code;
    out[dst++] = 0u;
    return dst;
}

int cobs_byte(cobs_t *u, uint8_t c, uint8_t *type, const uint8_t **body)
{
    size_t n = u->n, in = 0u, out = 0u;

    if (c != 0u) {
        if (u->bad) return -1;
        if (n >= COBS_ENC(u->max) - 1u) u->bad = 1u;    /* too long: skip to the next frame end */
        else u->buf[u->n++] = c;
        return -1;
    }
    u->n = 0u;
    if (u->bad) { u->bad = 0u; return -1; }
    while (in < n) {
        uint8_t code = u->buf[in++];                    /* never 0: a 0x00 ends the frame and is not stored */
        size_t run = (size_t)code - 1u;
        if (run > n - in) return -1;
        while (run--) u->buf[out++] = u->buf[in++];
        if (code != 0xFFu && in < n) u->buf[out++] = 0u;
    }
    if (out < 3u || out - 3u > u->max) return -1;
    if (bytes_get_le(u->buf + out - 2u, 2u) != crc16_calc(&CRC16_CCITT_FALSE, u->buf, out - 2u)) return -1;
    *type = u->buf[0];
    *body = u->buf + 1;
    return (int)(out - 3u);
}
