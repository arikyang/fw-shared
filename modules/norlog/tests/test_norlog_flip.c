/* 只在電腦上跑。已經收下的一筆壞了幾個位元：要說得出來、讓出空間，不影響別筆。只是那一次讀錯的，不能丟。 */
#include "norlog_model.h"

static model_t m;
static nor_sim_t f;
static int (*good_rd)(void *, uint32_t, void *, size_t);
static long noisy;              /* 第幾次讀取錯一個位元，之後又好了 */
static int noisy_rd(void *c, uint32_t off, void *b, size_t n)
{
    int rc = good_rd(c, off, b, n);
    if (noisy && !--noisy && n) ((uint8_t *)b)[n / 2] ^= 4;
    return rc;
}
static void all(void) { for (unsigned i = 0; i < m.sectors; i++) CHECK_AS(norlog_scrub(&m.ns) == 0, "檢查第 %u 個 sector", i); }

int main(void)
{
    static const uint32_t at[] = {0, 2, 4, 8 + 4, 8 + 20};       /* 格子裡的位置：crc、標記、cursor、序號、內容 */
    for (unsigned k = 0; k < 5; k++) {
        if (at[k] == 2) continue;                                /* 標記不在 crc 裡，1 變 0 就是刪掉，擋不住 */
        model_start(&m, &f, 5, k + 1);
        for (int i = 0; i < 40; i++) (void)model_append(&m);
        uint32_t q = 5, off = NORLOG_HDR + (q - 1) * (8 + MODEL_LEN) + at[k];
        f.mem[off] ^= 0x10;
        all(); all();
        CHECK_AS(norlog_lost(&m.ns) == 1, "壞在位置 %u：說得出壞了一筆，不重複算", (unsigned)at[k]);
        model_gone(&m, q);
        CHECK_AS(model_diff(&m) == 0, "壞在位置 %u：其他的都還在", (unsigned)at[k]);
        CHECK_AS(model_boot(&m, &f) == 0 && model_diff(&m) == 0, "壞在位置 %u：重開後一樣", (unsigned)at[k]);
        for (uint32_t i = 1; i < m.next - 1; i++) model_gone(&m, i);
        CHECK_AS(norlog_delete(&m.ns, 1, m.next - 2) == 0 && model_diff(&m) == 0, "壞在位置 %u：刪得掉", (unsigned)at[k]);
        int ok = 1;
        for (int i = 0; i < 300; i++) { ok &= model_append(&m) == NORLOG_OK; if (i % 10 == 9) for (uint32_t d = m.next - 11; d < m.next - 1; d++) { ok &= !norlog_delete(&m.ns, d, d); model_gone(&m, d); } }
        CHECK_AS(ok && model_diff(&m) == 0 && f.misuse == 0, "壞在位置 %u：那個 sector 還能再用", (unsigned)at[k]);
        nor_sim_free(&f);
    }
    /* 讀的時候偶爾錯一次 */
    int kept = 1; long reads;
    model_start(&m, &f, 5, 9); good_rd = f.nor.read; f.nor.read = noisy_rd;
    for (int i = 0; i < 40; i++) (void)model_append(&m);
    reads = f.reads; for (unsigned i = 0; i < 5; i++) (void)norlog_scrub(&m.ns);
    reads = f.reads - reads;
    for (long n = 1; n <= reads; n++) {
        noisy = n; for (unsigned i = 0; i < 5; i++) (void)norlog_scrub(&m.ns);
        noisy = 0; kept &= norlog_lost(&m.ns) == 0 && model_diff(&m) == 0;
    }
    CHECK_AS(kept && reads >= 40, "只是那一次讀錯：不丟");
    f.fail_read = f.reads + 1;
    CHECK_AS(norlog_scrub(&m.ns) == NORLOG_IO && norlog_lost(&m.ns) == 0 && model_diff(&m) == 0, "讀不到：說失敗，不當成壞掉");
    nor_sim_free(&f);
    return 0;
}
