#include <string.h>
#include "abstore.h"
#include "check.h"

/* Fake memory. Power is lost at the budget-th write step (budget < 0: never).
 * EEPROM: a step is one byte, any value can be written.
 * Flash: a step is one half-word, which must have been erased since it was last written. */
typedef struct { uint8_t mem[256]; long budget, steps; int flash, misuse; } nv_t;

#define STRIDE 64u

static int step(nv_t *f)
{
    if (f->budget >= 0 && f->steps >= f->budget) return 0;
    f->steps++;
    return 1;
}
static void nv_read(void *ctx, uint32_t off, void *buf, size_t len) { memcpy(buf, ((nv_t *)ctx)->mem + off, len); }
static void nv_write(void *ctx, uint32_t off, const void *buf, size_t len)
{
    nv_t *f = ctx;
    const uint8_t *p = buf;
    size_t n = f->flash ? 2u : 1u;
    if (off % n || len % n) { f->misuse++; return; }
    for (; len; off += n, p += n, len -= n) {
        if (!step(f)) return;
        if (f->flash && (f->mem[off] != 0xFF || f->mem[off + 1] != 0xFF)) f->misuse++;
        memcpy(f->mem + off, p, n);
    }
}
static void nv_erase(void *ctx, uint32_t off)          /* interrupted halfway: only part of the page is erased */
{
    nv_t *f = ctx;
    for (uint32_t i = 0; i < STRIDE; i += 16u) { if (!step(f)) return; memset(f->mem + off + i, 0xFF, 16u); }
}

typedef struct { const char *name; int flash; uint8_t seq_bytes; uint16_t len; const crc16_spec_t *crc; } mode_t_;
static const crc16_spec_t X25 = { 0x8408u, 0xFFFFu, 0xFFFFu, 1u };     /* nonzero final XOR */
static const mode_t_ modes[] = {
    { "eeprom 1-byte seq", 0, 1, 37, &CRC16_MODBUS },
    { "eeprom 4-byte seq", 0, 4, 16, &CRC16_CCITT_FALSE },
    { "eeprom xorout",     0, 3, 1,  &X25 },
    { "flash",             1, 2, 38, &CRC16_CCITT_FALSE },
};

static int start(abstore_t *s, nv_t *f, const mode_t_ *m)
{
    memset(s, 0, sizeof *s);
    s->io = (abstore_io_t){ nv_read, nv_write, f, m->flash ? nv_erase : NULL };
    s->crc = m->crc; s->base = 32u; s->stride = STRIDE; s->len = m->len;
    s->unit = m->flash ? 2u : 1u; s->seq_bytes = m->seq_bytes; s->magic = 0xA5u;
    f->budget = -1; f->steps = 0;
    return abstore_init(s);
}
static void blank(nv_t *f, const mode_t_ *m) { memset(f, 0, sizeof *f); memset(f->mem, 0xFF, sizeof f->mem); f->flash = m->flash; }
static void fill(uint8_t *b, unsigned len, int k) { for (unsigned i = 0; i < len; i++) b[i] = (uint8_t)(k * 31 + i * 7); }

/* Power-up. Returns which block is stored: k if it is fill(k) for a k in [lo, hi], -1 none, -2 anything else. */
static int boot(nv_t *f, const mode_t_ *m, int lo, int hi)
{
    abstore_t s; uint8_t got[64], want[64];
    int r = start(&s, f, m);
    if (r) return r == 1 ? -1 : -2;
    abstore_load(&s, got);
    for (int k = lo; k <= hi; k++) { fill(want, m->len, k); if (!memcmp(got, want, m->len)) return k; }
    return -2;
}
static void save(nv_t *f, const mode_t_ *m, int k)
{
    abstore_t s; uint8_t b[64];
    (void)start(&s, f, m);
    fill(b, m->len, k);
    abstore_save(&s, b);
}

