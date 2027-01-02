/* 只在電腦上跑。32 MB：每秒一筆要存得下 50 小時，記憶體不到 8 KB，開機、補送、刪除各要讀多少。 */
#include "../../norlog/tests/norlog_model.h"
#include "norvol.h"

#define N    60u
#define PER  130u
#define OPEN 3u
static nor_sim_t f;
static norvol_t v;
static norvol_sum_t sum[N];
static norlog_t rds[OPEN - 1];
static norlog_sector_t tab[NORVOL_TABS(N, PER, OPEN)];
static uint8_t rec[NORLOG_REC_MAX], want[NORLOG_REC_MAX];
static int boot(void)
{
    norvol_mem_t m = { .n = N, .per = PER, .open = OPEN, .sum = sum, .rd = rds, .tab = tab };
    return norvol_init(&v, &f.nor, &model_cfg, 0, &m);
}
static uint32_t fill(uint32_t from, uint32_t n) { uint32_t q = from; for (; q < from + n; q++) { model_rec(q, rec); if (norvol_append(&v, rec, q)) break; } return q - from; }

int main(void)
{
    model_cfg.rec_len = 158;
    nor_sim_init(&f, (NORVOL_DIR(N) + N * PER) * NORLOG_SECTOR, 9);
    size_t ram = sizeof v + sizeof sum + sizeof rds + sizeof tab;
    CHECK_AS(ram <= 8192, "記憶體不到 8 KB");
    printf("記憶體 %zu 位元組，flash %u 個 sector\n", ram, NORVOL_DIR(N) + N * PER);
    CHECK_AS(boot() == 0 && f.ops < 300, "空白 flash 開機，不抹除全部");
    uint32_t all = fill(1, 400000);
    CHECK_AS(all >= 50 * 3600 && norvol_live(&v) == all && norvol_room(&v) == 0, "存得下 50 小時");
    printf("存了 %u 筆，%.1f 小時\n", all, all / 3600.0);
    uint64_t b0 = f.read_bytes; long r0 = f.reads;
    CHECK_AS(boot() == 0 && norvol_live(&v) == all && v.log.next_seq == all + 1, "存滿時重開，一筆不少");
    CHECK_AS(f.read_bytes - b0 <= 2u * PER * NORLOG_SECTOR, "存滿時開機，只讀不到兩卷的量");
    printf("存滿時開機：讀 %ld 次、%llu KB\n", f.reads - r0, (unsigned long long)(f.read_bytes - b0) / 1024);

    /* 補送：一邊找最舊的、往前找要送的，一邊刪掉 300 筆以前的，一邊收新的 */
    b0 = f.read_bytes; r0 = f.reads; uint32_t o0 = v.opens; uint64_t worst = 0; long calls = 0;
    int ok = 1; uint32_t next = all + 1, sent = 0;
    for (uint32_t q = 1; q < next; q++, sent++) {
        uint64_t b1 = f.read_bytes;
        ok &= norvol_find(&v, 1, NULL) == (q > 300 ? q - 300 : 1);
        model_rec(q, want);
        ok &= norvol_find(&v, q, rec) == q && !memcmp(rec, want, MODEL_LEN);
        if (q > 300) ok &= norvol_delete(&v, q - 300, q - 300) == 0;
        if (q > 2000 && q % 50 == 0) ok &= fill(next, 1) == 1 && ++next;
        if (f.read_bytes - b1 > worst) worst = f.read_bytes - b1;
        calls++;
    }
    CHECK_AS(ok, "補送全部，順序與內容正確");
    CHECK_AS((f.read_bytes - b0) / sent <= 3 * NORLOG_SECTOR, "補送一筆平均讀不超過 12 KB");
    CHECK_AS(v.opens - o0 <= N + 5, "補送時每一卷只開一次");
    CHECK_AS(worst <= 1.2 * PER * NORLOG_SECTOR, "補送一筆最多只打開一卷");
    printf("補送 %u 筆：平均讀 %llu 位元組，最多一次 %llu KB，開了 %u 次\n", sent, (unsigned long long)(f.read_bytes - b0) / sent, (unsigned long long)worst / 1024, v.opens - o0);
    CHECK(norvol_delete(&v, 1, next) == 0 && norvol_live(&v) == 0);
    b0 = f.read_bytes;
    CHECK_AS(boot() == 0 && norvol_find(&v, 1, NULL) == 0 && norvol_live(&v) == 0 && f.read_bytes - b0 <= 2u * PER * NORLOG_SECTOR, "送完後開機，不用打開其他卷");
    CHECK(f.misuse == 0);
    nor_sim_free(&f);
    return 0;
}
