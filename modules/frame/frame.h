#ifndef FRAME_H
#define FRAME_H
#include <stddef.h>
#include <stdint.h>
#include "crc16.h"

/*
 * Frame layout: [magic] [len] [payload, len bytes] [CRC-16 high] [CRC-16 low]
 * len is the payload length (0 to 255). The CRC covers len and the payload and is sent big endian.
 */
#define FRAME_OVERHEAD 4u

/* Writes one frame into out (cap bytes). Returns the frame length, or 0 if cap is too small. */
size_t frame_build(uint8_t *out, size_t cap, uint8_t magic, const uint8_t *payload, uint8_t len, const crc16_spec_t *crc);

#endif
