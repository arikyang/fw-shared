#ifndef NVMCFG_H
#define NVMCFG_H
#include <stddef.h>
#include <stdint.h>
#include "crc16.h"

/*
 * Named configuration items kept in non-volatile memory, two slots (A/B).
 * Each slot holds one complete record:
 *   [0]                 magic, written last (commit point); any other value = invalid
 *   [1 .. seq_bytes]    sequence number, little endian
 *   next count*width    item values, little endian, two's complement
 *   last 2 bytes        CRC-16 over the sequence number and values, little endian
 * A save writes the slot that is not the newest valid one: the magic is cleared first, then
 * the rest of the record, then the magic. A power cut at any byte leaves either the old record
 * (still valid in the other slot) or the new one.
 */

#define NVMCFG_MAX_REC 32u     /* largest record, in bytes */

typedef struct {
    const char *name;
    int64_t     min;
    int64_t     max;
    int64_t     def;           /* used when no valid record exists */
} nvmcfg_item_t;

typedef enum {
    NVMCFG_REJECT,   /* set: an out-of-range value fails and nothing changes.
                        load: a record with an out-of-range value is treated as invalid. */
    NVMCFG_CLAMP     /* set: an out-of-range value is stored as the nearest bound.
                        load: out-of-range values are loaded as the nearest bound. */
} nvmcfg_policy_t;

typedef struct {
    void (*read)(void *ctx, uint32_t off, void *buf, size_t len);
    void (*write)(void *ctx, uint32_t off, const void *buf, size_t len);   /* may lose power at any byte */
    void *ctx;
    /* Optional. Makes the slot at off invalid, before its rest is rewritten. NULL: write one
     * zero byte at off. Use it where that cannot work, such as flash, where a 0 bit cannot be
     * set back to 1 and the whole page must be erased. After it returns, the slot must not
     * hold the magic value, and a power cut during it must leave the slot invalid. */
    void (*invalidate)(void *ctx, uint32_t off);
} nvmcfg_io_t;

typedef struct {
    /* set by the caller before nvmcfg_init() */
    const nvmcfg_item_t *items;
    unsigned             count;     /* number of items, at least 1 */
    int64_t             *val;       /* caller storage, count entries */
    nvmcfg_io_t          io;
    uint32_t             base;      /* offset of slot 0 */
    uint32_t             stride;    /* offset of slot 1 from slot 0, at least the record length */
    uint8_t              magic;     /* committed marker, nonzero */
    uint8_t              width;     /* bytes per item in the record, 1..4 */
    uint8_t              seq_bytes; /* bytes per sequence number, 1..4 */
    const crc16_spec_t  *crc;       /* CRC over sequence and values */
    nvmcfg_policy_t      policy;
    /* internal state */
    int                  active;    /* slot holding the newest valid record, -1 if none */
    uint32_t             active_seq;
    uint8_t              rec[NVMCFG_MAX_REC];
} nvmcfg_t;

/* Loads the newest valid record, or the defaults. Returns -1 if the layout is invalid. */
int         nvmcfg_init(nvmcfg_t *c);
int         nvmcfg_find(const nvmcfg_t *c, const char *name, size_t len);   /* index, or -1 */
const char *nvmcfg_name(const nvmcfg_t *c, unsigned idx);
int64_t     nvmcfg_get(const nvmcfg_t *c, unsigned idx);
/* Returns 0 when stored. Returns -1 when idx is invalid or, with NVMCFG_REJECT, the value is out of range. */
int         nvmcfg_set(nvmcfg_t *c, unsigned idx, int64_t value);

#endif
