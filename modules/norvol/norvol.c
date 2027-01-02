#include <string.h>
#include "norvol.h"
#include "bytepack.h"

#define DIR_LEN  20u
#define WRITING  1u
#define CLOSED   2u
#define DIRTY    1u         /* the directory does not have this yet */
#define EXACT    2u         /* live was counted after this boot */
#define NONE     0xffu

static uint32_t vol_base(const norvol_t *v, unsigned i)
{
    return v->base + (NORVOL_DIR(v->m.n) + (uint32_t)i * v->m.per) * NORLOG_SECTOR;
}

/* Put this volume's state into the directory, then drop its previous record. */
static int put(norvol_t *v, unsigned i, uint8_t kind)
{
    uint8_t b[DIR_LEN];
    norvol_sum_t *s = &v->m.sum[i];
    uint32_t old = s->ent, seq = v->dir.next_seq;
    memset(b, 0xff, sizeof b);
    bytes_put_le(b, seq, 4); b[4] = (uint8_t)i; b[5] = kind;
    bytes_put_le(b + 6, s->live, 2); bytes_put_le(b + 8, s->min, 4);
    bytes_put_le(b + 12, s->max, 4); bytes_put_le(b + 16, s->room, 2);
    if (norlog_append(&v->dir, b, v->log.cursor)) return NORLOG_IO;
    s->ent = seq; s->kind = kind; s->flags &= (uint8_t)~DIRTY;
    if (old) (void)norlog_delete(&v->dir, old, old);        /* if it stays, the newer one counts; boot deletes it */
    return NORLOG_OK;
}

/* Take over what an open volume knows. */
static void refresh(norvol_t *v, unsigned i, const norlog_t *l)
{
    norvol_sum_t *s = &v->m.sum[i];
    uint32_t room = norlog_room(l);
    unsigned bad = norlog_bad(l);
    if (room > 0xffffu) room = 0xffffu;
    if (s->live != l->live || s->room != room) s->flags |= DIRTY;
    s->live = (uint16_t)l->live; s->room = (uint16_t)room;
    s->bad = (uint8_t)(bad > 255u ? 255u : bad); s->flags |= EXACT;
    s->strikes = (uint8_t)l->strikes;                       /* deletes that keep failing must add up, also when closed in between */
}

/* No live record in it is older than this. From RAM, so that a misread cannot make it too high. */
static uint32_t oldest(const norlog_t *l)
{
    uint32_t q = l->next_seq;
    for (unsigned k = 0; k < l->n; k++) if (l->tab[k].valid && l->tab[k].live && l->tab[k].min_seq < q) q = l->tab[k].min_seq;
    return q;
}

static int find_open(const norvol_t *v, unsigned i)
{
    for (unsigned k = 0; k + 1u < v->m.open; k++) if (v->id[k] == i) return (int)k;
    return -1;
}

static int close_slot(norvol_t *v, unsigned k)
{
    unsigned i = v->id[k];
    if (i == NONE) return NORLOG_OK;
    if ((v->m.sum[i].flags & DIRTY) && put(v, i, CLOSED)) return NORLOG_IO;
    v->lost += norlog_lost(&v->m.rd[k]);
    v->id[k] = NONE;
    return NORLOG_OK;
}

static norlog_t *vol_open(norvol_t *v, unsigned i)
{
    norvol_sum_t *s = &v->m.sum[i];
    unsigned k = 0;
    int hit;
    if (i == v->w) return &v->log;
    hit = find_open(v, i);
    if (hit >= 0) { v->at[hit] = ++v->tick; return &v->m.rd[hit]; }
    for (unsigned j = 0; j + 1u < v->m.open; j++) {
        if (v->id[j] == NONE) { k = j; break; }
        if (v->tick - v->at[j] > v->tick - v->at[k]) k = j;
    }
    if (close_slot(v, k)) return NULL;
    v->opens++;
    if (norlog_init(&v->m.rd[k], v->log.nor, &v->log.cfg, vol_base(v, i), v->m.per, v->m.rd[k].tab)) return NULL;
    if ((s->flags & EXACT) && v->m.rd[k].live < s->live) v->lost += s->live - v->m.rd[k].live;
    v->id[k] = (uint8_t)i; v->at[k] = ++v->tick;
    v->m.rd[k].strikes = s->strikes;
    refresh(v, i, &v->m.rd[k]);
    return &v->m.rd[k];
}

