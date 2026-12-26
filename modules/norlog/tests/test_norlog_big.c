/* 只在電腦上跑。大容量（8 MB）時，開機、找、刪、寫各要花多少讀取與抹除。 */
#include "norlog_model.h"

static nor_sim_t f;

int main(void)
{
    model_cfg.rec_len = 160;
    static norlog_sector_t tab[2000];
    norlog_t s;
    nor_sim_init(&f, 2000 * NORLOG_SECTOR, 9);
    CHECK(norlog_init(&s, &f.nor, &model_cfg, 0, 2000, tab) == 0);
    CHECK_AS(f.ops <= 3, "空白 flash 開機不抹除全部");
    uint8_t rec[NORLOG_REC_MAX];
    int ok = 1;
    for (uint32_t q = 1; q <= 40000; q++) { model_rec(q, rec); ok &= norlog_append(&s, rec, q) == 0; }
    CHECK(ok && s.live == 40000);
    uint64_t b0 = f.read_bytes;
    ok = 1;
    for (uint32_t q = 100; q < 40000; q += 399) ok &= norlog_find(&s, q, rec) == q && bytes_get_le(rec + model_cfg.seq_at, 4) == q;
    CHECK(ok);
    CHECK_AS((f.read_bytes - b0) / 100 <= 2 * NORLOG_SECTOR, "找一筆平均讀不超過 8 KB");
    b0 = f.read_bytes;
    for (uint32_t q = 1; q <= 100; q++) ok &= norlog_delete(&s, q * 300, q * 300) == 0;
    CHECK(ok && s.live == 39900);
    CHECK_AS((f.read_bytes - b0) / 100 <= 2 * NORLOG_SECTOR, "刪一筆平均讀不超過 8 KB");
    b0 = f.read_bytes;
    for (uint32_t q = 40001; q <= 40240; q++) { model_rec(q, rec); ok &= norlog_append(&s, rec, q) == 0; }
    CHECK(ok);
    CHECK_AS((f.read_bytes - b0) / 240 <= 2 * NORLOG_SECTOR, "寫一筆平均讀不超過 8 KB");
    CHECK(f.misuse == 0);
    nor_sim_free(&f);
    return 0;
}
