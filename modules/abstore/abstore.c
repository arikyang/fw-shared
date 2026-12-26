#include "abstore.h"
#include "bytepack.h"

static uint32_t slot_off(const abstore_t *s, int slot)
{
    return s->base + (uint32_t)slot * s->stride;
}

static uint32_t seq_mask(const abstore_t *s)
{
    return 0xFFFFFFFFu >> (8u * (4u - s->seq_bytes));
}

/* true if a is newer than b in modular arithmetic of the configured width */
static int seq_newer(const abstore_t *s, uint32_t a, uint32_t b)
{
    uint32_t d = (a - b) & seq_mask(s);
    return d != 0u && d <= (seq_mask(s) >> 1);
}

/* Continues a CRC over the next bytes. Start with crc = spec->init ^ spec->xorout. */
static uint16_t crc_next(const crc16_spec_t *spec, uint16_t crc, const uint8_t *p, size_t len)
{
    crc16_spec_t next = *spec;
    next.init = crc ^ spec->xorout;
    return crc16_calc(&next, p, len);
}

static int slot_valid(const abstore_t *s, int slot, uint32_t *seq)
{
    uint8_t b[16];
    uint32_t off = slot_off(s, slot);
    uint16_t crc = s->crc->init ^ s->crc->xorout;

    s->io.read(s->io.ctx, off, b, s->unit);
    for (unsigned i = 0; i < s->unit; i++) if (b[i] != s->magic) return 0;
    off += s->unit;
    s->io.read(s->io.ctx, off, b, s->seq_bytes);
    *seq = bytes_get_le(b, s->seq_bytes);
    crc = crc_next(s->crc, crc, b, s->seq_bytes);
    off += s->seq_bytes;
    for (size_t left = s->len; left > 0u; ) {
        size_t n = left < sizeof b ? left : sizeof b;
        s->io.read(s->io.ctx, off, b, n);
        crc = crc_next(s->crc, crc, b, n);
        off += (uint32_t)n;
        left -= n;
    }
    s->io.read(s->io.ctx, off, b, 2u);
    return bytes_get_le(b, 2u) == crc;
}

int abstore_init(abstore_t *s)
{
    if (s->crc == NULL || s->len == 0u || (s->unit != 1u && s->unit != 2u)) return -1;
    if (s->seq_bytes < 1u || s->seq_bytes > 4u || s->seq_bytes % s->unit || s->len % s->unit) return -1;
    if (s->stride < (uint32_t)s->unit + s->seq_bytes + s->len + 2u) return -1;
    if (s->magic == 0u || s->magic == 0xFFu) return -1;

    s->active = -1;
    s->seq = 0u;
    for (int slot = 0; slot < 2; slot++) {
        uint32_t seq;
        if (slot_valid(s, slot, &seq) && (s->active < 0 || seq_newer(s, seq, s->seq))) {
            s->active = (int8_t)slot;
            s->seq = seq;
        }
    }
    return s->active < 0;
}

void abstore_load(const abstore_t *s, void *buf)
{
    s->io.read(s->io.ctx, slot_off(s, s->active) + s->unit + s->seq_bytes, buf, s->len);
}

int abstore_fallback(abstore_t *s)
{
    int other = !s->active;
    uint32_t seq;
    if (!slot_valid(s, other, &seq)) {
        s->active = -1;                 /* seq stays, so the next save is newer than the rejected block */
        return 1;
    }
    s->active = (int8_t)other;
    s->seq = seq;
    return 0;
}

void abstore_save(abstore_t *s, const void *buf)
{
    int target = s->active == 0;
    uint32_t seq = (s->seq + 1u) & seq_mask(s);
    uint32_t off = slot_off(s, target);
    uint32_t body = off + s->unit;
    uint8_t mark[2] = { 0u, 0u };
    uint8_t b[4];
    uint16_t crc;

    if (s->io.invalidate != NULL) s->io.invalidate(s->io.ctx, off);
    else s->io.write(s->io.ctx, off, mark, s->unit);

    bytes_put_le(b, seq, s->seq_bytes);
    crc = crc_next(s->crc, s->crc->init ^ s->crc->xorout, b, s->seq_bytes);
    s->io.write(s->io.ctx, body, b, s->seq_bytes);
    crc = crc_next(s->crc, crc, buf, s->len);
    s->io.write(s->io.ctx, body + s->seq_bytes, buf, s->len);
    bytes_put_le(b, crc, 2u);
    s->io.write(s->io.ctx, body + s->seq_bytes + s->len, b, 2u);

    mark[0] = mark[1] = s->magic;
    s->io.write(s->io.ctx, off, mark, s->unit);              /* commit point */
    s->active = (int8_t)target;
    s->seq = seq;
}

int abstore_save_checked(abstore_t *s, const void *buf)
{
    int old = s->active;
    const uint8_t *want = buf;
    uint32_t old_seq = s->seq, seq, off;
    int ok;

    abstore_save(s, buf);
    ok = slot_valid(s, s->active, &seq) && seq == s->seq;       /* a write that did nothing may leave an older block */
    off = slot_off(s, s->active) + s->unit + s->seq_bytes;
    for (size_t i = 0; ok && i < s->len; i++) {
        uint8_t b;
        s->io.read(s->io.ctx, off + (uint32_t)i, &b, 1u);
        ok = b == want[i];
    }
    if (ok) return 0;
    s->active = (int8_t)old;    /* seq too: after many failures it could otherwise wrap past the old block */
    s->seq = old_seq;
    return -1;
}
