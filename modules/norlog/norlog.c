#include <string.h>
#include "norlog.h"
#include "bytepack.h"
#include "crc16.h"

#define PENDING_APPEND 30u
#define PENDING_MOVE   31u

static uint32_t sector_off(const norlog_t *s, unsigned i)
{
    return s->base + (uint32_t)i * NORLOG_SECTOR;
}

static uint32_t slot_len(const norlog_t *s) { return 8u + s->cfg.rec_len; }

static uint32_t slot_off(const norlog_t *s, unsigned i, unsigned k)
{
    return sector_off(s, i) + NORLOG_HDR + (uint32_t)k * slot_len(s);
}

static uint32_t seq_of(const norlog_t *s, const uint8_t *rec) { return bytes_get_le(rec + s->cfg.seq_at, 4); }

static int rd(const norlog_t *s, uint32_t off, void *p, size_t n)
{
    return s->nor->read(s->nor->ctx, off, p, n);
}

static int wr(const norlog_t *s, uint32_t off, const void *p, size_t n)
{
    return s->nor->write(s->nor->ctx, off, p, n);
}

static int write_checked(norlog_t *s, uint32_t off, const void *p, size_t n)
{
    uint8_t check[NORLOG_SLOT_MAX];
    if (n > sizeof check) return NORLOG_IO;
    if (!wr(s, off, p, n)) return NORLOG_OK;
    if (rd(s, off, check, n)) return NORLOG_IO;
    if (memcmp(p, check, n)) return NORLOG_IO;
    return NORLOG_OK;
}

static uint16_t crc(const uint8_t *p, size_t n)
{
    return crc16_calc(&CRC16_CCITT_FALSE, p, n);
}

static int blank(const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; i++) if (p[i] != 0xffu) return 0;
    return 1;
}

static int erase_checked(norlog_t *s, unsigned i)
{
    uint8_t b[NORLOG_SLOT_MAX];
    uint32_t off = sector_off(s, i);
    if (!s->nor->erase(s->nor->ctx, off)) return NORLOG_OK;
    for (uint32_t pos = 0; pos < NORLOG_SECTOR;) {
        size_t n = NORLOG_SECTOR - pos < sizeof b ? NORLOG_SECTOR - pos : sizeof b;
        if (rd(s, off + pos, b, n)) return NORLOG_IO;
        if (!blank(b, n)) return NORLOG_IO;
        pos += (uint32_t)n;
    }
    return NORLOG_OK;
}

static int header_read(const norlog_t *s, unsigned i, uint8_t h[NORLOG_HDR])
{
    return rd(s, sector_off(s, i), h, NORLOG_HDR);
}

static int header_valid(const norlog_t *s, const uint8_t h[NORLOG_HDR])
{
    return bytes_get_le(h, 4) == s->cfg.magic && bytes_get_le(h + 22, 2) == crc(h, 22);
}

static int header_write(norlog_t *s, unsigned i, uint32_t gen, uint32_t next,
                        uint32_t src, uint16_t victim, uint16_t vgen)
{
    uint8_t h[NORLOG_HDR];
    memset(h, 0xff, sizeof h);
    bytes_put_le(h, s->cfg.magic, 4); bytes_put_le(h + 4, gen, 4);
    bytes_put_le(h + 8, next, 4); bytes_put_le(h + 12, src, 4);
    bytes_put_le(h + 16, victim, 2); bytes_put_le(h + 20, vgen, 2);
    bytes_put_le(h + 22, crc(h, 22), 2);
    return write_checked(s, sector_off(s, i), h, sizeof h);
}

static int slot_read(const norlog_t *s, unsigned i, unsigned k, uint8_t b[NORLOG_SLOT_MAX],
                     uint32_t *src, uint32_t *seq)
{
    if (rd(s, slot_off(s, i, k), b, slot_len(s))) return -1;
    if (blank(b, slot_len(s))) return 0;
    if (bytes_get_le(b, 2) != crc(b + 4, 4u + s->cfg.rec_len)) return 0;
    *src = bytes_get_le(b + 4, 4);
    *seq = seq_of(s, b + 8);
    return 1;
}

static int slot_seq_read(const norlog_t *s, unsigned i, unsigned k, uint32_t *seq)
{
    uint8_t b[4];
    if (rd(s, slot_off(s, i, k) + 8u + s->cfg.seq_at, b, sizeof b)) return -1;
    *seq = bytes_get_le(b, sizeof b);
    return 0;
}

