/* 只在電腦上跑。寫入或抹除的任何一步開始壞掉：永久壞的要避開它繼續存，也可以同時斷電；整顆只壞一下的要恢復。好的晶片不多抹。 */
#include "norlog_model.h"

static model_t m;
static nor_sim_t f;
static int (*good_wr)(void *, uint32_t, const void *, size_t), (*good_er)(void *, uint32_t);
static uint32_t dead;           /* 壞掉的 sector */
static long ops, die, heal, erases;     /* 第 die 次操作時壞掉。heal 是 0：那個 sector 永久壞；不然是整顆晶片連續失敗 heal 次就好了 */
static int half;                /* 壞掉的那一次寫了一半 */

static int fails(uint32_t off)
{
    if (++ops == die && !heal) dead = off / NORLOG_SECTOR;
    return heal ? ops >= die && ops < die + heal : off / NORLOG_SECTOR == dead;
}
static int bad_wr(void *c, uint32_t off, const void *b, size_t n)
{
    if (!fails(off)) return good_wr(c, off, b, n);
    if (half && ops == die) (void)good_wr(c, off, b, n / 2);
    return -1;
}
static int bad_er(void *c, uint32_t off) { erases++; return fails(off) ? -1 : good_er(c, off); }
static void hook(void) { good_wr = f.nor.write; good_er = f.nor.erase; f.nor.write = bad_wr; f.nor.erase = bad_er; ops = erases = 0; dead = UINT32_MAX; }

static int missing(void)
{
    uint8_t got[NORLOG_REC_MAX], want[NORLOG_REC_MAX];
    for (uint32_t q = 1; q < m.next; q++) if (m.keep[q]) {
        model_rec(q, want);
        if (norlog_find(&m.ns, q, got) != q || memcmp(got, want, MODEL_LEN)) return 1;
    }
    return m.ns.next_seq != m.next || m.ns.cursor != m.src;
}
static int del(uint32_t from, uint32_t to) { for (int k = 0; k < 10; k++) if (!norlog_delete(&m.ns, from, to)) return 0; return 1; }

/* 每 16 筆留 1 筆（逼它搬移），舊的都刪。cut：壞掉之後就斷電重開 */
static int once(long at, long good_after, int part, int cut)
{
    int bad = 0;
    nor_sim_init(&f, 7 * NORLOG_SECTOR, (uint64_t)at + 1); hook();
    die = at; heal = good_after; half = part;
    memset(&m, 0, sizeof m); m.sectors = 7; m.next = 1;
    if (model_boot(&m, &f)) bad = 1;
    for (int i = 0; i < 600 && !bad; i++) {
        long was = ops;
        int rc = NORLOG_IO;
        for (int k = 0; k < 20 && rc != NORLOG_OK; k++) {
            rc = model_append(&m);
            if (cut && was < die && ops >= die) {               /* 壞掉的當下斷電：這一筆可能存進去了，也可能沒有 */
                was = ops;
                if (model_boot(&m, &f)) { bad = 2; break; }
                if (rc != NORLOG_OK && m.ns.next_seq == m.next + 1) { model_added(&m); rc = NORLOG_OK; }
                if (missing()) { bad = 3; break; }
            }
        }
        if (!bad && rc == NORLOG_FULL) {                        /* 剛好壞在搬移用的那個（norlog.h 寫的限制）：舊的都確認後就要好 */
            if (del(1, m.next - 41)) bad = 5;
            for (uint32_t q = 1; q + 40 < m.next; q++) model_gone(&m, q);
            rc = model_append(&m);
        }
        if (!bad && rc != NORLOG_OK) bad = 4;
        if (i >= 40 && !(i % 5)) for (uint32_t q = m.next - 41; q + 35 < m.next; q++) if (q % 16) { if (del(q, q)) bad = 5; model_gone(&m, q); }
        if (m.next > 160 && del(1, m.next - 160)) bad = 5;
        if (m.next > 160) for (uint32_t q = 1; q <= m.next - 160; q++) model_gone(&m, q);
        if (i % 50 == 49 && missing()) bad = 6;
    }
    if (!bad && (model_boot(&m, &f) || missing())) bad = 7;
    if (!bad && f.misuse) bad = 8;
    nor_sim_free(&f);
    return bad;
}

int main(void)
{
    static const char *how[] = {"之後照常", "寫了一半", "同時斷電", "寫了一半又斷電"};
    for (int h = 0; h < 4; h++) {
        int n = 0, why = 0; long first = 0;
        for (long k = 1; k <= 900; k++) { int r = once(k, 0, h & 1, h >> 1); if (r && !n++) { first = k; why = r; } }
        CHECK_AS(!n, "一個 sector 從任何一步起永久壞掉，%s：繼續存，資料都在", how[h]);
        if (n) printf("失敗 %d 次，第一次是第 %ld 步，原因 %d\n", n, first, why);
    }
    int n = 0, why = 0; long first = 0, len = 0;
    for (long k = 1; k <= 900; k += 7) for (long g = 1; g <= 10; g++) { int r = once(k, g, 0, 0); if (r && !n++) { first = k; len = g; why = r; } }
    CHECK_AS(!n, "整顆晶片連續失敗 1～10 次就好了：照常存");
    if (n) printf("失敗 %d 次，第一次是第 %ld 步起 %ld 次，原因 %d\n", n, first, len, why);

    model_start(&m, &f, 5, 1); hook(); die = heal = 0;
    int ok = 1;
    for (int i = 0; i < 5000; i++) { ok &= model_append(&m) == NORLOG_OK; if (i % 10 == 9) { uint32_t to = m.next - 1; ok &= !norlog_delete(&m.ns, 1, to); for (uint32_t q = to > 60 ? to - 60 : 1; q <= to; q++) model_gone(&m, q); } }
    CHECK_AS(ok && erases <= 5000 / m.ns.slots + 5, "好的晶片：每抹一次用滿一個 sector");
    if (erases > 5000 / m.ns.slots + 5) printf("抹了 %ld 次\n", erases);
    nor_sim_free(&f);
    return 0;
}