static uint32_t live_of(const norvol_t *v, unsigned i) { return i == v->w ? v->log.live : v->m.sum[i].live; }
static uint32_t max_of(const norvol_t *v, unsigned i) { return i == v->w ? v->log.next_seq - 1u : v->m.sum[i].max; }

/* Room that can be used: with less than a sector left, a volume would only copy records back and forth. */
static uint32_t usable(const norvol_t *v, unsigned i) { return v->m.sum[i].room >= v->log.slots ? v->m.sum[i].room : 0; }

/* The next empty volume, else (if `full`) the one with the most room. w: none. */
static unsigned pick(const norvol_t *v, int full)
{
    unsigned best = v->w;
    uint32_t most = 0;
    for (unsigned j = 1; j < v->m.n; j++) {
        unsigned i = (v->w + j) % v->m.n;
        uint32_t room = usable(v, i);
        if (room && !v->m.sum[i].live) return i;
        if (full && room > most) { most = room; best = i; }
    }
    return best;
}

/* Write into another volume from now on, because this one is full or has had its turn. */
static int move_on(norvol_t *v, int full)
{
    unsigned i, k, old = v->w;
    uint32_t next = v->log.next_seq;
    norlog_t *l, t;
    do {                                                    /* opening it may show less room than the directory said */
        if ((i = pick(v, full)) == old) return NORLOG_FULL;
        if (!(l = vol_open(v, i))) return NORLOG_IO;
    } while (!usable(v, i));
    k = (unsigned)find_open(v, i);
    v->m.sum[i].min = l->live ? oldest(l) : next; v->m.sum[i].max = next - 1u;
    if (put(v, i, WRITING)) return NORLOG_IO;

    refresh(v, old, &v->log);
    v->m.sum[old].max = next - 1u;
    t = v->log; v->log = *l; *l = t;
    v->log.next_seq = next; v->log.cursor = t.cursor;
    v->id[k] = (uint8_t)old; v->at[k] = ++v->tick;
    v->w = (uint8_t)i;
    if (put(v, old, CLOSED)) v->m.sum[old].flags |= DIRTY;
    return NORLOG_OK;
}

int norvol_plain(norvol_t *v, const nor_t *nor, const norlog_cfg_t *cfg, uint32_t base, uint16_t sectors, norlog_sector_t *tab)
{
    if (!v) return NORLOG_IO;
    memset(v, 0, sizeof *v);
    return norlog_init(&v->log, nor, cfg, base, sectors, tab);
}

/* Also when that cannot be read: opening it finds out. */
static int has_magic(const norvol_t *v, unsigned i)
{
    uint8_t b[4];
    for (unsigned k = 0; k < v->m.per; k++) {
        if (v->log.nor->read(v->log.nor->ctx, vol_base(v, i) + k * NORLOG_SECTOR, b, sizeof b) ||
            bytes_get_le(b, 4) == v->log.cfg.magic) return 1;
    }
    return 0;
}

