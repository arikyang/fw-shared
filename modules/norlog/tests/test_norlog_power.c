/* 只在電腦上跑。同一段操作，在每一次 flash 寫入或抹除途中各斷電一次；另外隨機操作、隨機斷電，包括開機途中再斷電。 */
#include "norlog_model.h"

static model_t m, keep;
static nor_sim_t f;

/* 開機可能又斷電，最多重試到成功 */
static void boot_until_up(int again)
{
    for (int k = 0; k < 6; k++) {
        f.cut = again && k < 5 ? f.ops + 1 + nor_sim_rand(&f) % 3 : 0;
        volatile int rc = 0;
        if (!NOR_CUT(&f, rc = model_boot(&m, &f))) { f.cut = 0; if (rc) m.next = 0; return; }
    }
}

/* 斷電當下那一步可能做完也可能沒做完，兩種都對，其他都不對 */
static void settle(int kind, uint32_t a, uint32_t b)
{
    if (kind == 0 && m.ns.next_seq == m.next + 1) model_added(&m);
    if (kind == 1) for (uint32_t q = a; q <= b && q < m.next; q++) if (m.keep[q] && norlog_find(&m.ns, q, NULL) != q) model_gone(&m, q);
}

static int step(int kind, uint32_t a, uint32_t b, int again)
{
    volatile int rc = 0;
    if (!NOR_CUT(&f, rc = kind == 0 ? model_append(&m) : norlog_delete(&m.ns, a, b))) {
        if (kind == 1) for (uint32_t q = a; q <= b && q < m.next; q++) model_gone(&m, q);
        return rc < 0 ? 100 : 0;
    }
    f.cut = 0;
    boot_until_up(again);
    settle(kind, a, b);
    return model_diff(&m);
}

/* 固定的操作：寫到需要搬移，每個 sector 留幾筆 */
static int script(long cut)
{
    int bad = 0;
    nor_sim_init(&f, 5 * NORLOG_SECTOR, (uint64_t)cut + 5);
    memset(&m, 0, sizeof m); m.sectors = 5; m.next = 1;
    (void)model_boot(&m, &f);
    f.cut = cut;
    for (int i = 0; i < 200 && !bad; i++) {
        bad = step(0, 0, 0, 0);
        if (!bad && i % 8 == 7 && m.next > 9) bad = step(1, m.next - 8, m.next - 2, 0);   /* 每 8 筆留 1 筆 */
    }
    if (!bad) bad = model_boot(&m, &f) || model_diff(&m) || f.misuse;
    long ops = f.ops;
    nor_sim_free(&f);
    if (cut == 0) keep.live = (uint32_t)ops;
    return bad;
}

int main(void)
{
    CHECK_AS(script(0) == 0, "固定操作，不斷電");
    long total = keep.live, fails = 0, first = 0;
    for (long c = 1; c <= total; c++) if (script(c)) { fails++; if (!first) first = c; }
    CHECK_AS(total > 250 && fails == 0, "固定操作，每一次寫入或抹除途中各斷電一次");
    if (fails) printf("斷電點共 %ld 個，失敗 %ld 個，第一個是 %ld\n", total, fails, first);

    for (uint32_t seed = 1; seed <= 40; seed++) {
        uint16_t sectors = (uint16_t)(4 + seed % 4);
        int bad = 0, at = 0, cuts = 0;
        model_start(&m, &f, sectors, seed);
        for (int i = 0; i < 1500 && !bad; i++) {
            uint32_t p = nor_sim_rand(&f) % 100;
            if (nor_sim_rand(&f) % 12 == 0) { f.cut = f.ops + 1 + nor_sim_rand(&f) % 30; cuts++; }
            if (p < 70) bad = step(0, 0, 0, 1);
            else {
                uint32_t a = 1 + nor_sim_rand(&f) % m.next, b = a + nor_sim_rand(&f) % (p < 90 ? 6 : 60);
                if (p >= 97) a = 1;
                bad = step(1, a, b, 1);
            }
            if (!bad && i % 50 == 0) bad = model_diff(&m);
            at = i;
        }
        f.cut = 0;
        if (!bad) bad = model_boot(&m, &f) || model_diff(&m);
        CHECK_AS(bad == 0 && f.misuse == 0, "seed %u 隨機操作與斷電", seed);
        if (bad || f.misuse) printf("第 %d 步，第 %d 種不同，誤用 %u 次\n", at, bad, f.misuse);
        nor_sim_free(&f);
    }

    return 0;
}