static int scan_sector(norlog_t *s, unsigned i, uint32_t *max_seq, uint32_t *max_src)
{
    uint8_t b[NORLOG_SLOT_MAX];
    norlog_sector_t *t = &s->tab[i];
    t->min_seq = t->max_seq = 0; t->live = 0; t->used = 0;
    for (unsigned k = 0; k < s->slots; k++) {
        uint32_t src = 0, seq = 0;
        int v = slot_read(s, i, k, b, &src, &seq);
        if (v < 0) return NORLOG_IO;
        if (v == 0) {
            if (!blank(b, slot_len(s))) t->used = (uint32_t)(k + 1u);
            continue;
        }
        t->used = (uint32_t)(k + 1u);
        if (t->min_seq == 0 || seq < t->min_seq) t->min_seq = seq;
        if (seq > t->max_seq) t->max_seq = seq;
        if (seq >= *max_seq) { *max_seq = seq; *max_src = src; }
        if (b[2] == 0xffu) t->live |= (uint32_t)1u << k;
    }
    return NORLOG_OK;
}

static unsigned free_count(const norlog_t *s)
{
    unsigned n = 0;
    for (unsigned i = 0; i < s->n; i++) n += !s->tab[i].valid;
    return n;
}

static int choose_free(const norlog_t *s, unsigned *out)
{
    uint32_t oldest = UINT32_MAX;
    unsigned pick = s->n;
    for (unsigned i = 0; i < s->n; i++) if (!s->tab[i].valid) {
        uint32_t g = s->tab[i].max_seq;
        if (pick == s->n || g < oldest) { pick = i; oldest = g; }
    }
    if (pick == s->n) return NORLOG_FULL;
    *out = pick;
    return NORLOG_OK;
}

static uint32_t highest_seq(const norlog_t *s)
{
    uint32_t hi = 0;
    for (unsigned i = 0; i < s->n; i++) if (s->tab[i].valid && s->tab[i].max_seq > hi) hi = s->tab[i].max_seq;
    return hi;
}

static int open_sector(norlog_t *s, unsigned i, uint16_t victim, uint16_t vgen)
{
    uint32_t gen = s->gen + 1u;
    if (erase_checked(s, i)) return NORLOG_IO;
    if (header_write(s, i, gen, s->next_seq, s->cursor, victim, vgen)) return NORLOG_IO;
    memset(&s->tab[i], 0, sizeof s->tab[i]);
    s->tab[i].valid = 1; s->head = (uint16_t)i; s->gen = gen;
    return NORLOG_OK;
}

static int set_dead(norlog_t *s, unsigned i, unsigned k)
{
    uint8_t zero = 0;
    if (wr(s, slot_off(s, i, k) + 2, &zero, 1)) return NORLOG_IO;
    s->tab[i].live &= ~((uint32_t)1u << k);
    if (s->live) s->live--;
    return NORLOG_OK;
}

static int invalidate(norlog_t *s, unsigned i)
{
    uint8_t zero[4] = {0, 0, 0, 0};
    uint8_t h[NORLOG_HDR];
    if (header_read(s, i, h)) return NORLOG_IO;
    uint32_t gen = bytes_get_le(h + 4, 4);
    if (write_checked(s, sector_off(s, i), zero, sizeof zero)) return NORLOG_IO;
    s->tab[i].valid = 0; s->tab[i].live = 0;
    s->tab[i].min_seq = 0; s->tab[i].max_seq = gen; s->tab[i].used = 0;
    if (s->head == i) s->head = 0xffffu;
    return NORLOG_OK;
}

static int restore_head(norlog_t *s)
{
    uint16_t head = 0xffffu;
    uint32_t newest = 0;
    for (unsigned i = 0; i < s->n; i++) if (s->tab[i].valid) {
        uint8_t h[NORLOG_HDR];
        if (header_read(s, i, h)) return NORLOG_IO;
        uint32_t gen = bytes_get_le(h + 4, 4);
        if (head == 0xffffu || gen >= newest) {
            head = (uint16_t)i;
            newest = gen;
        }
    }
    s->head = head;
    s->gen = newest;
    return NORLOG_OK;
}

