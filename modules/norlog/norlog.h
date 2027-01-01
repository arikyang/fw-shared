#ifndef NORLOG_H
#define NORLOG_H
#include <stddef.h>
#include <stdint.h>

/*
 * Ring log on NOR flash: fixed-length records written in sequence order, deletable in any order.
 * Power may be lost during any step.
 *
 * Layout: `sectors` sectors of 4096 bytes from base. All integers are little endian.
 *   0    header, 24 bytes: magic 4, gen 4, next_seq 4, cursor 4, victim 2, complete 1 (offset 18), reserved 1 (0xFF),
 *        victim_gen 2 (low 16 bits), crc 2. victim is a sector number starting at 1, 0xFFFF for none.
 *        crc is CRC16_CCITT_FALSE over the first 22 bytes, including complete (0x5A).
 *   24   up to 24 slots of 8 + rec_len: crc 2 (cursor and record), mark 1 (0xFF keep, 0x00 deleted), complete 1 (offset 3),
 *        cursor 4, record
 *        Headers and slots are written in two steps: write all bytes with complete left 0xFF, then write complete as 0x5A.
 *        A header or slot without that marker is invalid.
 *
 * Rules. Look at tests/ before changing any of them.
 * - Opening a sector: erase first, then write the header. Never skip the erase because the sector reads blank:
 *   an interrupted erase can look blank.
 * - A slot is blank only if every byte is 0xFF. A slot with a missing completion marker or bad crc was torn; it is used up.
 * - A sector is retired by writing 0 over its magic. The highest gen is the head (being written); each new sector adds one.
 * - Reclaim only when the head is full and at most one sector is free. Pick the sector with the fewest live records, the head
 *   included, but never the one holding the newest record. Nothing live: retire it. Otherwise open a new sector that names
 *   the victim, copy each live record, read it back, and retire the victim only after all copies are good.
 * - At boot, if the head names a victim that is still valid (and gen matches), the copy was interrupted: drop the head.
 * - A new record never takes the last free sector. It is reserved for copying.
 * - Any read, write or erase may report failure, and a write that failed may have written some or all of the bytes.
 *   It counts as good if it reads back the same. A failed slot is overwritten with 0. If that fails too, it is
 *   remembered, and appends return NORLOG_IO until it succeeds. A read failure at boot is NORLOG_IO, never "no data".
 * - A sector that cannot be erased or written is avoided until the next boot, which finds out again. It is neither free nor
 *   reclaimed. If it was the head and the failed slot cannot be voided, the slot must read back with a bad crc before writing
 *   continues in another sector; if it cannot be read, or reads as a good record, keep returning NORLOG_IO. What it holds can
 *   still be read. Deleting there only counts in RAM, so deleted records may come back after a reboot. A sector is also given
 *   up when NORLOG_STRIKES deletes in a row have failed; until then norlog_delete returns NORLOG_IO.
 * - Before only one free sector is left, that one is erased to make sure it works. If it still fails later, when it is needed for
 *   copying, appends return NORLOG_FULL until some sector has nothing live.
 *   If a sector goes bad while records are being copied into it, its victim is not reclaimed either until that sector works
 *   again: its header still names the victim, so reusing the victim could bring deleted records back. That costs two sectors.
 * - Avoided sectors are tried again when no good one is left, so a chip that failed for a moment is not lost.
 * - Boot does not erase unused sectors (thousands take minutes). Find and delete use the RAM summary first.
 */
#define NORLOG_SECTOR    4096u
#define NORLOG_STRIKES   6u
#define NORLOG_HDR       24u
#define NORLOG_SLOTS_MAX 24u
#define NORLOG_REC_MAX   248u
#define NORLOG_SLOT_MAX  (8u + NORLOG_REC_MAX)      /* one or two buffers of this size on the stack */

/* 0 on success, negative on failure. write only clears bits, may touch a page repeatedly, at byte granularity. erase: one sector */
typedef struct {
    int (*read)(void *ctx, uint32_t off, void *buf, size_t n);
    int (*write)(void *ctx, uint32_t off, const void *buf, size_t n);
    int (*erase)(void *ctx, uint32_t off);
    void *ctx;
} nor_t;

