/* 寫到一半斷電，剩下的還是 0xFF，而 16 位元的檢查碼剛好也對（約 65,536 次有 1 次）：不能當成一筆好的資料。
 * 在整夜的亂數斷電模擬裡真的遇到過：多出一筆內容壞掉的紀錄，對方永遠不收，那個序號就一直缺著。 */
#include "crc16.h"
#include "norlog_model.h"

static nor_sim_t f;
static norlog_t ns;
static norlog_sector_t tab[6];
static int (*good_wr)(void *, uint32_t, const void *, size_t);
static int (*good_er)(void *, uint32_t);
static long left;               /* 再寫幾次之後斷電 */
static size_t part;             /* 斷電那一次只寫進去幾個位元組 */
static int off;
static int cut_wr(void *c, uint32_t at, const void *b, size_t n)
{
    if (off) return -1;
    if (left && !--left) { off = 1; (void)good_wr(c, at, b, part < n ? part : n); return -1; }
    return good_wr(c, at, b, n);
}
static int cut_er(void *c, uint32_t at) { return off ? -1 : good_er(c, at); }
static int boot(void) { off = 0; left = 0; memset(&ns, 0xA5, sizeof ns); return norlog_init(&ns, &f.nor, &model_cfg, 0, 6, tab); }
static uint16_t crc(const uint8_t *b, size_t n) { return crc16_calc(&CRC16_CCITT_FALSE, b, n); }

/* 已經有 have 筆，下一筆只寫進去 k 個位元組，內容挑到檢查碼剛好一樣 */
static void slot(unsigned have, size_t k)
{
    uint8_t r[NORLOG_REC_MAX], all[8 + NORLOG_REC_MAX], got[NORLOG_REC_MAX];
    size_t n = 8 + MODEL_LEN;
    uint32_t try = 0;
    nor_sim_init(&f, 6 * NORLOG_SECTOR, have + k); good_wr = f.nor.write; good_er = f.nor.erase; f.nor.write = cut_wr; f.nor.erase = cut_er;
    int ok = boot() == 0;
    for (uint32_t q = 1; q <= have; q++) { model_rec(q, r); ok &= norlog_append(&ns, r, q) == 0; }
    for (;; try++) {
        model_rec(have + 1, r); bytes_put_le(r + MODEL_LEN - 4, try, 4);
        bytes_put_le(all + 4, have + 1, 4); memcpy(all + 8, r, MODEL_LEN);
        uint16_t whole = crc(all + 4, n - 4);
        memset(all + k, 0xff, n - k);
        if (whole == crc(all + 4, n - 4)) break;
    }
    left = 1; part = k;
    ok &= norlog_append(&ns, r, have + 1) != 0 && off;
    CHECK_AS(ok && boot() == 0, "寫到 %u 個位元組時斷電，重開", (unsigned)k);
    CHECK_AS(ns.next_seq == have + 1 && ns.cursor == have && ns.live == have, "寫到 %u 個位元組：那一筆不算數", (unsigned)k);
    model_rec(have + 1, r);
    CHECK_AS(norlog_append(&ns, r, have + 1) == 0 && boot() == 0 && ns.live == have + 1 && norlog_find(&ns, have + 1, got) == have + 1 && !memcmp(got, r, MODEL_LEN),
             "寫到 %u 個位元組：重寫之後內容是對的", (unsigned)k);
    nor_sim_free(&f);
}

/* sector 的開頭也一樣：寫滿一個，開下一個時只寫進去 12 個位元組，cursor 還是 0xFF */
static void header(void)
{
    uint8_t r[NORLOG_REC_MAX], h[24];
    uint32_t next = 1000;
    for (;; next++) {
        memset(h, 0xff, sizeof h);
        bytes_put_le(h, model_cfg.magic, 4); bytes_put_le(h + 4, 2, 4); bytes_put_le(h + 8, next, 4);
        if (crc(h, 22) == 0xffff) break;
    }
    nor_sim_init(&f, 6 * NORLOG_SECTOR, 1); good_wr = f.nor.write; good_er = f.nor.erase; f.nor.write = cut_wr; f.nor.erase = cut_er;
    int ok = boot() == 0;
    ns.next_seq = next - 24;
    for (uint32_t q = next - 24; q < next; q++) { model_rec(q, r); ok &= norlog_append(&ns, r, 7) == 0; }
    model_rec(next, r); left = 1; part = 12;
    ok &= norlog_append(&ns, r, 8) != 0 && off && boot() == 0;
    CHECK_AS(ok && ns.cursor == 7 && ns.next_seq == next && ns.live == 24, "sector 的開頭寫到一半：不算數");
    nor_sim_free(&f);
}

/* 收下之後「寫完了」的記號壞一個位元：說得出來，之後還能一直存 */
static void mark_flip(void)
{
    uint8_t r[NORLOG_REC_MAX];
    nor_sim_init(&f, 6 * NORLOG_SECTOR, 3); good_wr = f.nor.write; good_er = f.nor.erase;
    int ok = boot() == 0;
    for (uint32_t q = 1; q <= 400; q++) {
        model_rec(q, r); ok &= norlog_append(&ns, r, q) == 0;
        if (q == 10) f.mem[NORLOG_HDR + 4 * (8 + MODEL_LEN) + 3] ^= 0x10;       /* 第 5 筆 */
        if (q == 10) ok &= norlog_delete(&ns, 1, 4) == 0;
        if (q % 10 == 0) ok &= norlog_delete(&ns, q == 10 ? 6 : q - 9, q - 1) == 0;
    }
    CHECK_AS(ok, "記號壞一個位元，之後每一筆都還存得進去");
    nor_sim_free(&f);
}

int main(void)
{
    model_cfg.rec_len = 158; model_cfg.seq_at = 2;
    slot(5, 100); slot(5, 30); slot(0, 150);
    slot(5, 12);                /* 序號只寫了一半 */
    slot(30, 60);               /* 第二個 sector */
    header();
    mark_flip();
    return 0;
}
