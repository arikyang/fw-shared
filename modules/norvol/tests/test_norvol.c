/* 只在電腦上跑。分卷存：和單一 norlog 的行為一樣，任何一步斷電、讀寫抹失敗、總表不見，收下的都在。 */
#include "../../norlog/tests/norlog_model.h"
#include "norvol.h"

#define PER 4u
static nor_sim_t f;
static norvol_t v;
static norvol_sum_t sum[NORVOL_MAX];
static norlog_t rds[8];
static norlog_sector_t tab[400];
static uint16_t vols;
static uint8_t  keep[MODEL_MAX], gone[MODEL_MAX];     /* gone：刪到一半斷電，在不在都可以 */
static uint32_t next, src, live;
static int damaged;

/* 一個 sector 從某個時候起寫不進去、抹不掉，讀得到 */
static uint32_t dead;
static int bumps;
static int (*good_wr)(void *, uint32_t, const void *, size_t), (*good_er)(void *, uint32_t);
static int bad_wr(void *c, uint32_t off, const void *b, size_t n) { if (off / NORLOG_SECTOR == dead) { bumps++; return -1; } return good_wr(c, off, b, n); }
static int bad_er(void *c, uint32_t off) { if (off / NORLOG_SECTOR == dead) { bumps++; return -1; } return good_er(c, off); }

static int boot(void)
{
    norvol_mem_t m = { .n = vols, .per = PER, .open = 3, .sum = sum, .rd = rds, .tab = tab };
    memset(&v, 0xA5, sizeof v); memset(sum, 0xA5, sizeof sum); memset(rds, 0xA5, sizeof rds); memset(tab, 0xA5, sizeof tab);
    return norvol_init(&v, &f.nor, &model_cfg, 0, &m);
}
static void added(void) { keep[next] = 1; live++; src = model_src(next); next++; }
static void dropped(uint32_t q) { if (q < next && keep[q]) { keep[q] = 0; live--; } }
static int add(void)
{
    uint8_t r[NORLOG_REC_MAX];
    model_rec(next, r);
    int rc = norvol_append(&v, r, model_src(next));
    if (!rc) added();
    return rc;
}
static int del(uint32_t a, uint32_t b) { for (int k = 0; k < 10; k++) if (!norvol_delete(&v, a, b)) { for (; a <= b && a < next; a++) { if (dead != UINT32_MAX && keep[a]) gone[a] = 1; dropped(a); } return 0; } return 1; }

/* 逐筆比對。回傳 0 完全相同 */
static int diff(void)
{
    uint8_t got[NORLOG_REC_MAX], want[NORLOG_REC_MAX];
    uint32_t q = 1, f1;
    if (v.log.next_seq != next) return 1;
    if (v.log.cursor != src) return 2;
    if (norvol_live(&v) < live) return 3;
    for (uint32_t i = 1; i < next; i++) {
        if (!keep[i]) continue;
        while ((f1 = norvol_find(&v, q, got)) != i) { if (!f1 || f1 > i || !gone[f1]) return 4; q = f1 + 1; }
        model_rec(i, want);
        if (memcmp(got, want, MODEL_LEN)) return 5;
        q = i + 1;
    }
    while ((f1 = norvol_find(&v, q, NULL)) != 0) { if (f1 >= next || !gone[f1]) return 6; q = f1 + 1; }
    if (next > 1 && !damaged && norvol_last(&v, NULL) != next - 1) return 7;
    return 0;
}
static void start(uint16_t n, uint64_t seed)
{
    vols = n; next = 1; src = live = 0;
    memset(keep, 0, sizeof keep); memset(gone, 0, sizeof gone); damaged = 0; dead = UINT32_MAX;
    nor_sim_init(&f, (NORVOL_DIR(n) + n * PER) * NORLOG_SECTOR, seed);
}

