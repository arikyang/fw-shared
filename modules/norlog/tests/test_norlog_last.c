/* 只在電腦上跑。最新的一筆，刪掉、搬移、重開之後都還讀得到。 */
#include "norlog_model.h"

static model_t m;
static nor_sim_t f;
static int right(void)
{
    uint8_t got[NORLOG_REC_MAX] = {0}, want[NORLOG_REC_MAX];
    if (m.next == 1) return norlog_last(&m.ns, got) == 0;
    model_rec(m.next - 1, want);
    return norlog_last(&m.ns, got) == m.next - 1 && !memcmp(got, want, MODEL_LEN);
}

static int no_rd(void *c, uint32_t off, void *b, size_t n) { (void)c; (void)off; (void)b; (void)n; return -1; }

int main(void)
{
    int ok = 1, dead = 1, boot = 1;
    model_start(&m, &f, 5, 3);
    CHECK_AS(right(), "空的：沒有");
    for (int i = 0; i < 400; i++) {
        ok &= model_append(&m) == NORLOG_OK && right();
        uint32_t keep = i % 3 ? 0 : 30, to = m.next - 1 > keep ? m.next - 1 - keep : 0;
        if (i % 7 == 6 && to) { ok &= !norlog_delete(&m.ns, 1, to); for (uint32_t q = 1; q <= to; q++) model_gone(&m, q); dead &= right(); }
        if (i % 11 == 10) boot &= model_boot(&m, &f) == 0 && right();
    }
    CHECK_AS(ok, "每次存完都讀得到"); CHECK_AS(dead, "刪掉以後也讀得到"); CHECK_AS(boot, "重開後也讀得到");
    CHECK(model_diff(&m) == 0 && f.misuse == 0);
    f.nor.read = no_rd;
    uint8_t b[NORLOG_REC_MAX];
    CHECK_AS(norlog_last(&m.ns, b) == 0, "讀不到：說沒有");
    nor_sim_free(&f);
    return 0;
}
