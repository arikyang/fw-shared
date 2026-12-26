/* 只在電腦上跑。空間回收，以及接近滿載時的斷電。 */
#include "norlog_model.h"

static model_t m;
static nor_sim_t f;

/* 回報的剩餘筆數，真的放得下 */
static int room_is_real(void)
{
    static model_t save;
    static uint8_t img[64 * NORLOG_SECTOR], weak[64];
    memcpy(&save, &m, sizeof m); memcpy(img, f.mem, f.size); memcpy(weak, f.weak, f.size / NORLOG_SECTOR);
    uint32_t room = norlog_room(&m.ns), n = 0;
    while (n < room && model_append(&m) == NORLOG_OK) n++;
    int ok = n == room && model_diff(&m) == 0;
    memcpy(&m, &save, sizeof m); memcpy(f.mem, img, f.size); memcpy(f.weak, weak, f.size / NORLOG_SECTOR);
    m.ns.tab = m.tab;
    return ok;
}

int main(void)
{
    /* 每個 sector 都留一筆不能刪的，還是能一直寫 */
    model_start(&m, &f, 7, 1);
    int bad = 0;
    for (int i = 0; i < 3000; i++) {
        bad += model_append(&m) != NORLOG_OK;
        uint32_t q = m.next - 1;
        if (q % 24 != 0 || q > 24 * 40) { bad += norlog_delete(&m.ns, q, q); model_gone(&m, q); }
    }
    CHECK_AS(bad == 0 && m.live == 40 && model_diff(&m) == 0, "40 個 sector 份量各留一筆，全部搬得走");
    CHECK(model_boot(&m, &f) == 0 && model_diff(&m) == 0 && f.misuse == 0);
    nor_sim_free(&f);

    for (uint32_t seed = 1; seed <= 15; seed++) {
        int room = 1, use = 1;
        uint32_t cap = 0;
        model_start(&m, &f, 6, seed);
        for (int i = 0; i < 1500; i++) {
            if (nor_sim_rand(&f) % 10 < 7) {
                uint32_t r = norlog_room(&m.ns);
                int rc = model_append(&m);
                use &= rc == NORLOG_OK || (rc == NORLOG_FULL && r == 0);
            } else {
                uint32_t a = 1 + nor_sim_rand(&f) % m.next, b = a + nor_sim_rand(&f) % 5;
                (void)norlog_delete(&m.ns, a, b);
                for (uint32_t q = a; q <= b && q < m.next; q++) model_gone(&m, q);
            }
            if (m.live > cap) cap = m.live;
            if (i % 25 == 0) room &= room_is_real();
        }
        CHECK_AS(room, "seed %u 剩餘筆數沒有高估", seed);
        CHECK_AS(use, "seed %u 還有剩就寫得進去", seed);
        /* 6 個資料 sector：保留 1 個、含最新一筆的可能佔 1 個，其他都要用得到 */
        CHECK_AS(cap >= 4 * NORLOG_SLOTS_MAX, "seed %u 空間沒有浪費", seed);
        CHECK_AS(norlog_room(&m.ns) + m.live + 2 * NORLOG_SLOTS_MAX >= 6 * NORLOG_SLOTS_MAX, "seed %u 剩餘筆數沒有低估太多", seed);
        CHECK_AS(model_diff(&m) == 0 && f.misuse == 0, "seed %u 內容正確", seed);
        nor_sim_free(&f);
    }

    /* 接近滿載時連續斷電：每次開機只來得及做一兩步，之後仍要能繼續寫 */
    for (uint32_t seed = 1; seed <= 20; seed++) {
        model_start(&m, &f, 5, 100 + seed);
        while (model_append(&m) == NORLOG_OK) {}
        for (uint32_t q = 5; q < m.next; q += 9) { (void)norlog_delete(&m.ns, q, q); model_gone(&m, q); }
        int ok = 1;
        for (int k = 0; k < 300; k++) {
            f.cut = f.ops + 1 + nor_sim_rand(&f) % 4;
            if (NOR_CUT(&f, (void)model_append(&m))) {
                f.cut = 0;
                ok &= model_boot(&m, &f) == 0;
                if (m.ns.next_seq == m.next + 1) model_added(&m);
            }
            f.cut = 0;
            ok &= model_diff(&m) == 0;
            if (k % 40 == 39) {         /* 斷電停止後，還放得下的話就一定寫得進去 */
                uint32_t r = norlog_room(&m.ns);
                if (r) ok &= model_append(&m) == NORLOG_OK;
                uint32_t q = norlog_find(&m.ns, 1, NULL);
                (void)norlog_delete(&m.ns, q, q); model_gone(&m, q);
            }
        }
        CHECK_AS(ok && f.misuse == 0, "seed %u 接近滿載時連續斷電", seed);
        nor_sim_free(&f);
    }

    /* 其他 sector 都滿滿還不能刪，只剩一個能回收。剛搬完、新紀錄還沒寫好就斷電，而且連續好幾次：正在寫的 sector 被寫到一半的格子占滿，也要能回收 */
    int stuck = 0, full = 0;
    for (long first = 1; first <= 30; first++) {
        model_start(&m, &f, 5, 200);
        while (model_append(&m) == NORLOG_OK) {}
        for (uint32_t q = 4; q <= m.ns.slots; q++) { (void)norlog_delete(&m.ns, q, q); model_gone(&m, q); }
        for (int k = 0; k < 80; k++) {
            f.cut = f.ops + (k ? 1 : first);
            if (NOR_CUT(&f, (void)model_append(&m))) {
                f.cut = 0;
                stuck += model_boot(&m, &f) != 0;
                if (m.ns.next_seq == m.next + 1) model_added(&m);
            }
            f.cut = 0;
            full += m.ns.tab[m.ns.head].used == m.ns.slots;
        }
        for (int k = 0; k < 15; k++) {          /* 半筆和最新一筆在同一個 sector 時，空間要等別的刪了才用得到，這時要老實說沒有剩 */
            uint32_t r = norlog_room(&m.ns);
            stuck += model_append(&m) != NORLOG_OK && r > 0;
        }
        stuck += norlog_delete(&m.ns, 30, 30); model_gone(&m, 30);
        stuck += model_append(&m) != NORLOG_OK;
        stuck += model_diff(&m) != 0 || f.misuse != 0;
        nor_sim_free(&f);
    }
    CHECK_AS(full > 0 && stuck == 0, "正在寫的 sector 被半筆占滿，之後還能寫");
    return 0;
}
