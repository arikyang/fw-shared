#include <string.h>
#include "check.h"
#include "chanmap.h"

static const chanmap_cfg_t cfg = CHANMAP_CFG_DEFAULT;
static chanmap_t m; static uint32_t now; static uint8_t map[5]; static uint64_t rng = 7;
static int changes, least, bads;        /* bads：同時用到最多幾個「失敗率 80% 以上」的頻道 */
static unsigned rnd(unsigned n) { rng = rng * 6364136223846793005ull + 1442695040888963407ull; return (unsigned)(rng >> 33) % n; }
static int on(unsigned c) { return map[c / 8] >> c % 8 & 1; }
static int used(void) { int n = 0; for (unsigned i = 0; i < 40; i++) n += on(i); return n; }
static void start(void) { memset(&m, 0xA5, sizeof m); now = 0xFFFFC000u; CHECK(chanmap_init(&m, &cfg, now) == 0); memset(map, 0xFF, 4); map[4] = 0x1F; changes = 0; least = 37; }
/* 跑 s 秒，每 25 毫秒一個連線事件，照目前的 map 隨機跳。loss：每個頻道的失敗率 % */
static void go(unsigned s, const uint8_t loss[37])
{
    for (unsigned k = 0; k < s * 40; k++) {
        unsigned c; do c = rnd(37); while (!on(c));
        chanmap_event(&m, c, rnd(100) >= loss[c]);
        now += 25;
        if (chanmap_poll(&m, now, map)) { changes++; if (used() < least) least = used(); }
        int b = 0; for (unsigned i = 0; i < 37; i++) b += on(i) && loss[i] >= 80;
        if (b > bads) bads = b;
    }
}
static void fill(uint8_t l[37], int from, int to, int v) { for (int i = from; i <= to; i++) l[i] = (uint8_t)v; }

