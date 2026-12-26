#include <string.h>
#include "abstore.h"
#include "check.h"

/* A failed write must be reported, and must not cost the old block. The fake memory ignores or damages one write. */
enum { LEN = 20, STRIDE = 32 };
static uint8_t mem[2 * STRIDE];
static int writes, fail_at, how, fail_all;      /* how: 0 nothing written, 1 one bit wrong, 2 only the first half */

static void rd(void *ctx, uint32_t off, void *b, size_t n) { (void)ctx; memcpy(b, mem + off, n); }
static void wr(void *ctx, uint32_t off, const void *b, size_t n)
{
    (void)ctx;
    int bad = writes++ == fail_at || fail_all;
    if (!bad) memcpy(mem + off, b, n);
    else if (how == 1) { memcpy(mem + off, b, n); mem[off] ^= 0x10; }
    else if (how == 2) memcpy(mem + off, b, n / 2);
}
static int start(abstore_t *s)
{
    *s = (abstore_t){ .io = { rd, wr, NULL, NULL }, .crc = &CRC16_CCITT_FALSE, .stride = STRIDE, .len = LEN, .unit = 1, .seq_bytes = 1, .magic = 0xA5 };
    writes = 0; fail_at = -1; fail_all = 0;
    return abstore_init(s);
}
static int stored(void)                         /* after power-up: which block, -1 none, -2 damaged */
{
    abstore_t s; uint8_t b[LEN];
    if (start(&s)) return -1;
    abstore_load(&s, b);
    for (int i = 1; i < LEN; i++) if (b[i] != b[0]) return -2;
    return b[0];
}
static int put(abstore_t *s, int k) { uint8_t b[LEN]; memset(b, k, LEN); return abstore_save_checked(s, b); }

int main(void)
{
    abstore_t s;
    int lied = 0, lost = 0, stuck = 0, failed = 0;

    memset(mem, 0xFF, sizeof mem);
    CHECK(start(&s) == 1 && put(&s, 1) == 0 && stored() == 1);
    for (how = 0; how < 3; how++) for (int at = 0; at < 5; at++) for (int before = 0; before < 4; before++) {
        memset(mem, 0xFF, sizeof mem); (void)start(&s);
        for (int k = 1; k <= before; k++) lied += put(&s, k) != 0;
        fail_at = writes + at;
        int r = put(&s, 50);
        abstore_t now = s;                      /* stored() does not touch s, but resets the fault */
        int got = stored();
        failed += r != 0;
        lied += (r == 0) != (got == 50);
        lost += r != 0 && got != (before ? before : -1);
        uint8_t b[LEN] = { 0 };
        if (r && before) { abstore_load(&now, b); lost += b[0] != before; }
        stuck += put(&now, 60) != 0 || stored() != 60;
    }
    CHECK_AS(!lied, "只有真的存進去才回報成功");
    CHECK_AS(failed > 30, "真的有製造出寫入失敗");
    CHECK_AS(!lost, "存失敗時，舊的那份還在");
    CHECK_AS(!stuck, "失敗之後再存一次就好");

    /* the part is write-protected: every save fails, the old block survives all of them */
    memset(mem, 0xFF, sizeof mem); (void)start(&s); (void)put(&s, 1); (void)put(&s, 2);
    how = 0; fail_all = 1;
    int said_ok = 0;
    for (int i = 0; i < 600; i++) said_ok += put(&s, 1 + i % 2) == 0;
    CHECK_AS(!said_ok && stored() == 2, "一直寫不進去：每次都回報失敗，舊的還在");
    fail_all = 0;
    CHECK_AS(put(&s, 9) == 0 && stored() == 9, "修好之後再存，重開後是新的那份");
    return 0;
}