static int refresh_sector(norlog_t *s, unsigned i)
{
    uint32_t max_seq = 0, max_src = 0;
    return scan_sector(s, i, &max_seq, &max_src);
}

static int recover_migration(norlog_t *s)
{
    if (s->head == 0xffffu) return NORLOG_OK;
    int pending = s->tab[s->head].used == PENDING_MOVE;
    uint8_t h[NORLOG_HDR];
    if (header_read(s, s->head, h)) return NORLOG_IO;
    uint16_t victim = (uint16_t)bytes_get_le(h + 16, 2);
    if (!victim || victim > s->n) return pending ? refresh_sector(s, s->head) : NORLOG_OK;
    unsigned vi = victim - 1u;
    if (!s->tab[vi].valid) return pending ? refresh_sector(s, s->head) : NORLOG_OK;
    uint8_t vh[NORLOG_HDR];
    if (header_read(s, vi, vh)) return NORLOG_IO;
    if (!header_valid(s, vh) ||
        (uint16_t)bytes_get_le(vh + 4, 4) != (uint16_t)bytes_get_le(h + 20, 2)) {
        s->tab[vi].valid = 0;
        s->tab[vi].live = 0;
        return pending ? refresh_sector(s, s->head) : NORLOG_OK;
    }
    unsigned dest = s->head;
    if (invalidate(s, dest)) return NORLOG_IO;
    if (restore_head(s)) return NORLOG_IO;
    return NORLOG_OK;
}

static int recover_pending(norlog_t *s)
{
    if (s->head == 0xffffu) return NORLOG_OK;
    norlog_sector_t *t = &s->tab[s->head];
    if (t->used == PENDING_MOVE) return recover_migration(s);
    if (t->used != PENDING_APPEND) return NORLOG_OK;

    unsigned k = t->min_seq;
    if (k >= s->slots) return NORLOG_IO;
    uint8_t zero[NORLOG_SLOT_MAX] = {0};
    if (write_checked(s, slot_off(s, s->head, k), zero, slot_len(s))) return NORLOG_IO;

    norlog_sector_t saved = *t;
    uint32_t max_seq = 0, max_src = 0;
    if (scan_sector(s, s->head, &max_seq, &max_src)) {
        *t = saved;
        return NORLOG_IO;
    }
    s->live = 0;
    for (unsigned i = 0; i < s->n; i++) {
        uint32_t bits = s->tab[i].live;
        while (bits) { s->live += bits & 1u; bits >>= 1; }
    }
    return NORLOG_OK;
}

static int compact(norlog_t *s)
{
    unsigned victim = s->n, dest = s->n;
    uint32_t high = highest_seq(s);
    unsigned best = s->slots + 1u;
    uint32_t oldest_gen = UINT32_MAX;
    for (unsigned i = 0; i < s->n; i++) {
        norlog_sector_t *t = &s->tab[i];
        if (!t->valid || t->max_seq == high) continue;
        unsigned n = 0;
        uint32_t bits = t->live;
        while (bits) { n += bits & 1u; bits >>= 1; }
        if (n == s->slots) continue;
        uint8_t h[NORLOG_HDR];
        if (header_read(s, i, h)) return NORLOG_IO;
        uint32_t gen = bytes_get_le(h + 4, 4);
        if (n < best || (n == best && gen < oldest_gen)) {
            best = n; oldest_gen = gen; victim = i;
        }
    }
    if (victim == s->n) return NORLOG_FULL;
    if (best == 0) return invalidate(s, victim);
    if (choose_free(s, &dest)) return NORLOG_FULL;
    uint8_t vh[NORLOG_HDR];
    if (header_read(s, victim, vh)) return NORLOG_IO;
    uint16_t vgen = (uint16_t)bytes_get_le(vh + 4, 4);
    int rc = open_sector(s, dest, (uint16_t)(victim + 1u), vgen);
    if (rc) return rc;
    uint8_t b[NORLOG_SLOT_MAX];
    uint32_t copied = 0;
    s->tab[dest].used = PENDING_MOVE;
    for (unsigned k = 0; k < s->slots; k++) {
        if (!(s->tab[victim].live & ((uint32_t)1u << k))) continue;
        if (rd(s, slot_off(s, victim, k), b, slot_len(s))) return NORLOG_IO;
        uint32_t off = slot_off(s, dest, copied);
        if (write_checked(s, off, b, slot_len(s))) return NORLOG_IO;
        uint8_t check[NORLOG_SLOT_MAX];         /* the victim is retired next: do not trust the driver */
        if (rd(s, off, check, slot_len(s)) || memcmp(b, check, slot_len(s))) return NORLOG_IO;
        s->tab[dest].live |= (uint32_t)1u << copied;
        uint32_t seq = seq_of(s, b + 8);
        if (!s->tab[dest].min_seq || seq < s->tab[dest].min_seq) s->tab[dest].min_seq = seq;
        if (seq > s->tab[dest].max_seq) s->tab[dest].max_seq = seq;
        copied++;
    }
    s->tab[dest].used = copied;
    if (invalidate(s, victim)) {
        s->tab[dest].used = PENDING_MOVE;
        return NORLOG_IO;
    }
    return NORLOG_OK;
}

