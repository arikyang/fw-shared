/* 只在電腦上跑。一個 sector 從某個時候起永遠寫不進去、抹不掉（讀得到）：要避開它繼續存，已收下的不能少，重開後也一樣。 */
#include "norlog_model.h"

static model_t m;
static nor_sim_t f;
static int (*good_wr)(void *, uint32_t, const void *, size_t), (*good_er)(void *, uint32_t);
static uint32_t dead = UINT32_MAX;
static int hits;
static int bad_wr(void *c, uint32_t off, const void *b, size_t n) { if (off / NORLOG_SECTOR == dead) { hits++; return -1; } return good_wr(c, off, b, n); }
static int bad_er(void *c, uint32_t off) { if (off / NORLOG_SECTOR == dead) { hits++; return -1; } return good_er(c, off); }

/* 要留的都在、內容正確。壞掉的 sector 記不住刪除，所以重開後可以多出刪過的，但不能是沒收下的 */
static int missing(void)
{
    uint8_t got[NORLOG_REC_MAX], want[NORLOG_REC_MAX];
    for (uint32_t q = 1; q < m.next; q++) if (m.keep[q]) {
        model_rec(q, want);
        if (norlog_find(&m.ns, q, got) != q || memcmp(got, want, MODEL_LEN)) return 1;
    }
    for (uint32_t q = 1; (q = norlog_find(&m.ns, q, got)) != 0; q++) {
        model_rec(q, want);
        if (q >= m.next || memcmp(got, want, MODEL_LEN)) return 1;
    }
    return m.ns.next_seq != m.next || m.ns.cursor != m.src;
}

/* 刪除失敗時上層會再刪 */
static int del(uint32_t from, uint32_t to) { for (int k = 0; k < 10; k++) if (!norlog_delete(&m.ns, from, to)) return 0; return 1; }

/* 第 which 個 sector 在存了 when 筆之後壞掉。回傳 0 正確，否則是哪一步不對 */
static int once(unsigned which, int when, int reboot)
{
    int bad = 0, refused = 0, full = 0;
    dead = UINT32_MAX; hits = 0;
    nor_sim_init(&f, 7 * NORLOG_SECTOR, which * 100u + (unsigned)when + 1);
    good_wr = f.nor.write; good_er = f.nor.erase; f.nor.write = bad_wr; f.nor.erase = bad_er;
    memset(&m, 0, sizeof m); m.sectors = 7; m.next = 1;
    if (model_boot(&m, &f)) bad = 1;
    for (int i = 0; i < 700 && !bad; i++) {
        if (i == when) { dead = which; if (reboot && (model_boot(&m, &f) || missing())) bad = 2; }
        int rc = NORLOG_IO;
        for (int k = 0; k < 4 && rc != NORLOG_OK; k++) { rc = model_append(&m); refused += rc != NORLOG_OK; }
        if (rc == NORLOG_FULL && !full++) {                             /* 剛好壞在搬移用的那個：舊的都確認後就要好 */
            if (del(1, m.next - 41)) bad = 4;
            for (uint32_t q = 1; q + 40 < m.next; q++) model_gone(&m, q);
            rc = model_append(&m);
        }
        if (rc != NORLOG_OK) bad = 3;                                   /* 還有很多好的 sector，不能停 */
        if (i >= 40 && !(i % 5)) for (uint32_t q = m.next - 41; q + 35 < m.next; q++)
            if (q % 16) { if (del(q, q)) bad = 4; model_gone(&m, q); }
        if (i >= 160 && m.next > 160 && del(1, m.next - 160)) bad = 5;
        if (m.next > 160) for (uint32_t q = 1; q <= m.next - 160; q++) model_gone(&m, q);
        if (i % 50 == 49 && missing()) bad = 6;
        if (reboot && i % 97 == 96 && (model_boot(&m, &f) || missing())) bad = 7;
    }
    if (!bad && refused > 40) bad = 8;                                  /* 不能每次都先撞一次 */
    if (!bad && hits && !reboot && norlog_bad(&m.ns) != 1) bad = 9;
    if (!bad && !hits) bad = 10;                                        /* 沒有碰到它，等於沒測 */
    if (!bad) {                                                         /* room 說放得下的，就要放得下 */
        uint32_t room = norlog_room(&m.ns); int rc = 0;
        for (uint32_t i = 0; i < room && !rc; i++) rc = model_append(&m);
        if (rc || !room || missing()) bad = 11;
    }
    if (!bad && (model_boot(&m, &f) || missing())) bad = 12;
    if (!bad && f.misuse) bad = 13;
    if (!bad && full && when < 120) bad = 14;                           /* 第 120 筆換 sector 時會先試備用的，之前就壞的要發現 */
    nor_sim_free(&f);
    return bad;
}

int main(void)
{
    static const int when[] = {0, 1, 10, 23, 24, 25, 47, 60, 97, 130, 200, 300};
    for (int reboot = 0; reboot < 2; reboot++) for (unsigned w = 0; w < 7; w++) {
        int fails = 0, first = 0, why = 0;
        for (unsigned i = 0; i < sizeof when / sizeof *when; i++) { int r = once(w, when[i], reboot); if (r) { if (!fails++) { first = when[i]; why = r; } } }
        CHECK_AS(!fails, "第 %u 個 sector 壞掉%s：繼續存，資料都在", w, reboot ? "，中間重開好幾次" : "");
        if (fails) printf("失敗 %d 次，第一次是存了 %d 筆之後壞掉，原因 %d\n", fails, first, why);
    }
    dead = UINT32_MAX;
    model_start(&m, &f, 5, 1); CHECK_AS(norlog_bad(&m.ns) == 0, "都好的：0 個"); nor_sim_free(&f);
    return 0;
}