int main(void)
{
    uint8_t l[37];

    /* 乾淨、一樣差：都不動 */
    static const int same[] = { 0, 5, 30, 60, 90, 100 };
    for (unsigned i = 0; i < 6; i++) { start(); fill(l, 0, 36, same[i]); go(300, l); int off = 37 - used(); printf("  全部頻道失敗率都是 %d%%：停用 %d 個，換了 %d 次\n", same[i], off, changes); CHECK_AS(same[i] % 100 ? off <= 3 && changes < 20 : !changes, "全部頻道失敗率都是 %d%%", same[i]); }

    /* 一台 Wi-Fi：20 個頻道壞掉 */
    start(); fill(l, 0, 36, 2); fill(l, 0, 19, 80); go(30, l);
    int bad = 0, good = 0; for (unsigned i = 0; i < 37; i++) { if (i < 20) bad += on(i); else good += on(i); }
    printf("  30 秒內避開：壞的還有 %d 個，好的 %d 個\n", bad, good); CHECK_AS(bad <= 1 && good == 17, "30 秒內避開");
    changes = bads = 0; go(1800, l);
    printf("  一直都在的干擾，試的次數越來越少：半小時換 %d 次\n", changes); CHECK_AS(changes < 160, "一直都在的干擾，試的次數越來越少");
    printf("  同時最多試 2 個，連線不會突然變差：%d\n", bads); CHECK_AS(bads <= 2, "同時最多試 2 個，連線不會突然變差");
    /* 干擾停了：最慢 8 分鐘加上一個一個試的時間 */
    fill(l, 0, 36, 2); go(600, l);
    printf("  干擾停止後全部放回來：%d\n", used()); CHECK_AS(used() == 37, "干擾停止後全部放回來");
    go(120, l); fill(l, 0, 19, 80); go(25, l);
    fill(l, 0, 36, 2); go(140, l);
    printf("  好過一陣子之後，停用時間從頭算：%d\n", used()); CHECK_AS(used() == 37, "好過一陣子之後，停用時間從頭算");

    /* 只剩幾個好的 */
    start(); fill(l, 0, 36, 90); fill(l, 10, 12, 1); go(300, l);
    printf("  至少留 8 個（最少時 %d），好的都在\n", least); CHECK_AS(least >= 8 && used() >= 8 && on(10) && on(11) && on(12), "至少留 8 個，好的都在");
    start(); fill(l, 0, 36, 100); fill(l, 30, 36, 0); go(20, l); int seven = used(); for (unsigned i = 30; i < 37; i++) CHECK(on(i));
    printf("  好的只有 7 個：留 %d 個\n", seven); CHECK_AS(seven >= 8, "好的只有 7 個，仍然留 8 個以上");

    /* 弱訊號加上 Wi-Fi：只怪比別人差的 */
    start(); fill(l, 0, 36, 30); fill(l, 5, 14, 95); go(60, l); bad = good = 0;
    for (unsigned i = 0; i < 37; i++) { if (i >= 5 && i < 15) bad += on(i); else good += on(i); }
    printf("  整體差 30%%：壞的還有 %d 個，其他 %d 個\n", bad, good); CHECK_AS(bad <= 2 && good >= 24, "整體差 30%%");

    /* 沒資料、剛開始：不動。map 只在回傳 1 時才寫 */
    start(); for (int i = 0; i < 1000; i++) { now += 1000; if (chanmap_poll(&m, now, map)) changes++; }
    CHECK_AS(!changes, "沒有結果就不動");
    start(); memset(map, 0x77, 5); for (unsigned c = 0; c < 7; c++) for (int i = 0; i < 50; i++) chanmap_event(&m, c, c % 2); now += 5000;
    CHECK_AS(!chanmap_poll(&m, now, map) && map[0] == 0x77, "有結果的頻道不到 8 個：不判斷");
    chanmap_event(&m, 37, 0); chanmap_event(&m, 255, 0); chanmap_event(&m, 0xFFFFFFFFu, 0);
    start(); for (unsigned c = 0; c < 37; c++) for (int i = 0; i < 60; i++) chanmap_event(&m, c, 1);
    for (int i = 0; i < 40; i++) chanmap_event(&m, 3, 0);
    now += 1999; CHECK(!chanmap_poll(&m, now, map)); now += 1; CHECK_AS(chanmap_poll(&m, now, map) == 1 && !on(3) && used() == 36, "2 秒算一次，換掉頻道 3");
    for (int i = 0; i < 40; i++) chanmap_event(&m, 3, 1);
    now += 29999; (void)chanmap_poll(&m, now, map); CHECK_AS(!on(3), "還沒 30 秒"); now += 2000; CHECK_AS(chanmap_poll(&m, now, map) == 1 && on(3), "30 秒後放回來試");
    start(); for (unsigned c = 0; c < 37; c++) for (int i = 0; i < 60; i++) chanmap_event(&m, c, 1);
    static const unsigned order[] = { 9, 20, 1 };
    for (int k = 0; k < 3; k++) { for (int i = 0; i < 40; i++) chanmap_event(&m, order[k], 0); now += 2000; CHECK(chanmap_poll(&m, now, map) == 1 && !on(order[k])); }
    now += 40000; CHECK_AS(chanmap_poll(&m, now, map) == 1 && on(9) && on(20) && !on(1), "最早停用的先試，一次 2 個");

    /* Other thresholds are used, and values that would break the rules are refused */
    chanmap_cfg_t c = cfg; c.off_ms = 5000; c.trying = 1;
    start(); CHECK(chanmap_init(&m, &c, now) == 0);
    for (unsigned k = 0; k < 37; k++) for (int i = 0; i < 60; i++) chanmap_event(&m, k, k > 1);
    now += 2000; CHECK_AS(chanmap_poll(&m, now, map) == 1 && used() == 35, "改過的設定：先停用 2 個");
    now += 6000; CHECK_AS(chanmap_poll(&m, now, map) == 1 && used() == 36, "改過的設定：5 秒後試，一次 1 個");
    now += 6000; CHECK_AS(!chanmap_poll(&m, now, map), "改過的設定：還在試，不放下一個");
    int accepted = 0;
#define REFUSE(set) do { c = cfg; set; accepted += chanmap_init(&m, &c, now) != -1; } while (0)
    REFUSE(c.min = 1); REFUSE(c.min = 38); REFUSE(c.min_n = 0); REFUSE(c.min_n = 17); REFUSE(c.window = 1); REFUSE(c.bad = 0); REFUSE(c.bad = 101);
    REFUSE(c.trying = 0); REFUSE(c.off_ms = 0); REFUSE(c.off_ms = c.off_max_ms); REFUSE(c.off_max_ms = 0x80000000u); REFUSE(c.tick_ms = 0x80000000u); REFUSE(c.good_ms = 0x80000000u);
    CHECK_AS(!accepted, "不合理的設定都拒絕");
    return 0;
}
