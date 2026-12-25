#include <stdio.h>
#include <string.h>
#include "bytepack.h"
#include "crc16.h"
#include "nvmcfg.h"

#include "check.h"

/* Fake non-volatile memory. budget < 0: unlimited; otherwise that many bytes are written, then power is lost. */
typedef struct { uint8_t mem[64]; long budget; } fake_t;

static void f_read(void *ctx, uint32_t off, void *buf, size_t len)
{
    memcpy(buf, ((fake_t *)ctx)->mem + off, len);
}

static void f_write(void *ctx, uint32_t off, const void *buf, size_t len)
{
    fake_t *f = (fake_t *)ctx;
    for (size_t i = 0; i < len; i++) {
        if (f->budget == 0) return;
        if (f->budget > 0) f->budget--;
        f->mem[off + i] = ((const uint8_t *)buf)[i];
    }
}

static const nvmcfg_item_t items[3] = {
    { "alpha",   0,  100,  5 },
    { "beta",  -50,   50,  0 },
    { "gamma",   1, 1000,  7 },
};

static void setup(nvmcfg_t *c, int64_t *val, fake_t *f, nvmcfg_policy_t p, unsigned seq_bytes)
{
    memset(c, 0, sizeof *c);
    c->items = items;
    c->count = 3u;
    c->val = val;
    c->io.read = f_read;
    c->io.write = f_write;
    c->io.ctx = f;
    c->base = 0u;
    c->stride = 16u;
    c->magic = 0xA5u;
    c->width = 2u;
    c->seq_bytes = (uint8_t)seq_bytes;
    c->crc = &CRC16_MODBUS;
    c->policy = p;
}

/* Power-up: loads the values. */
static int boot(fake_t *f, nvmcfg_policy_t p, unsigned seq_bytes, int64_t v[3])
{
    nvmcfg_t c;
    int64_t val[3];
    setup(&c, val, f, p, seq_bytes);
    f->budget = -1;
    if (nvmcfg_init(&c) != 0) return 0;
    for (unsigned i = 0; i < 3; i++) v[i] = nvmcfg_get(&c, i);
    return 1;
}

/* Power-up, then one set. Returns the set result. */
static int set_once(fake_t *f, nvmcfg_policy_t p, unsigned seq_bytes, unsigned idx, int64_t value)
{
    nvmcfg_t c;
    int64_t val[3];
    setup(&c, val, f, p, seq_bytes);
    f->budget = -1;
    if (nvmcfg_init(&c) != 0) return -2;
    return nvmcfg_set(&c, idx, value);
}

/* Writes a record by hand, using the layout documented in nvmcfg.h, with a valid CRC. */
static void craft(fake_t *f, uint32_t off, unsigned seq_bytes, uint32_t seq, const int64_t v[3])
{
    uint8_t r[16];
    size_t body = seq_bytes + 3u * 2u;
    memset(r, 0xFF, sizeof r);
    r[0] = 0xA5u;
    bytes_put_le(&r[1], seq, seq_bytes);
    for (unsigned i = 0; i < 3; i++) bytes_put_le(&r[1u + seq_bytes + 2u * i], (uint32_t)v[i], 2u);
    bytes_put_le(&r[1u + body], crc16_calc(&CRC16_MODBUS, &r[1], body), 2u);
    memcpy(f->mem + off, r, 1u + body + 2u);
}

static int test_basic(void)
{
    fake_t f;
    int64_t v[3];
    memset(f.mem, 0xFF, sizeof f.mem);
    CHECK(boot(&f, NVMCFG_REJECT, 4, v));
    CHECK(v[0] == 5 && v[1] == 0 && v[2] == 7);                 /* blank NVM: defaults */

    CHECK(set_once(&f, NVMCFG_REJECT, 4, 0, 42) == 0);
    CHECK(set_once(&f, NVMCFG_REJECT, 4, 1, -7) == 0);
    CHECK(set_once(&f, NVMCFG_REJECT, 4, 2, 999) == 0);
    CHECK(boot(&f, NVMCFG_REJECT, 4, v));
    CHECK(v[0] == 42 && v[1] == -7 && v[2] == 999);             /* survives power-up */
    return 0;
}