int norlog_init(norlog_t *s, const nor_t *nor, const norlog_cfg_t *cfg, uint32_t base, uint16_t sectors, norlog_sector_t *tab)
{
    if (!s || !nor || !nor->read || !nor->write || !nor->erase || !tab || sectors < 4u || sectors == 0xffffu ||
        !cfg || cfg->rec_len > NORLOG_REC_MAX || cfg->seq_at + 4u > cfg->rec_len || !cfg->magic || cfg->magic == UINT32_MAX) return NORLOG_IO;
    memset(s, 0, sizeof *s);
    s->cfg = *cfg;
    s->slots = (uint8_t)((NORLOG_SECTOR - NORLOG_HDR) / slot_len(s) < NORLOG_SLOTS_MAX ? (NORLOG_SECTOR - NORLOG_HDR) / slot_len(s) : NORLOG_SLOTS_MAX);
    s->nor = nor; s->base = base; s->n = sectors; s->tab = tab; s->head = 0xffffu;
    uint32_t best_gen = 0, checkpoint = 1, checkpoint_src = 0;
    uint32_t max_seq = 0, max_src = 0;
    for (unsigned i = 0; i < s->n; i++) {
        uint8_t h[NORLOG_HDR];
        memset(&s->tab[i], 0, sizeof s->tab[i]);
        if (header_read(s, i, h)) return NORLOG_IO;
        if (!header_valid(s, h)) {
            s->tab[i].max_seq = blank(h, 4) ? 0 : bytes_get_le(h + 4, 4);
            continue;
        }
        s->tab[i].valid = 1;
        uint32_t gen = bytes_get_le(h + 4, 4);
        if (gen >= best_gen) { best_gen = gen; s->head = (uint16_t)i; }
        if (bytes_get_le(h + 8, 4) > checkpoint) {
            checkpoint = bytes_get_le(h + 8, 4); checkpoint_src = bytes_get_le(h + 12, 4);
        }
        if (scan_sector(s, i, &max_seq, &max_src)) return NORLOG_IO;
    }
    s->gen = best_gen;
    if (recover_migration(s)) return NORLOG_IO;
    s->next_seq = max_seq >= checkpoint ? max_seq + 1u : checkpoint;
    if (!s->next_seq) s->next_seq = 1;
    s->cursor = max_seq >= checkpoint ? max_src : checkpoint_src;
    s->live = 0;
    for (unsigned i = 0; i < s->n; i++) {
        uint32_t bits = s->tab[i].live;
        while (bits) { s->live += bits & 1u; bits >>= 1; }
    }
    if (s->head == 0xffffu && free_count(s)) {
        unsigned i;
        if (choose_free(s, &i)) return NORLOG_IO;
        return open_sector(s, i, 0xffffu, 0xffffu);
    }
    return NORLOG_OK;
}

