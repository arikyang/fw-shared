#ifndef NORVOL_H
#define NORVOL_H
#include "norlog.h"

/*
 * A norlog for large NOR flash and little RAM. The flash is cut into volumes, each one a norlog of its own, and only a few
 * are open (have their 12 bytes per sector in RAM) at a time: the one being written, plus the ones being read or deleted from.
 * For the others RAM holds one norvol_sum_t. Power may be lost during any step.
 *
 * Layout from base:  directory, NORVOL_DIR(volumes) sectors | volume 0, `per` sectors | volume 1 | ...
 * The directory is a norlog too. Its records are 20 bytes: seq 4, volume 1, kind 1 (1 being written, 2 closed), live 2,
 * min 4, max 4, room 2, reserved 2. The newest record of a volume counts. The cursor saved with it is the caller's.
 *
 * Rules. Look at tests/ before changing any of them.
 * - Before the first record goes into a volume, its "being written" record is in the directory. Otherwise a reboot would not
 *   look there. Only after that, the previous one is recorded as closed.
 * - At boot the newest "being written" volume is scanned. An older one, whose closing was interrupted, is scanned and closed.
 *   All other volumes are known from the directory, so boot time does not depend on how much is stored.
 * - A volume without a directory record (new chip, damaged record) is scanned if any of its sectors carries the magic.
 * - What the directory says of a closed volume may be out of date in one direction only: live too high, room too low, min too low.
 *   Opening it corrects that. A volume whose last live record is deleted is recorded at once, so that boot need not open it.
 * - After one volume's worth of records, writing moves to the next empty volume, so that all sectors wear alike.
 * - Sequence numbers go up across volumes. A volume may be used again while it still holds old live records, so ranges overlap.
 * - A volume that cannot be opened is an error to the caller, never "no data".
 */
#define NORVOL_MAX      64u                                 /* volumes */
#define NORVOL_DIR(n)   ((n) / 24u + 5u)                    /* sectors of the directory */
#define NORVOL_TABS(n, per, open) (NORVOL_DIR(n) + (size_t)(per) * (open))
#define NORVOL_UNREAD   UINT32_MAX

typedef struct {
    uint32_t min, max;              /* bounds of the sequence numbers in it. While being written, max is the one before its turn */
    uint32_t ent;                   /* its directory record, 0: none */
    uint16_t live, room;
    uint8_t  kind, bad, flags, strikes;
} norvol_sum_t;

typedef struct {
    uint16_t         n, per;        /* volumes, and sectors in each (4 or more) */
    uint8_t          open;          /* how many are open at a time, 2..9. Opening reads the whole volume, so too few is slow */
    norvol_sum_t    *sum;           /* n entries */
    norlog_t        *rd;            /* open - 1 entries */
    norlog_sector_t *tab;           /* NORVOL_TABS(n, per, open) entries */
} norvol_mem_t;

typedef struct {
    norlog_t     log;               /* the volume being written. next_seq and cursor are those of the whole store */
    norlog_t     dir;
    norvol_mem_t m;                 /* m.n is 0: a single plain norlog, see norvol_plain */
    uint32_t     base;
    uint32_t     lost, opens;
    uint8_t      w;                 /* number of the volume being written */
    uint8_t      id[8];             /* which volume rd[k] is, 0xFF none */
    uint32_t     at[8], tick;       /* when rd[k] was last used */
} norvol_t;

/* 2..NORVOL_MAX volumes. The directory uses ~magic. */
int      norvol_init(norvol_t *v, const nor_t *nor, const norlog_cfg_t *cfg, uint32_t base, const norvol_mem_t *mem);
/* One norlog without directory, for small flash. All functions below work on it and give the same as norlog's. */
int      norvol_plain(norvol_t *v, const nor_t *nor, const norlog_cfg_t *cfg, uint32_t base, uint16_t sectors, norlog_sector_t *tab);

/* Same as in norlog.h */
int      norvol_append(norvol_t *v, const uint8_t *rec, uint32_t cursor);
int      norvol_delete(norvol_t *v, uint32_t from, uint32_t to);
uint32_t norvol_room(const norvol_t *v);
uint32_t norvol_last(norvol_t *v, uint8_t *rec);
/* Same too, but NORVOL_UNREAD: a volume could not be read, try again. It must not be taken for "no such record". */
uint32_t norvol_find(norvol_t *v, uint32_t from, uint8_t *rec);

/* Records to keep. After a reboot it may be too high until the volumes concerned have been opened. */
uint32_t norvol_live(const norvol_t *v);
/* One sector of an open volume per call. Closed ones are checked whenever they are opened. */
int      norvol_scrub(norvol_t *v);
uint32_t norvol_lost(const norvol_t *v);
unsigned norvol_bad(const norvol_t *v);

#endif
