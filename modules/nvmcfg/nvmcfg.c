#include <string.h>
#include "bytepack.h"
#include "nvmcfg.h"

static uint32_t seq_mask(const nvmcfg_t *c)
{
    return c->seq_bytes >= 4u ? 0xFFFFFFFFu : ((1u << (8u * c->seq_bytes)) - 1u);
}

/* true if a is newer than b in modular sequence arithmetic of the configured width */
static int seq_newer(const nvmcfg_t *c, uint32_t a, uint32_t b)
{
    uint32_t m = seq_mask(c);
    uint32_t d = (a - b) & m;
    return d != 0u && d <= (m >> 1);
}

static size_t body_len(const nvmcfg_t *c)
{
    return c->seq_bytes + (size_t)c->count * c->width;
}

static int64_t field(const nvmcfg_t *c, unsigned i, const uint8_t *p)
{
    unsigned bits = 8u * c->width;
    uint32_t raw = bytes_get_le(p, c->width);
    if (c->items[i].min >= 0) return (int64_t)raw;                       /* unsigned: zero extended */
    if (bits < 32u && ((raw >> (bits - 1u)) & 1u)) raw |= ~((1u << bits) - 1u);
    return (int64_t)(int32_t)raw;                                        /* signed: sign extended */
}

/* Reads slot s into c->rec. Returns 1 and its sequence number if the record is valid under the policy. */
static int slot_valid(nvmcfg_t *c, unsigned s, uint32_t *seq)
{
    size_t body = body_len(c);
    uint8_t *r = c->rec;

    c->io.read(c->io.ctx, c->base + s * c->stride, r, body + 3u);
    if (r[0] != c->magic) return 0;
    if (crc16_calc(c->crc, &r[1], body) != bytes_get_le(&r[1u + body], 2u)) return 0;
    if (c->policy == NVMCFG_REJECT) {
        for (unsigned i = 0; i < c->count; i++) {
            int64_t v = field(c, i, &r[1u + c->seq_bytes + i * c->width]);
            if (v < c->items[i].min || v > c->items[i].max) return 0;
        }
    }
    *seq = bytes_get_le(&r[1], c->seq_bytes);
    return 1;
}

/* Decodes the values of the record in c->rec into c->val. */
static void load(nvmcfg_t *c)
{
    for (unsigned i = 0; i < c->count; i++) {
        int64_t v = field(c, i, &c->rec[1u + c->seq_bytes + i * c->width]);
        if (c->policy == NVMCFG_CLAMP) {
            if (v < c->items[i].min) v = c->items[i].min;
            if (v > c->items[i].max) v = c->items[i].max;
        }
        c->val[i] = v;
    }
}

int nvmcfg_init(nvmcfg_t *c)
{
    if (c->count == 0u || c->items == NULL || c->val == NULL || c->crc == NULL) return -1;
    if (c->width < 1u || c->width > 4u || c->seq_bytes < 1u || c->seq_bytes > 4u) return -1;
    if (1u + body_len(c) + 2u > NVMCFG_MAX_REC || c->stride < 1u + body_len(c) + 2u) return -1;

    for (unsigned i = 0; i < c->count; i++) c->val[i] = c->items[i].def;
    c->active = -1;
    c->active_seq = 0u;
    for (unsigned s = 0; s < 2u; s++) {
        uint32_t seq = 0u;
        if (slot_valid(c, s, &seq) && (c->active < 0 || seq_newer(c, seq, c->active_seq))) {
            load(c);
            c->active = (int)s;
            c->active_seq = seq;
        }
    }
    return 0;
}

int nvmcfg_find(const nvmcfg_t *c, const char *name, size_t len)
{
    for (unsigned i = 0; i < c->count; i++) {
        const char *n = c->items[i].name;
        if (strlen(n) == len && memcmp(n, name, len) == 0) return (int)i;
    }
    return -1;
}

const char *nvmcfg_name(const nvmcfg_t *c, unsigned idx)
{
    return c->items[idx].name;
}

int64_t nvmcfg_get(const nvmcfg_t *c, unsigned idx)
{
    return c->val[idx];
}

int nvmcfg_set(nvmcfg_t *c, unsigned idx, int64_t value)
{
    if (idx >= c->count) return -1;
    if (value < c->items[idx].min || value > c->items[idx].max) {
        if (c->policy == NVMCFG_REJECT) return -1;
        value = (value < c->items[idx].min) ? c->items[idx].min : c->items[idx].max;
    }
    c->val[idx] = value;

    unsigned target = (c->active == 0) ? 1u : 0u;
    uint32_t seq = (c->active < 0) ? 1u : ((c->active_seq + 1u) & seq_mask(c));
    uint32_t off = c->base + target * c->stride;
    size_t body = body_len(c);
    uint8_t *r = c->rec;
    uint8_t zero = 0u;

    if (c->io.invalidate != NULL) {
        c->io.invalidate(c->io.ctx, off);                   /* invalidate the slot being overwritten */
    } else {
        c->io.write(c->io.ctx, off, &zero, 1u);
    }
    bytes_put_le(&r[1], seq, c->seq_bytes);
    for (unsigned i = 0; i < c->count; i++) {
        bytes_put_le(&r[1u + c->seq_bytes + i * c->width], (uint32_t)c->val[i], c->width);
    }
    bytes_put_le(&r[1u + body], crc16_calc(c->crc, &r[1], body), 2u);
    c->io.write(c->io.ctx, off + 1u, &r[1], body + 2u);
    c->io.write(c->io.ctx, off, &c->magic, 1u);              /* commit point */

    c->active = (int)target;
    c->active_seq = seq;
    return 0;
}
