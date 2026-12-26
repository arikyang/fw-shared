#ifndef ABSTORE_H
#define ABSTORE_H
#include <stddef.h>
#include <stdint.h>
#include "crc16.h"

/*
 * One block of bytes kept in non-volatile memory, two slots (A/B). Slot layout:
 *   unit bytes        magic, repeated; written last (commit point), any other value = invalid
 *   seq_bytes         sequence number, little endian
 *   len bytes         payload
 *   2 bytes           CRC-16 over the sequence number and payload, little endian
 * A save writes the slot that is not the active one: the magic is cleared first, then the rest is
 * written in address order, then the magic. A power cut at any write leaves the complete old block
 * (still valid in the other slot) or the complete new one.
 */
typedef struct {
    void (*read)(void *ctx, uint32_t off, void *buf, size_t len);
    /* off and len are multiples of unit. May lose power at any point. */
    void (*write)(void *ctx, uint32_t off, const void *buf, size_t len);
    void *ctx;
    /* Optional. Makes the slot at off invalid, before its rest is rewritten. NULL: write zeros over
     * the magic. Use it where that cannot work, such as flash, where the whole page must be erased.
     * After it returns, the slot must not hold the magic value, and a power cut during it must
     * leave the slot invalid or unchanged. */
    void (*invalidate)(void *ctx, uint32_t off);
} abstore_io_t;

typedef struct {
    /* set by the caller before abstore_init() */
    abstore_io_t         io;
    const crc16_spec_t  *crc;
    uint32_t             base;      /* offset of slot 0 */
    uint32_t             stride;    /* offset of slot 1 from slot 0, at least the slot length */
    uint16_t             len;       /* payload bytes, a multiple of unit */
    uint8_t              unit;      /* smallest write: 1, or 2 for flash that programs half-words */
    uint8_t              seq_bytes; /* 1..4, a multiple of unit */
    uint8_t              magic;     /* neither 0 nor the erased value 0xFF */
    /* internal state */
    int8_t               active;    /* slot holding the block, -1 if none */
    uint32_t             seq;
} abstore_t;

/* Finds the newest valid slot. Returns 0 if there is one, 1 if there is none, -1 if the setup is invalid. */
int  abstore_init(abstore_t *s);
/* Copies the active block to buf (len bytes). Call only while a block is active. */
void abstore_load(const abstore_t *s, void *buf);
/* For a block the caller cannot accept: makes the other slot active. Returns 0, or 1 if that one is
 * not valid either. The next save is newer than the rejected block. Call at most once after init. */
int  abstore_fallback(abstore_t *s);
/* Does not notice a failed write: afterwards the block counts as saved. Use abstore_save_checked() when
 * something else depends on it, such as telling another device that it was saved. */
void abstore_save(abstore_t *s, const void *buf);
/* abstore_save(), then reads the slot back. Returns 0, or -1 if the block did not get there: then the old
 * block is active again and the next save does not touch it. Reports read errors only if read() then
 * leaves something other than the block in the buffer. */
int  abstore_save_checked(abstore_t *s, const void *buf);

#endif
