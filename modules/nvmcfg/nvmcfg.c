#include <string.h>
#include "bytepack.h"
#include "nvmcfg.h"

static int64_t field(const nvmcfg_t *c, unsigned i, const uint8_t *p)
{
    unsigned bits = 8u * c->width;
    uint32_t raw = bytes_get_le(p, c->width);
    if (c->items[i].min >= 0) return (int64_t)raw;                       /* unsigned: zero extended */
    if (bits < 32u && ((raw >> (bits - 1u)) & 1u)) raw |= ~((1u << bits) - 1u);
    return (int64_t)(int32_t)raw;                                        /* signed: sign extended */
}

/* Reads the active block into c->rec. Returns 1 if its values are allowed under the policy. */
static int read_block(nvmcfg_t *c)
{
    abstore_load(&c->store, c->rec);
    if (c->policy == NVMCFG_REJECT) {
        for (unsigned i = 0; i < c->count; i++) {
            int64_t v = field(c, i, &c->rec[i * c->width]);
            if (v < c->items[i].min || v > c->items[i].max) return 0;
        }
    }
    return 1;
}

/* Decodes the values of the record in c->rec into c->val. */
static void load(nvmcfg_t *c)
{
    for (unsigned i = 0; i < c->count; i++) {
        int64_t v = field(c, i, &c->rec[i * c->width]);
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
    if (1u + c->seq_bytes + (size_t)c->count * c->width + 2u > NVMCFG_MAX_REC) return -1;

    for (unsigned i = 0; i < c->count; i++) c->val[i] = c->items[i].def;

    abstore_t *a = &c->store;
    *a = (abstore_t){ .io = c->io, .crc = c->crc, .base = c->base, .stride = c->stride,
                      .len = (uint16_t)(c->count * c->width), .unit = 1u,
                      .seq_bytes = c->seq_bytes, .magic = c->magic };
    int none = abstore_init(a);
    if (none < 0) return -1;
    if (!none && !read_block(c)) none = abstore_fallback(a) || !read_block(c);
    if (!none) load(c);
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

    for (unsigned i = 0; i < c->count; i++) bytes_put_le(&c->rec[i * c->width], (uint32_t)c->val[i], c->width);
    abstore_save(&c->store, c->rec);
    return 0;
}