int norvol_init(norvol_t *v, const nor_t *nor, const norlog_cfg_t *cfg, uint32_t base, const norvol_mem_t *m)
{
    norlog_cfg_t dc = { 0, DIR_LEN, 0 };
    uint8_t b[DIR_LEN];
    uint32_t newest = 0, next = 1, cursor, q;
    unsigned w = NONE;
    if (!v || !nor || !nor->read || !cfg || !m || !m->sum || !m->rd || !m->tab || m->n < 2u || m->n > NORVOL_MAX ||
        m->per < 4u || m->open < 2u || m->open > sizeof v->id + 1u) return NORLOG_IO;
    memset(v, 0, sizeof *v);
    memset(m->sum, 0, m->n * sizeof *m->sum);
    memset(v->id, NONE, sizeof v->id);
    v->m = *m; v->base = base; v->w = NONE;
    dc.magic = ~cfg->magic;
    v->log.tab = m->tab + NORVOL_DIR(m->n);                 /* each open norlog keeps its part of tab, also when they change places */
    for (unsigned k = 0; k + 1u < m->open; k++) m->rd[k].tab = v->log.tab + (size_t)m->per * (k + 1u);
    if (norlog_init(&v->dir, nor, &dc, base, (uint16_t)NORVOL_DIR(m->n), m->tab)) return NORLOG_IO;
    v->log.nor = nor; v->log.cfg = *cfg; v->log.slots = 1; v->log.cursor = v->dir.cursor;

    for (q = 0; (q = norlog_find(&v->dir, q + 1u, b)) != 0;) {
        unsigned i = b[4];
        norvol_sum_t *s;
        if (i >= m->n) { (void)norlog_delete(&v->dir, q, q); continue; }
        s = &m->sum[i];
        if (s->ent) (void)norlog_delete(&v->dir, s->ent, s->ent);
        s->ent = q; s->kind = b[5];
        s->live = (uint16_t)bytes_get_le(b + 6, 2); s->room = (uint16_t)bytes_get_le(b + 16, 2);
        s->min = bytes_get_le(b + 8, 4); s->max = bytes_get_le(b + 12, 4);
        if (s->max >= next) next = s->max + 1u;
        if (s->kind == WRITING && q > newest) { newest = q; w = i; }
    }
    cursor = v->dir.cursor;

    for (unsigned i = 0; i < m->n; i++) {
        norvol_sum_t *s = &m->sum[i];
        norlog_t *l;
        int seen = 1;
        if (s->ent && s->kind == CLOSED) continue;
        if (!s->ent) seen = has_magic(v, i);
        if (!seen) {
            s->room = (uint16_t)((m->per - 2u) * ((NORLOG_SECTOR - NORLOG_HDR) / (8u + cfg->rec_len) < NORLOG_SLOTS_MAX ?
                                                  (NORLOG_SECTOR - NORLOG_HDR) / (8u + cfg->rec_len) : NORLOG_SLOTS_MAX));
            if (put(v, i, CLOSED)) return NORLOG_IO;
            continue;
        }
        if (i == w) continue;
        l = vol_open(v, i);                                 /* was being closed, or its record is lost */
        if (!l) return NORLOG_IO;
        s->min = oldest(l); s->max = l->next_seq - 1u;
        if (l->next_seq > next) { next = l->next_seq; cursor = l->cursor; }
        if (put(v, i, CLOSED)) return NORLOG_IO;
    }
    if (w == NONE) {                                        /* nothing was being written: start with the first that has room */
        for (w = 0; w < m->n && !m->sum[w].room; w++) {}
        if (w == m->n) w = 0;
        m->sum[w].max = next - 1u;
        v->log.cursor = cursor;
        if (put(v, w, WRITING)) return NORLOG_IO;
    }
    for (unsigned k = 0; k + 1u < m->open; k++) if (v->id[k] == w) v->id[k] = NONE;
    if (norlog_init(&v->log, nor, cfg, vol_base(v, w), m->per, v->log.tab)) return NORLOG_IO;
    v->w = (uint8_t)w;
    m->sum[w].min = v->log.live ? oldest(&v->log) : next;
    if (v->log.next_seq < next) { v->log.next_seq = next; v->log.cursor = cursor; }
    return NORLOG_OK;
}

int norvol_append(norvol_t *v, const uint8_t *rec, uint32_t cursor)
{
    int rc;
    if (v->m.n && v->log.next_seq - 1u - v->m.sum[v->w].max >= (uint32_t)v->m.per * v->log.slots &&
        move_on(v, 0) == NORLOG_IO) return NORLOG_IO;
    rc = norlog_append(&v->log, rec, cursor);
    /* Also when bad sectors leave this volume no way to go on. Not while a failed slot is still in doubt: then there is a head. */
    if (v->m.n && (rc == NORLOG_FULL || (rc == NORLOG_IO && v->log.head == 0xffffu))) {
        int moved = move_on(v, 1);
        if (moved == NORLOG_OK) rc = norlog_append(&v->log, rec, cursor);
        else if (moved == NORLOG_IO) rc = NORLOG_IO;
    }
    return rc;
}