int norlog_append(norlog_t *s, const uint8_t *rec, uint32_t cursor)
{
    if (!s || !rec || seq_of(s, rec) != s->next_seq) return NORLOG_IO;
    if (recover_pending(s)) return NORLOG_IO;
    if (s->head == 0xffffu) return NORLOG_FULL;
    if (s->tab[s->head].used == s->slots) {
        if (free_count(s) > 1u) {
            unsigned i;
            if (choose_free(s, &i) || open_sector(s, i, 0xffffu, 0xffffu)) return NORLOG_IO;
        } else {
            int rc = compact(s);
            if (rc) return rc;
            if (s->head == 0xffffu || s->tab[s->head].used == s->slots) {
                unsigned i;
                if (choose_free(s, &i)) return NORLOG_FULL;
                if (open_sector(s, i, 0xffffu, 0xffffu)) return NORLOG_IO;
            }
        }
    }
    unsigned i = s->head, k = s->tab[i].used;
    uint8_t b[NORLOG_SLOT_MAX];
    memset(b, 0xff, sizeof b);
    bytes_put_le(b + 2, 0xff, 1); bytes_put_le(b + 4, cursor, 4);
    memcpy(b + 8, rec, s->cfg.rec_len);
    bytes_put_le(b, crc(b + 4, 4u + s->cfg.rec_len), 2);
    if (write_checked(s, slot_off(s, i, k), b, slot_len(s))) {
        s->tab[i].used = PENDING_APPEND;
        /* min_seq holds the slot to void until recover_pending rescans */
        s->tab[i].min_seq = k;
        (void)recover_pending(s);
        return NORLOG_IO;
    }
    s->tab[i].live |= (uint32_t)1u << k; s->tab[i].used++;
    if (!s->tab[i].min_seq || seq_of(s, rec) < s->tab[i].min_seq) s->tab[i].min_seq = seq_of(s, rec);
    s->tab[i].max_seq = seq_of(s, rec); s->live++; s->cursor = cursor; s->next_seq++;
    return NORLOG_OK;
}

uint32_t norlog_find(const norlog_t *s, uint32_t from, uint8_t *rec)
{
    uint32_t best = 0; uint8_t b[NORLOG_SLOT_MAX];
    for (unsigned i = 0; i < s->n; i++) if (s->tab[i].valid &&
        s->tab[i].live && s->tab[i].max_seq >= from &&
        (!best || s->tab[i].min_seq < best)) {
        uint32_t bits = s->tab[i].live;
        for (unsigned k = 0; k < s->slots; k++) if (bits & ((uint32_t)1u << k)) {
            uint32_t q;
            if (!slot_seq_read(s, i, k, &q) && q >= from && (!best || q < best)) {
                uint32_t src, verified;
                if (slot_read(s, i, k, b, &src, &verified) != 1 || verified != q) continue;
                best = q;
                if (rec) memcpy(rec, b + 8, s->cfg.rec_len);
                if (q == from) return q;
            }
        }
    }
    return best;
}

int norlog_delete(norlog_t *s, uint32_t from, uint32_t to)
{
    if (from > to) return NORLOG_OK;
    if (recover_pending(s)) return NORLOG_IO;
    uint8_t b[NORLOG_SLOT_MAX];
    for (unsigned i = 0; i < s->n; i++) if (s->tab[i].valid && s->tab[i].live &&
        s->tab[i].max_seq >= from && s->tab[i].min_seq <= to) {
        uint32_t bits = s->tab[i].live;
        for (unsigned k = 0; k < s->slots; k++) if (bits & ((uint32_t)1u << k)) {
            uint32_t q;
            if (slot_seq_read(s, i, k, &q)) return NORLOG_IO;
            if (q < from || q > to) continue;
            uint32_t src, verified;
            int rc = slot_read(s, i, k, b, &src, &verified);
            if (rc < 0) return NORLOG_IO;
            if (rc == 1 && verified == q && set_dead(s, i, k)) return NORLOG_IO;
        }
    }
    return NORLOG_OK;
}

uint32_t norlog_room(const norlog_t *s)
{
    if (s->head != 0xffffu && s->tab[s->head].used >= PENDING_APPEND) return 0;
    uint32_t room = 0, high = highest_seq(s);
    unsigned free = free_count(s);
    if (!free) {
        return s->head == 0xffffu ? 0u : (uint32_t)s->slots - s->tab[s->head].used;
    }
    for (unsigned i = 0; i < s->n; i++) if (s->tab[i].valid) {
        const norlog_sector_t *t = &s->tab[i];
        unsigned live = 0; uint32_t bits = t->live;
        while (bits) { live += bits & 1u; bits >>= 1; }
        room += s->slots - t->used;
        if (t->max_seq != high && live < s->slots) room += t->used - live;
    }
    if (free > 1u) room += (free - 1u) * s->slots;
    return room;
}
