/* 只在電腦上跑。寫、刪、重開，和最簡單的對照組逐筆比對。 */
#include "norlog_model.h"

static model_t m;
static nor_sim_t f;

static void basic(uint16_t len, uint16_t at)
{
    model_cfg.rec_len = len; model_cfg.seq_at = at;
    printf("紀錄 %u 位元組，序號在第 %u\n", len, at);
    /* 一直寫、一直刪，繞很多圈 */
    model_start(&m, &f, 5, 1);
    int bad = 0, boots = 0, slots = m.ns.slots;
    for (int i = 0; i < 5000; i++) {
        if (model_append(&m) != NORLOG_OK) bad++;
        if (m.next > 40) { uint32_t q = m.next - 40; if (norlog_delete(&m.ns, q, q)) bad++; model_gone(&m, q); }
        if (i % 97 == 0) { boots++; if (model_boot(&m, &f) || model_diff(&m)) bad++; }
    }
    CHECK_AS(bad == 0 && model_diff(&m) == 0, "寫 5000 筆、留最近 40 筆、中途重開 %d 次", boots);
    uint32_t lo = ~0u, hi = 0;
    for (int i = 0; i < 5; i++) { if (f.erases[i] < lo) lo = f.erases[i]; if (f.erases[i] > hi) hi = f.erases[i]; }
    CHECK_AS(lo > 0 && hi <= lo * 2, "抹除次數平均分散");
    CHECK(f.misuse == 0);

    /* 全部刪光再重開，seq 仍然接續 */
    CHECK(norlog_delete(&m.ns, 1, m.next) == 0);
    for (uint32_t q = 1; q < m.next; q++) model_gone(&m, q);
    CHECK(model_diff(&m) == 0);
    CHECK(model_boot(&m, &f) == 0 && model_diff(&m) == 0);
    CHECK(norlog_room(&m.ns) > 0);
    for (int i = 0; i < 500; i++) { bad += model_append(&m) != 0; uint32_t q = m.next - 1; bad += norlog_delete(&m.ns, q, q); model_gone(&m, q); bad += model_boot(&m, &f) || model_diff(&m); }
    CHECK_AS(bad == 0, "每寫一筆就刪掉並重開，500 次");
    CHECK(f.misuse == 0);
    nor_sim_free(&f);

    /* 寫滿：拒收，不覆蓋 */
    model_start(&m, &f, 5, 2);
    int rc = 0, n = 0;
    while (n < 1000 && (rc = model_append(&m)) == NORLOG_OK) n++;
    CHECK(rc == NORLOG_FULL);
    CHECK_AS(n >= 3 * slots, "5 個 sector 至少放得下 3 個 sector 的量");
    CHECK(norlog_room(&m.ns) == 0);
    CHECK(model_append(&m) == NORLOG_FULL && model_diff(&m) == 0);

    nor_sim_free(&f);

    /* flash 回報失敗：這一筆等於沒發生過，之後照樣能寫 */
    model_start(&m, &f, 5, 3);
    int kept = 1, again = 1;
    for (int k = 1; k <= 60; k++) {
        f.fail = f.ops + 1 + k % 3;
        for (int i = 0; i < 3; i++) (void)model_append(&m);
        f.fail = 0;
        kept &= model_diff(&m) == 0;
        if (m.next > 40) { (void)norlog_delete(&m.ns, 1, m.next - 40); for (uint32_t q = 1; q <= m.next - 40; q++) model_gone(&m, q); }
        again &= model_append(&m) == NORLOG_OK;
        kept &= model_boot(&m, &f) == 0 && model_diff(&m) == 0;
    }
    CHECK_AS(kept, "寫入失敗後，已存的資料都還在，失敗的那一筆沒有出現");
    CHECK_AS(again, "寫入失敗後還能繼續寫");
    CHECK(f.misuse == 0);
    nor_sim_free(&f);
}

int main(void)
{
    static const uint16_t kind[][2] = { { 4, 0 }, { 17, 13 }, { 160, 4 }, { 162, 0 }, { 163, 1 }, { 248, 244 } };   /* 162 是一個 sector 放得下 24 筆的最大長度 */
    for (unsigned i = 0; i < sizeof kind / sizeof kind[0]; i++) basic(kind[i][0], kind[i][1]);

    /* 不能用的設定要拒絕 */
    static const norlog_cfg_t wrong[] = { { 1, 3, 0 }, { 1, 16, 13 }, { 1, 249, 0 }, { 0, 16, 0 }, { 0xFFFFFFFFu, 16, 0 } };
    norlog_t s;
    norlog_sector_t tab[4];
    nor_sim_init(&f, 4 * NORLOG_SECTOR, 1);
    for (unsigned i = 0; i < 5; i++) CHECK_AS(norlog_init(&s, &f.nor, &wrong[i], 0, 4, tab) == NORLOG_IO, "不能用的設定 %u", i);
    CHECK(norlog_init(&s, &f.nor, &model_cfg, 0, 3, tab) == NORLOG_IO && f.ops == 0);
    /* 換了 magic 就不會把舊格式的資料當成自己的 */
    norlog_cfg_t v1 = { 11, 16, 0 }, v2 = { 12, 16, 0 };
    uint8_t rec[16] = { 1 };
    CHECK(norlog_init(&s, &f.nor, &v1, 0, 4, tab) == 0 && norlog_append(&s, rec, 5) == 0);
    CHECK(norlog_init(&s, &f.nor, &v2, 0, 4, tab) == 0 && s.live == 0 && s.next_seq == 1);
    nor_sim_free(&f);
    return 0;
}