uint32_t norvol_find(norvol_t *v, uint32_t from, uint8_t *rec)
{
    uint64_t seen = 0;
    uint32_t best = 0;
    if (!v->m.n) return norlog_find(&v->log, from, rec);
    for (;;) {
        unsigned i = v->m.n;
        uint32_t q;
        norlog_t *l;
        for (unsigned j = 0; j < v->m.n; j++) {
            if ((seen >> j & 1u) || !live_of(v, j) || max_of(v, j) < from || (best && v->m.sum[j].min >= best)) continue;
            if (i == v->m.n || v->m.sum[j].min < v->m.sum[i].min) i = j;
        }
        if (i == v->m.n) return best;
        seen |= (uint64_t)1u << i;
        l = vol_open(v, i);
        if (!l) return NORVOL_UNREAD;
        q = norlog_find(l, from, best ? NULL : rec);
        v->m.sum[i].min = oldest(l);
        if (!q || (best && q > best)) continue;
        if (best && rec && norlog_find(l, q, rec) != q) return NORVOL_UNREAD;
        best = q;
    }
}

int norvol_delete(norvol_t *v, uint32_t from, uint32_t to)
{
    if (!v->m.n || from > to) return norlog_delete(&v->log, from, to);
    for (unsigned i = 0; i < v->m.n; i++) {
        norlog_t *l;
        int rc;
        if (!live_of(v, i) || max_of(v, i) < from || v->m.sum[i].min > to) continue;
        l = vol_open(v, i);
        if (!l) return NORLOG_IO;
        rc = norlog_delete(l, from, to);
        if (i != v->w) {
            refresh(v, i, l);
            if (!l->live && (v->m.sum[i].flags & DIRTY) && put(v, i, CLOSED)) return NORLOG_IO;
        }
        if (rc) return rc;
    }
    return NORLOG_OK;
}

uint32_t norvol_room(const norvol_t *v)
{
    uint32_t room = norlog_room(&v->log);
    for (unsigned i = 0; i < v->m.n; i++) if (i != v->w) room += usable(v, i);
    return room;
}

uint32_t norvol_live(const norvol_t *v)
{
    uint32_t n = v->log.live;
    for (unsigned i = 0; i < v->m.n; i++) if (i != v->w) n += v->m.sum[i].live;
    return n;
}

uint32_t norvol_last(norvol_t *v, uint8_t *rec)
{
    uint32_t q = norlog_last(&v->log, rec);
    unsigned i = v->w;
    norlog_t *l;
    for (unsigned j = 0; j < v->m.n; j++) if (j != v->w && v->m.sum[j].max > q &&
        (i == v->w || v->m.sum[j].max > v->m.sum[i].max)) i = j;
    if (i == v->w) return q;
    l = vol_open(v, i);
    return l ? norlog_last(l, rec) : 0;
}

int norvol_scrub(norvol_t *v)
{
    unsigned k = v->m.n ? v->tick++ % v->m.open : 0;
    norlog_t *l = k && v->id[k - 1u] != NONE ? &v->m.rd[k - 1u] : &v->log;
    int rc = norlog_scrub(l);
    if (l != &v->log) refresh(v, v->id[k - 1u], l);
    return rc;
}

uint32_t norvol_lost(const norvol_t *v)
{
    uint32_t n = v->lost + norlog_lost(&v->log);
    if (v->m.n) for (unsigned k = 0; k + 1u < v->m.open; k++) if (v->id[k] != NONE) n += norlog_lost(&v->m.rd[k]);
    return n;
}

unsigned norvol_bad(const norvol_t *v)
{
    unsigned n = norlog_bad(&v->log);
    if (v->m.n) n += norlog_bad(&v->dir);
    for (unsigned i = 0; i < v->m.n; i++) if (i != v->w) n += v->m.sum[i].bad;
    return n;
}
