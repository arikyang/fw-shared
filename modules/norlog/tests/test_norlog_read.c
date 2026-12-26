/* 只在電腦上跑。執行途中讀取失敗：回報成功的資料重開後都要在，刪除沒做完要回報失敗。 */
#include "norlog_model.h"

static model_t m;
static nor_sim_t f;

/* 比對和重開不算在讀取次數裡，也不會失敗 */
static int look(int boot)
{
    long r = f.reads, at = f.fail_read;
    f.fail_read = 0;
    int bad = (boot && model_boot(&m, &f)) || model_diff(&m);
    f.reads = r; f.fail_read = at;
    return bad;
}

/* 從第 at 次讀取起連續失敗 burst 次。回傳 0 正確 */
static int once(long at, int burst, long *total)
{
    int left = burst, seen = 0;
    nor_sim_init(&f, 5 * NORLOG_SECTOR, 7);
    memset(&m, 0, sizeof m); m.sectors = 5; m.next = 1;
    int bad = model_boot(&m, &f);
    f.reads = 0; f.fail_read = at;
    for (int i = 0; i < 160 && !bad; i++) {
        for (int del = 0; del < 2 && !bad; del++) {
            uint32_t a = m.next - 8, b = m.next - 2;
            long before = f.reads;
            if (del && (i % 8 != 7 || m.next <= 8)) break;
            int rc = del ? norlog_delete(&m.ns, a, b) : model_append(&m);
            int hit = at && before < f.fail_read && f.reads >= f.fail_read;
            if (rc != NORLOG_OK && !hit) bad = 10;                  /* 沒有失敗就不能拒收，這裡從來沒有寫滿 */
            if (hit) { seen = 1; if (--left > 0) f.fail_read = f.reads + 1; }
            if (!del || bad) continue;
            for (int k = 0; k < 10 && rc != NORLOG_OK; k++) {       /* 上層會再收到確認，所以會再刪一次 */
                rc = norlog_delete(&m.ns, a, b);
                if (f.reads >= f.fail_read && --left > 0) f.fail_read = f.reads + 1;
            }
            if (rc != NORLOG_OK) bad = 11;
            for (uint32_t q = a; q <= b; q++) model_gone(&m, q);
            if (!bad && seen) bad = look(0);
        }
        if (!bad && seen && i % 5 == 0) bad = look(1);
    }
    if (!bad) bad = look(0) || look(1) || f.misuse;
    if (total) *total = f.reads;
    nor_sim_free(&f);
    return bad;
}

int main(void)
{
    long total = 0;
    CHECK_AS(once(0, 0, &total) == 0 && total > 160, "不失敗時正常");
    for (int burst = 1; burst <= 3; burst += 2) {
        long fails = 0, first = 0;
        int why = 0;
        for (long at = 1; at <= total; at++) {
            int r = once(at, burst, NULL);
            if (r) { fails++; if (!first) { first = at; why = r; } }
        }
        CHECK_AS(fails == 0, "每一次讀取各失敗一次，連續 %d 次", burst);
        if (fails) printf("共 %ld 個，失敗 %ld 個，第一個是第 %ld 次讀取，原因 %d\n", total, fails, first, why);
    }
    return 0;
}
