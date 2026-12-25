#ifndef NVMCFG_H
#define NVMCFG_H
#include <stddef.h>
#include <stdint.h>
#include "abstore.h"

/*
 * Named configuration items kept in non-volatile memory, two slots (A/B).
 * Each slot holds one complete record:
 *   [0]                 magic, written last (commit point); any other value = invalid
 *   [1 .. seq_bytes]    sequence number, little endian
 *   next count*width    item values, little endian, two's complement
 *   last 2 bytes        CRC-16 over the sequence number and values, little endian
 * Slots, power-cut safety and this layout come from abstore; this module adds names, ranges and defaults.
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

typedef abstore_io_t nvmcfg_io_t;

typedef struct {
    /* set by the caller before nvmcfg_init() */
    const nvmcfg_item_t *items;
    unsigned             count;     /* number of items, at least 1 */
    int64_t             *val;       /* caller storage, count entries */
    nvmcfg_io_t          io;
    uint32_t             base;      /* offset of slot 0 */
    uint32_t             stride;    /* offset of slot 1 from slot 0, at least the record length */
    uint8_t              magic;     /* committed marker, neither 0 nor 0xFF */
    uint8_t              width;     /* bytes per item in the record, 1..4 */
    uint8_t              seq_bytes; /* bytes per sequence number, 1..4 */
    const crc16_spec_t  *crc;       /* CRC over sequence and values */
    nvmcfg_policy_t      policy;
    /* internal state */
    abstore_t            store;
    uint8_t              rec[NVMCFG_MAX_REC];   /* the values, packed */
} nvmcfg_t;

/* Loads the newest valid record, or the defaults. Returns -1 if the layout is invalid. */
int         nvmcfg_init(nvmcfg_t *c);
int         nvmcfg_find(const nvmcfg_t *c, const char *name, size_t len);   /* index, or -1 */
const char *nvmcfg_name(const nvmcfg_t *c, unsigned idx);
int64_t     nvmcfg_get(const nvmcfg_t *c, unsigned idx);
/* Returns 0 when stored. Returns -1 when idx is invalid or, with NVMCFG_REJECT, the value is out of range. */
int         nvmcfg_set(nvmcfg_t *c, unsigned idx, int64_t value);

#endif