/* 平常使用：大致照順序刪，偶爾留一筆很久。回傳 0 正確 */
static int use(int steps, uint32_t backlog, int reboot)
{
    for (int i = 0; i < steps; i++) {
        uint32_t r = norvol_room(&v);
        int rc = add();
        for (int k = 0; k < 4 && dead != UINT32_MAX && rc == NORLOG_IO; k++) rc = add();
        if (dead != UINT32_MAX) r = norvol_room(&v);                      /* 這一次才發現壞掉的，之前不知道會少 */
        if (rc == NORLOG_IO || (rc == NORLOG_FULL && r)) return 20;       /* room 說放得下，就要放得下 */
        if (next > backlog && nor_sim_rand(&f) % 4 == 0) {
            uint32_t a = next - backlog, b = a + 3;
            if (nor_sim_rand(&f) % 20 == 0) { a = 1; b = next - backlog; }              /* 補收到的回執：一次刪很大一段 */
            if (del(a, b)) return 21;
        }
        if (reboot && nor_sim_rand(&f) % 150 == 0 && (boot() || diff())) return 22;
        if (i % 97 == 0 && diff()) return 23;
    }
    return diff();
}

int main(void)
{
    start(6, 1);
    CHECK_AS(boot() == 0 && diff() == 0 && norvol_room(&v) >= 6 * 2 * NORLOG_SLOTS_MAX - 48 && f.ops < 30, "空白 flash 開機，不抹除全部");
    while (add() == NORLOG_OK) {}
    CHECK_AS(live >= 6 * 3 * NORLOG_SLOTS_MAX && norvol_room(&v) == 0, "每一卷都存滿才說滿");
    if (live < 6 * 3 * NORLOG_SLOTS_MAX) printf("存了 %u 筆\n", live);
    CHECK_AS(diff() == 0 && boot() == 0 && diff() == 0 && norvol_live(&v) == live, "存滿後重開，一筆不少");
    CHECK_AS(del(1, next - 1) == 0 && diff() == 0 && norvol_live(&v) == 0 && norvol_room(&v) > 100, "全部刪掉，空間回來");
    int ok = 1;
    for (int i = 0; i < 2000; i++) { ok &= add() == NORLOG_OK; ok &= del(next - 1, next - 1) == 0; }
    CHECK_AS(ok && diff() == 0 && f.misuse == 0, "收一筆刪一筆");
    uint8_t rec[NORLOG_REC_MAX], want[NORLOG_REC_MAX];
    model_rec(next - 1, want);
    CHECK_AS(norvol_last(&v, rec) == next - 1 && !memcmp(rec, want, MODEL_LEN) && !boot() && norvol_last(&v, rec) == next - 1, "最新一筆刪掉了也讀得到，重開也一樣");
    uint32_t top = 0, low = UINT32_MAX;
    for (unsigned i = NORVOL_DIR(vols); i < NORVOL_DIR(vols) + vols * PER; i++) { if (f.erases[i] > top) top = f.erases[i]; if (f.erases[i] < low) low = f.erases[i]; }
    CHECK_AS(low > 0 && top <= low * 3 + 3, "每個 sector 抹除次數差不多");
    nor_sim_free(&f);

    for (uint32_t seed = 1; seed <= 20; seed++) {
        start(3 + seed % 4, seed);
        int rc = boot() ? 99 : use(3000, 30 + 17 * seed, seed & 1);
        for (uint32_t room = rc ? 0 : norvol_room(&v); room && !rc; room--) if (add()) rc = 24;       /* 說還放得下幾筆，就真的放得下 */
        if (!rc) rc = diff();
        if (!CHECK_AS(!rc && f.misuse == 0, "seed %u 一直收、亂刪%s", (unsigned)seed, seed & 1 ? "、重開" : "")) printf("原因 %d，第 %u 筆\n", rc, next);
        nor_sim_free(&f);
    }

    /* 斷電：每次隨機做一件事，途中斷電，重開後逐筆比對 */
    for (uint32_t seed = 1; seed <= 30; seed++) {
        start(3 + seed % 3, 500 + seed);
        static uint32_t a, b; static int what, bad; bad = boot();
        uint32_t want_live = 40 + seed * 6;
        for (int i = 0; i < 1500 && !bad; i++) {
            what = nor_sim_rand(&f) % 3 == 0 && next > 5;
            a = 1 + nor_sim_rand(&f) % next; b = a + nor_sim_rand(&f) % 6;
            if (live > want_live) { what = 1; a = 1; b = next - want_live / 2; }
            f.cut = nor_sim_rand(&f) % 3 ? 0 : f.ops + 1 + nor_sim_rand(&f) % 6;
            if (NOR_CUT(&f, what ? (void)norvol_delete(&v, a, b) : (void)add())) {
                f.cut = nor_sim_rand(&f) % 3 ? 0 : f.ops + 1 + nor_sim_rand(&f) % 4;         /* 開機途中也會斷電 */
                while (NOR_CUT(&f, bad = boot())) f.cut = nor_sim_rand(&f) % 3 ? 0 : f.ops + 1 + nor_sim_rand(&f) % 4;
                f.cut = 0;
                if (!what && v.log.next_seq == next + 1) added();
                if (what) for (uint32_t q = a; q <= b && q < next; q++) { if (keep[q]) gone[q] = 1; dropped(q); }
                if (!bad) bad = diff();
                if (!bad && v.dir.live != vols) bad = 30;               /* 總表裡用不到的舊紀錄要刪掉，不然會塞滿 */
            } else if (what) for (uint32_t q = a; q <= b; q++) dropped(q);
            f.cut = 0;
        }
        if (!bad) bad = diff();
        if (!CHECK_AS(!bad && f.misuse == 0, "seed %u 隨時斷電", (unsigned)seed)) printf("原因 %d，第 %u 筆\n", bad, next);
        nor_sim_free(&f);
    }

    /* 寫入、抹除、讀取各失敗一次（不是斷電）：回報失敗，或內容正確；再試就好 */
    int fails = 0, why = 0; long first = 0, total = 0;
    for (long at = 0; at <= total; at += at ? 3 : 1) for (int torn = 0; torn < 2; torn++) {
        start(3, 77);
        int bad = boot();
        f.fail = at; f.torn = torn;
        for (int i = 0; i < 260 && !bad; i++) {
            int rc = add();
            for (int k = 0; k < 4 && rc == NORLOG_IO; k++) rc = add();
            if (rc) bad = 10;
            if (i % 8 == 7) bad |= del(next > 130 ? next - 130 : 1, next > 130 ? next - 122 : 1) ? 11 : 0;
            if (at && f.ops > at && i % 40 == 0) { if (!bad) bad = diff(); if (!bad && boot()) bad = 12; if (!bad) bad = diff(); }
        }
        if (!bad) bad = diff();
        if (!at) total = f.ops;
        if (bad || f.misuse) { if (!fails++) { first = at; why = bad; } }
        nor_sim_free(&f);
    }
    CHECK_AS(!fails && total > 300, "每三次寫入或抹除挑一次失敗");
    if (fails) printf("失敗 %d 個，第一個是第 %ld 次，原因 %d\n", fails, first, why);

    start(4, 5); (void)boot();
    for (int i = 0; i < 250; i++) (void)add();
    int honest = 1, hits = 0;
    for (long n = 1; n <= 1500; n++) {              /* 找的時候讀不到：說讀不到，不能說沒有 */
        uint32_t q = 1 + (uint32_t)n * 37 % 249;
        long r0 = f.reads; uint32_t opens = v.opens;
        f.fail_read = f.reads + 1 + n % 90;
        uint32_t got = norvol_find(&v, q, NULL);
        hits += got == NORVOL_UNREAD;
        honest &= got == q || got == NORVOL_UNREAD || v.opens == opens || f.reads < f.fail_read;
        (void)r0;
    }
    f.fail_read = 0;
    CHECK_AS(honest && hits > 50 && diff() == 0, "打開一卷時讀不到：說讀不到，不當成沒有");
    long r0 = f.reads; ok = boot() == 0; long n = f.reads - r0; honest = 1;
    for (long at = 1; at <= n; at++) { f.fail_read = f.reads + at; if (boot() == 0) honest &= diff() == 0; }
    f.fail_read = 0;
    CHECK_AS(ok && honest && boot() == 0 && diff() == 0, "開機途中任何一次讀取失敗：回報失敗，或內容正確");
    nor_sim_free(&f);

    /* 總表壞掉：照樣找得回來 */
    start(5, 6); (void)boot(); (void)use(900, 150, 0);
    memset(f.mem, 0xFF, NORVOL_DIR(vols) * NORLOG_SECTOR);
    CHECK_AS(boot() == 0 && diff() == 0 && norvol_live(&v) == live, "總表整個不見：掃過全部，一筆不少");
    ok = 1;
    for (uint32_t k = 0; k < 40; k++) { f.mem[nor_sim_rand(&f) % (NORVOL_DIR(vols) * NORLOG_SECTOR)] &= 0x55; ok &= boot() == 0 && diff() == 0 && use(20, 150, 0) == 0; }
    CHECK_AS(ok, "總表一直壞掉幾個位元");
    nor_sim_free(&f);

    /* 關著的卷刪過幾筆，重開後不用全部打開也大致知道 */
    start(6, 7); (void)boot();
    for (int i = 0; i < 400; i++) (void)add();
    for (uint32_t q = 1; q < 360; q++) if (q % 10) (void)del(q, q);
    CHECK_AS(boot() == 0 && norvol_live(&v) - live <= 2 * (PER - 1) * NORLOG_SLOTS_MAX && diff() == 0 && norvol_live(&v) == live, "刪到剩零星幾筆後重開");
    nor_sim_free(&f);

    /* 任何一個 sector 壞掉，包含總表的 */
    for (int reboot = 0; reboot < 2; reboot++) {
        int idle = 0;       /* 壞掉之後剛好沒碰到它，等於沒測 */
        fails = 0;
        for (uint32_t d = 0; d < NORVOL_DIR(4) + 4 * PER; d++) for (int when = 0; when <= 400; when += 40) {
            start(4, d * 10 + 1); bumps = 0;
            good_wr = f.nor.write; good_er = f.nor.erase; f.nor.write = bad_wr; f.nor.erase = bad_er;
            int bad = boot();
            if (!bad) bad = use(when, 60, 0);
            dead = d;
            if (!bad) bad = use(800, 60, reboot);
            idle += !bad && !bumps;
            if (!bad && (boot() || diff())) bad = 32;
            if (!bad && (del(1, next - 1) || (add() && add()) || diff())) bad = 33;        /* 都確認後一定要能再存 */
            if (bad || f.misuse) { if (!fails++) { first = d * 1000 + when; why = bad; } }
            nor_sim_free(&f);
        }
        CHECK_AS(!fails && idle < 50, "任何一個 sector 壞掉：繼續存，資料都在%s", reboot ? "，中間重開" : "");
        if (fails) printf("失敗 %d 個，第一個 %ld，原因 %d\n", fails, first, why);
    }

    /* 收下之後壞掉的要說得出來 */
    start(5, 8); (void)boot();
    for (int i = 0; i < 300; i++) (void)add();
    f.mem[NORVOL_DIR(vols) * NORLOG_SECTOR + NORLOG_HDR + 20] ^= 4;
    gone[1] = 1; dropped(1); damaged = 1;
    CHECK_AS(diff() == 0 && norvol_lost(&v) == 1, "關著的那一卷壞了一筆：打開時說得出來");
    nor_sim_free(&f);

    /* 定期檢查：開著的每一卷都要輪到 */
    start(5, 9); (void)boot();
    for (int i = 0; i < 300; i++) (void)add();
    (void)norvol_find(&v, 1, NULL); (void)norvol_find(&v, 80, NULL);                                  /* 第 1、2 卷開著，正在寫第 5 卷 */
    for (uint32_t q = 1; q < next; q++) if (q == 5 || q == 85 || q == 295)
        for (uint32_t at = NORVOL_DIR(vols) * NORLOG_SECTOR; at < f.size; at++)
            if ((at % NORLOG_SECTOR - NORLOG_HDR) % (8 + MODEL_LEN) == 8u + model_cfg.seq_at && bytes_get_le(f.mem + at, 4) == q) f.mem[at + 4] ^= 1;
    for (unsigned i = 0; i < 4 * 3 * PER; i++) (void)norvol_scrub(&v);
    CHECK_AS(norvol_lost(&v) == 3, "定期檢查輪得到每一個開著的卷");
    nor_sim_free(&f);

    /* 不分卷時也一樣 */
    nor_sim_init(&f, 5 * NORLOG_SECTOR, 1); next = 1; live = 0; damaged = 0; memset(keep, 0, sizeof keep); memset(gone, 0, sizeof gone);
    ok = norvol_plain(&v, &f.nor, &model_cfg, 0, 5, tab) == 0;
    for (int i = 0; i < 40; i++) ok &= add() == NORLOG_OK;
    ok &= diff() == 0 && norvol_live(&v) == 40 && norvol_bad(&v) == 0;
    f.mem[NORLOG_HDR + 20] ^= 4;
    for (unsigned i = 0; i < 10; i++) (void)norvol_scrub(&v);
    CHECK_AS(ok && norvol_lost(&v) == 1 && norvol_live(&v) == 39, "不分卷：和 norlog 一樣，也說得出壞了一筆");
    nor_sim_free(&f);

    /* 呼叫的人跳號之後換卷，第一筆還沒寫就斷電：cursor 還是最後收下的那一個 */
    int wrong = 0, jumps = 0;
    for (long k = 1; k <= 30; k++) {
        start(4, 700 + (uint64_t)k); (void)boot();
        for (int i = 0; i < 10; i++) (void)add();
        v.log.next_seq = next = 5000;
        f.cut = f.ops + k;
        if (!NOR_CUT(&f, (void)add())) { nor_sim_free(&f); continue; }
        f.cut = 0;
        wrong += boot() != 0 || (v.log.cursor != src && v.log.cursor != model_src(5000));
        jumps += v.log.next_seq >= 5000;
        nor_sim_free(&f);
    }
    CHECK_AS(!wrong && jumps, "跳號後換卷時斷電：接得上來源");

    /* 刪除途中偶爾讀錯一次：之後每一筆都還刪得掉 */
    int stuck = 0;
    for (long at = 1; at <= 250; at++) {
        start(4, 9); (void)boot();
        for (int i = 0; i < 200; i++) (void)add();
        f.fail_read = f.reads + at;
        for (uint32_t q = 1; q <= 20; q++) (void)del(q, q);
        f.fail_read = 0;
        for (uint32_t q; (q = norvol_find(&v, 1, NULL)) != 0 && q < 40;) { (void)del(q, q); if (norvol_find(&v, 1, NULL) == q) { stuck++; break; } }
        nor_sim_free(&f);
    }
    CHECK_AS(!stuck, "刪除途中讀錯一次：沒有刪不掉的");
    if (stuck) printf("%d 次\n", stuck);

    /* 找的途中讀錯一次：會先跳過那一筆，之後還刪得掉 */
    stuck = 0;
    for (long at = 1; at <= 90; at++) for (int back = 0; back < 2; back++) {
        start(4, 9); (void)boot();
        for (int i = 0; i < 200; i++) (void)add();
        (void)del(1, 5);
        if (back) (void)norvol_find(&v, 150, NULL);                      /* 第 1 卷先關上，這一次會重新打開 */
        f.fail_read = f.reads + at;
        (void)norvol_find(&v, 1, NULL);
        f.fail_read = 0;
        if (del(6, 6) || norvol_find(&v, 1, NULL) != 7) stuck++;
        nor_sim_free(&f);
    }
    CHECK_AS(!stuck, "找的途中讀錯一次：沒有刪不掉的");

    /* 定期檢查放棄一筆之後又讀錯：那一筆還是算在壞掉的裡面 */
    wrong = 0;
    for (long at = 1; at <= 90; at++) {
        start(5, 9); (void)boot();
        for (int i = 0; i < 300; i++) (void)add();
        (void)norvol_find(&v, 1, NULL);
        for (uint32_t k = NORVOL_DIR(vols) * NORLOG_SECTOR; k < f.size; k++)
            if ((k % NORLOG_SECTOR - NORLOG_HDR) % (8 + MODEL_LEN) == 8u + model_cfg.seq_at && bytes_get_le(f.mem + k, 4) == 5) f.mem[k + 4] ^= 1;
        f.fail_read = f.reads + at;
        for (unsigned i = 0; i < 4 * 3 * PER; i++) (void)norvol_scrub(&v);
        f.fail_read = 0;
        for (unsigned i = 0; i < 4 * 3 * PER; i++) (void)norvol_scrub(&v);
        wrong += norvol_lost(&v) != 1;
        nor_sim_free(&f);
    }
    CHECK_AS(!wrong, "定期檢查途中讀錯一次：壞掉的那一筆沒有漏算");
    return 0;
}