int main(void)
{
    for (unsigned mi = 0; mi < sizeof modes / sizeof *modes; mi++) {
        const mode_t_ *m = &modes[mi];
        nv_t f; abstore_t s; uint8_t b[64];

        blank(&f, m);
        CHECK_AS(boot(&f, m, 0, 9) == -1, "%s: blank memory holds nothing", m->name);
        int ok = 1;
        for (int k = 0; k < 600; k++) { save(&f, m, k % 200); ok &= boot(&f, m, 0, 199) == k % 200; }
        CHECK_AS(ok, "%s: 600 saves, each survives power-up", m->name);
        (void)start(&s, &f, m);
        ok = 1;
        for (int k = 0; k < 5; k++) {
            fill(b, m->len, k); abstore_save(&s, b);
            nv_t g = f; ok &= boot(&g, m, 0, 9) == k;
        }
        CHECK_AS(ok, "%s: several saves without power-up", m->name);

        /* The layout documented in abstore.h: other firmware versions must be able to read it. */
        blank(&f, m); save(&f, m, 1);
        const uint8_t *r = &f.mem[32]; unsigned u = m->flash ? 2u : 1u, body = m->seq_bytes + m->len;
        fill(b, m->len, 1);
        uint16_t crc = crc16_calc(m->crc, r + u, body);
        CHECK_AS(r[0] == 0xA5 && r[u - 1u] == 0xA5 && r[u] == 1 && !memcmp(r + u + m->seq_bytes, b, m->len)
                 && r[u + body] == (crc & 0xFF) && r[u + body + 1u] == crc >> 8, "%s: documented layout", m->name);
        CHECK_AS(f.misuse == 0, "%s: only erased, aligned units are written", m->name);

        /* Power cut at every step, then a second cut while saving again, then a full save. */
        blank(&f, m); save(&f, m, 1); save(&f, m, 2); save(&f, m, 3);
        nv_t before = f;
        save(&f, m, 4);
        long n = f.steps;
        int bad = 0, late = 0, bad2 = 0, bad3 = 0;
        for (long c = 0; c <= n; c++) {
            nv_t g = before;
            (void)start(&s, &g, m); g.budget = c; fill(b, m->len, 4); abstore_save(&s, b);
            int got = boot(&g, m, 3, 4);
            bad += got < 3; late += (got == 4) != (c >= n);
            for (long c2 = 0; c2 <= n; c2 += 3) {
                nv_t h = g;
                (void)start(&s, &h, m); h.budget = c2; fill(b, m->len, 5); abstore_save(&s, b);
                int again = boot(&h, m, 3, 5);
                bad2 += again != 5 && again != got;
                save(&h, m, 6); bad3 += boot(&h, m, 6, 6) != 6 || h.misuse;
            }
        }
        CHECK_AS(bad == 0, "%s: power cut at any step leaves the old or the new block", m->name);
        CHECK_AS(late == 0, "%s: only the last step commits", m->name);
        CHECK_AS(bad2 == 0, "%s: a second power cut in a row is safe too", m->name);
        CHECK_AS(bad3 == 0, "%s: saving works again after two power cuts", m->name);

        /* Every single flipped bit in the newest slot must be noticed. */
        blank(&f, m); save(&f, m, 1); save(&f, m, 2);
        int missed = 0;
        for (unsigned bit = 0; bit < 8u * ((m->flash ? 2u : 1u) + m->seq_bytes + m->len + 2u); bit++) {
            nv_t g = f; g.mem[32u + STRIDE + bit / 8u] ^= (uint8_t)(1u << (bit % 8u));
            missed += boot(&g, m, 1, 2) != 1;
        }
        CHECK_AS(missed == 0, "%s: any flipped bit falls back to the older block", m->name);

        /* A block the caller rejects. */
        CHECK_AS(start(&s, &f, m) == 0 && abstore_fallback(&s) == 0, "%s: fallback finds the older block", m->name);
        fill(b, m->len, 7); abstore_save(&s, b);
        CHECK_AS(boot(&f, m, 0, 9) == 7, "%s: a save after fallback is the newest", m->name);
        blank(&f, m); save(&f, m, 1); save(&f, m, 2); save(&f, m, 3); save(&f, m, 4);
        f.mem[32] = 0u;                                /* the older slot is damaged, the newer one is rejected */
        CHECK_AS(start(&s, &f, m) == 0 && abstore_fallback(&s) == 1, "%s: fallback with nothing left", m->name);
        fill(b, m->len, 8); abstore_save(&s, b);
        CHECK_AS(boot(&f, m, 0, 9) == 8, "%s: saving after nothing was left", m->name);
        int outside = 0;
        for (unsigned i = 0; i < 32u; i++) outside += f.mem[i] != 0xFF;
        for (unsigned i = 32u + 2u * STRIDE; i < sizeof f.mem; i++) outside += f.mem[i] != 0xFF;
        CHECK_AS(outside == 0, "%s: nothing outside the slots is written", m->name);
    }

    nv_t f; abstore_t s;
#define REFUSED(field, v) do { blank(&f, &modes[3]); (void)start(&s, &f, &modes[3]); s.field = v; CHECK(abstore_init(&s) == -1); } while (0)
    REFUSED(stride, 43u); REFUSED(len, 37u); REFUSED(len, 0u); REFUSED(seq_bytes, 1u); REFUSED(seq_bytes, 6u);
    REFUSED(unit, 4u); REFUSED(magic, 0u); REFUSED(magic, 0xFFu); REFUSED(crc, NULL);
    blank(&f, &modes[3]); (void)start(&s, &f, &modes[3]); s.stride = 44u; CHECK(abstore_init(&s) == 1);
    return 0;
}