typedef struct {
    uint32_t magic;                 /* identifies this log, not 0 or 0xFFFFFFFF. Change it whenever the record format changes */
    uint16_t rec_len;               /* bytes per record, 4..NORLOG_REC_MAX */
    uint16_t seq_at;                /* offset of the sequence number (4 bytes, little endian) in the record */
} norlog_cfg_t;

/* RAM summary of one sector, 12 bytes */
typedef struct {
    uint32_t min_seq, max_seq;      /* over the valid slots, 0 if none */
    uint32_t live  : 24;            /* bitmap of slots to keep */
    uint32_t used  : 5;             /* slots used up, torn ones included */
    uint32_t valid : 1;             /* header is valid */
    uint32_t bad   : 1;             /* cannot be erased or written, avoided until the next boot */
} norlog_sector_t;

typedef struct {
    const nor_t     *nor;
    norlog_cfg_t     cfg;
    uint32_t         base;
    uint16_t         n;             /* number of sectors */
    uint16_t         head;          /* sector being written, 0xFFFF for none */
    uint8_t          slots;         /* records per sector */
    norlog_sector_t *tab;           /* n entries, provided by the caller */
    uint32_t         gen;
    uint32_t         next_seq;      /* starts at 1, continues after a reboot even if everything was deleted */
    uint32_t         cursor;        /* caller data, see norlog_append */
    uint32_t         live;          /* records to keep */
    uint32_t         lost;          /* see norlog_lost */
    uint16_t         strikes;       /* deletes that failed in a row */
    uint16_t         spare;         /* 1 + the free sector known to erase, 0 for none */
    uint16_t         scrub;         /* sector norlog_scrub looks at next */
} norlog_t;

enum { NORLOG_OK = 0, NORLOG_FULL = 1, NORLOG_IO = -1 };

/* Restores everything from flash. At least 4 sectors; tab has one entry per sector. */
int      norlog_init(norlog_t *s, const nor_t *nor, const norlog_cfg_t *cfg, uint32_t base, uint16_t sectors, norlog_sector_t *tab);

/* The seq inside rec must equal s->next_seq. After NORLOG_OK the record survives power loss; otherwise it never happened.
 * Exception: if the write and the overwrite with 0 both failed and power is lost before that is repaired, it may reappear.
 * NORLOG_FULL: nothing is overwritten.
 * cursor is saved with the record and restored to s->cursor at boot, e.g. "source items handled so far", so that a
 * reboot neither repeats nor skips an item. */
int      norlog_append(norlog_t *s, const uint8_t *rec, uint32_t cursor);

/* The lowest live record with seq >= from. Returns its seq, 0 if none. rec may be NULL. */
uint32_t norlog_find(const norlog_t *s, uint32_t from, uint8_t *rec);

/* Deletes from..to inclusive, skipping missing ones. NORLOG_IO means not finished; call again to continue. */
int      norlog_delete(norlog_t *s, uint32_t from, uint32_t to);

/* How many more records fit, at least. Never too high; never 0 when everything is deleted. */
uint32_t norlog_room(const norlog_t *s);

/* Copies the newest record, also when it has been deleted, and returns its sequence number. 0: there is none, or it is damaged
 * or cannot be read. For state that must survive a reboot and is already part of the record, such as its time. */
uint32_t norlog_last(const norlog_t *s, uint8_t *rec);

/* Checks the records of one sector per call, round and round. A record that reads back damaged twice in a row is given up: it is
 * deleted and counted in norlog_lost. Call it now and then, so that damage is noticed. NORLOG_IO: could not read, try again. */
int      norlog_scrub(norlog_t *s);
/* Since boot: records given up, and sectors avoided. Anything but 0 means the chip is failing. */
uint32_t norlog_lost(const norlog_t *s);
unsigned norlog_bad(const norlog_t *s);

#endif
