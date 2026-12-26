#ifndef COBS_H
#define COBS_H
#include <stddef.h>
#include <stdint.h>

/*
 * Cuts a byte stream (UART, USB CDC, TCP) into frames. One frame:
 *   COBS(type 1, body 0..max, CRC16_CCITT_FALSE over type and body, little endian), then one 0x00
 * COBS keeps 0x00 out of the encoded bytes, so after damage the next 0x00 is always a frame end.
 * Damaged frames are dropped, never repaired or resent: resending belongs to the layer above.
 */

/* Buffer size for a body of at most max bytes, for both sending and receiving. */
#define COBS_ENC(max) ((max) + 3u + ((max) + 3u) / 254u + 2u)

/* Encodes one frame into out. Returns its length, or 0 if size is less than COBS_ENC(n). body may be inside out. */
size_t cobs_put(uint8_t *out, size_t size, uint8_t type, const void *body, size_t n);

typedef struct {
    /* set by the caller, everything else zero */
    uint8_t *buf;           /* COBS_ENC(max) bytes */
    size_t   max;           /* longest body accepted */
    /* used by cobs_byte */
    size_t   n;
    uint8_t  bad;
} cobs_t;

/*
 * Takes one received byte. When it completes a good frame, returns the body length (0..max), sets *type, and
 * points *body into buf, valid until the next call. Otherwise returns -1: frame not complete, empty, bad CRC,
 * too long, or not valid COBS. No input can make it write outside buf, and a damaged frame never affects the next.
 */
int cobs_byte(cobs_t *u, uint8_t c, uint8_t *type, const uint8_t **body);

#endif