static int test_seq_wrap(void)
{
    fake_t f;
    int64_t v[3];
    memset(f.mem, 0xFF, sizeof f.mem);
    for (int k = 0; k < 600; k++) {                             /* 8-bit sequence wraps several times */
        int64_t want = k % 101;
        CHECK(set_once(&f, NVMCFG_REJECT, 1, 0, want) == 0);
        CHECK(boot(&f, NVMCFG_REJECT, 1, v));
        CHECK(v[0] == want);
    }
    return 0;
}

static int test_power_cut_sweep(void)
{
    const unsigned seqs[2] = { 1u, 4u };
    for (unsigned si = 0; si < 2; si++) {
        long rec = 1 + (long)seqs[si] + 3 * 2 + 2;              /* record length */
        for (long budget = 0; budget <= rec + 3; budget++) {
            fake_t f;
            int64_t v[3];
            memset(f.mem, 0xFF, sizeof f.mem);
            CHECK(set_once(&f, NVMCFG_REJECT, seqs[si], 0, 10) == 0);   /* old: alpha=10 */
            CHECK(set_once(&f, NVMCFG_REJECT, seqs[si], 1, 3) == 0);    /* old: beta=3 */

            nvmcfg_t c;
            int64_t val[3];
            setup(&c, val, &f, NVMCFG_REJECT, seqs[si]);
            CHECK(nvmcfg_init(&c) == 0);
            f.budget = budget;
            (void)nvmcfg_set(&c, 0u, 77);                      /* power lost after `budget` bytes */

            CHECK(boot(&f, NVMCFG_REJECT, seqs[si], v));
            int is_old = (v[0] == 10 && v[1] == 3 && v[2] == 7);
            int is_new = (v[0] == 77 && v[1] == 3 && v[2] == 7);
            CHECK(is_old || is_new);                            /* never mixed, never defaults */
            /* invalidate (1) + body (rec - 1) + commit (1): only the full write commits */
            CHECK(is_new == (budget >= rec + 1));
        }
    }
    return 0;
}

static int test_clamp_policy(void)
{
    fake_t f;
    int64_t v[3];
    memset(f.mem, 0xFF, sizeof f.mem);
    CHECK(set_once(&f, NVMCFG_CLAMP, 1, 0, 500) == 0);          /* stored as 100 */
    CHECK(boot(&f, NVMCFG_CLAMP, 1, v) && v[0] == 100);
    CHECK(set_once(&f, NVMCFG_CLAMP, 1, 1, -999) == 0);
    CHECK(boot(&f, NVMCFG_CLAMP, 1, v) && v[1] == -50);
    return 0;
}

static int test_reject_policy(void)
{
    fake_t f;
    int64_t v[3];
    nvmcfg_t c;
    int64_t val[3];
    memset(f.mem, 0xFF, sizeof f.mem);
    CHECK(set_once(&f, NVMCFG_REJECT, 1, 0, 60) == 0);

    setup(&c, val, &f, NVMCFG_REJECT, 1);
    f.budget = -1;
    CHECK(nvmcfg_init(&c) == 0);
    CHECK(nvmcfg_set(&c, 0u, 101) == -1);                       /* refused */
    CHECK(nvmcfg_get(&c, 0u) == 60);                            /* unchanged */
    CHECK(nvmcfg_set(&c, 9u, 1) == -1);                         /* invalid index */
    CHECK(boot(&f, NVMCFG_REJECT, 1, v) && v[0] == 60);
    return 0;
}

static int test_fallback_and_crc(void)
{
    fake_t f;
    int64_t v[3];
    memset(f.mem, 0xFF, sizeof f.mem);
    CHECK(set_once(&f, NVMCFG_REJECT, 1, 0, 11) == 0);          /* slot 0 */
    CHECK(set_once(&f, NVMCFG_REJECT, 1, 0, 22) == 0);          /* slot 1 */
    CHECK(boot(&f, NVMCFG_REJECT, 1, v) && v[0] == 22);
    f.mem[16 + 2] ^= 0x01;                                      /* corrupt the newer record */
    CHECK(boot(&f, NVMCFG_REJECT, 1, v) && v[0] == 11);         /* falls back to the older one */
    return 0;
}

