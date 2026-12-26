/* 只在電腦上跑。flash 回報失敗（不是斷電）時，之後回報成功的資料，重開後都要在。 */
#include "norlog_model.h"

static model_t m;
static nor_sim_t f;

/* 刪除失敗時上層會再收到確認，所以會再刪一次 */
static void drop(uint32_t q)
{
    for (int k = 0; k < 10; k++) if (norlog_delete(&m.ns, q, q) == 0) { model_gone(&m, q); return; }
}

/* 第 at 次操作失敗（共 burst 次連續失敗），然後繼續用、重開。回傳 0 正確 */
static int once(long at, int torn, int burst, long *total)
{
    nor_sim_init(&f, 5 * NORLOG_SECTOR, (uint64_t)at + 77);
    memset(&m, 0, sizeof m); m.sectors = 5; m.next = 1;
    int bad = model_boot(&m, &f), left = burst;
    f.torn = torn; f.fail = at;
    for (int i = 0; i < 200 && !bad; i++) {
        if (at && f.ops >= f.fail && left > 1) { left--; f.fail = f.ops + 1; }
        int rc = model_append(&m);
        if (rc != NORLOG_OK && f.ops < f.fail) bad = 10;            /* 沒有失敗就不能拒收，這裡從來沒有寫滿 */
        if (i % 8 == 7 && m.next > 8) for (uint32_t q = m.next - 8; q + 1 < m.next; q++) drop(q);     /* 每 8 筆留 1 筆 */
        /* 失敗過之後，存幾筆就重開看看 */
        if (at && f.ops > f.fail && i % 7 == 0) bad = model_diff(&m) || model_boot(&m, &f) || model_diff(&m);
    }
    f.fail = 0;
    for (int i = 0; i < 3 && !bad; i++) if (model_append(&m) != NORLOG_OK) bad = 11;
    if (!bad) bad = model_diff(&m);
    if (!bad) bad = model_boot(&m, &f) || model_diff(&m) || f.misuse;
    if (total) *total = f.ops;
    nor_sim_free(&f);
    return bad;
}

int main(void)
{
    long total = 0;
    CHECK_AS(once(0, 0, 0, &total) == 0 && total > 250, "不失敗時正常，有搬移");
    static const struct { int torn, burst; const char *name; } mode[] = {
        { 0, 1, "沒寫進去" }, { 1, 1, "寫了一部分" }, { 0, 4, "連續 4 次沒寫進去" }, { 1, 4, "連續 4 次寫了一部分" } };
    for (unsigned k = 0; k < 4; k++) {
        int fails = 0, first = 0, why = 0;
        for (long at = 1; at <= total; at++) { int r = once(at, mode[k].torn, mode[k].burst, NULL); if (r) { fails++; if (!first) { first = (int)at; why = r; } } }
        CHECK_AS(fails == 0, "每一次寫入或抹除各失敗一次：%s", mode[k].name);
        if (fails) printf("失敗 %d 個，第一個是第 %d 次操作，原因 %d\n", fails, first, why);
    }

    /* 開機時讀不到，不能當成沒有資料 */
    model_start(&m, &f, 5, 5);
    for (int i = 0; i < 60; i++) (void)model_append(&m);
    long r0 = f.reads;
    CHECK(model_boot(&m, &f) == 0);
    long n = f.reads - r0;
    int honest = 1;
    for (long at = 1; at <= n; at++) {
        f.fail_read = f.reads + at;
        if (model_boot(&m, &f) == 0) honest &= model_diff(&m) == 0;
    }
    f.fail_read = 0;
    CHECK_AS(honest, "開機途中任何一次讀取失敗：回報失敗，或內容正確");
    CHECK(model_boot(&m, &f) == 0 && model_diff(&m) == 0 && f.misuse == 0);
    nor_sim_free(&f);
    return 0;
}