static int test_policy_on_load(void)
{
    /* slot 0: seq 1, alpha = 30 (valid). slot 1: seq 2, alpha = 200 (out of range, CRC valid). */
    fake_t f;
    int64_t v[3];
    const int64_t older[3] = { 30, 0, 7 };
    const int64_t newer[3] = { 200, 0, 7 };
    memset(f.mem, 0xFF, sizeof f.mem);
    craft(&f, 0, 1, 1, older);
    craft(&f, 16, 1, 2, newer);
    CHECK(boot(&f, NVMCFG_REJECT, 1, v) && v[0] == 30);         /* out-of-range record is skipped */
    CHECK(boot(&f, NVMCFG_CLAMP, 1, v) && v[0] == 100);         /* newest record, clamped */
    return 0;
}

static int test_layout_checks(void)
{
    fake_t f;
    nvmcfg_t c;
    int64_t val[3];
    memset(f.mem, 0xFF, sizeof f.mem);
    setup(&c, val, &f, NVMCFG_REJECT, 4);
    c.stride = 8u;                                              /* smaller than the record */
    CHECK(nvmcfg_init(&c) != 0);
    setup(&c, val, &f, NVMCFG_REJECT, 4);
    c.seq_bytes = 0u;
    CHECK(nvmcfg_init(&c) != 0);
    return 0;
}

/* Erase-style invalidation: the hook sets the whole slot to 0xFF instead of writing a zero byte. */
static int inv_calls;
static void f_invalidate(void *ctx, uint32_t off)
{
    fake_t *f = (fake_t *)ctx;
    inv_calls++;
    if (f->budget == 0) return;
    if (f->budget > 0) f->budget--;
    memset(f->mem + off, 0xFF, 16u);
}

static int test_invalidate_hook(void)
{
    /* normal use: the hook is called once per set and the values persist */
    {
        fake_t f;
        int64_t v[3];
        nvmcfg_t c;
        int64_t val[3];
        memset(f.mem, 0xFF, sizeof f.mem);
        for (int k = 0; k < 5; k++) {
            setup(&c, val, &f, NVMCFG_REJECT, 1);
            c.io.invalidate = f_invalidate;
            f.budget = -1;
            inv_calls = 0;
            CHECK(nvmcfg_init(&c) == 0);
            CHECK(nvmcfg_set(&c, 0u, 10 + k) == 0);
            CHECK(inv_calls == 1);
        }
        CHECK(boot(&f, NVMCFG_REJECT, 1, v) && v[0] == 14);
    }
    /* power cut at every byte, with the hook: the result is never mixed */
    for (long budget = 0; budget <= 1 + 1 + 3 * 2 + 2 + 2; budget++) {
        fake_t f;
        int64_t v[3];
        nvmcfg_t c;
        int64_t val[3];
        memset(f.mem, 0xFF, sizeof f.mem);
        CHECK(set_once(&f, NVMCFG_REJECT, 1, 0, 10) == 0);       /* old: alpha=10 */
        setup(&c, val, &f, NVMCFG_REJECT, 1);
        c.io.invalidate = f_invalidate;
        f.budget = -1;
        CHECK(nvmcfg_init(&c) == 0);
        f.budget = budget;
        (void)nvmcfg_set(&c, 0u, 77);
        CHECK(boot(&f, NVMCFG_REJECT, 1, v));
        CHECK(v[0] == 10 || v[0] == 77);
        CHECK(v[1] == 0 && v[2] == 7);
    }
    return 0;
}

int main(void)
{
    if (test_basic()) return 1;
    if (test_seq_wrap()) return 1;
    if (test_power_cut_sweep()) return 1;
    if (test_clamp_policy()) return 1;
    if (test_reject_policy()) return 1;
    if (test_fallback_and_crc()) return 1;
    if (test_policy_on_load()) return 1;
    if (test_layout_checks()) return 1;
    if (test_invalidate_hook()) return 1;
    return 0;
}
