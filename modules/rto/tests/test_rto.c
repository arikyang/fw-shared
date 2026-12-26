/* 來回時間變長時，等待時間要跟上，不能一直白送；變短、換路時要回得來。 */
#include "check.h"
#include "rto.h"

#define MIN 4000u
#define MAX 30000u

/* 每秒產生一筆，確認在第一次送出後 trip 毫秒才到。回傳第 skip 筆之後白送了幾次 */
static int resends(uint32_t start, uint32_t trip, int skip)
{
    enum { N = 200 };
    uint32_t first[N], last[N];
    int done[N] = { 0 }, extra = 0;
    rto_t r;
    rto_reset(&r);
    for (uint32_t ms = 0; ms < (N + 60) * 1000u; ms += 100) {
        uint32_t now = start + ms;
        if (ms % 1000 == 0 && ms / 1000 < N) first[ms / 1000] = last[ms / 1000] = now;
        for (int i = 0; i < N && (uint32_t)i * 1000u <= ms; i++) {
            if (done[i]) continue;
            if ((uint32_t)(now - first[i]) >= trip) { done[i] = 1; rto_sample(&r, now - first[i]); }
            else if ((uint32_t)(now - last[i]) >= rto_get(&r, MIN, MAX)) { last[i] = now; extra += i >= skip; }
        }
    }
    return extra;
}

int main(void)
{
    rto_t r;
    rto_reset(&r);
    CHECK(rto_get(&r, MIN, MAX) == MIN);
    rto_sample(&r, 10000);
    CHECK_AS(rto_get(&r, MIN, MAX) == 15000, "第一個樣本直接採用，等 1.5 倍");
    rto_sample(&r, 18000);
    CHECK_AS(rto_get(&r, MIN, MAX) == 16500, "新的樣本佔 1/8");
    for (int i = 0; i < 100; i++) rto_sample(&r, 90000);
    CHECK_AS(rto_get(&r, MIN, MAX) == MAX, "不超過上限");
    for (int i = 0; i < 200; i++) rto_sample(&r, 50);
    CHECK_AS(rto_get(&r, MIN, MAX) == MIN, "變快之後會降回下限");
    rto_reset(&r); rto_sample(&r, 0);
    CHECK_AS(rto_get(&r, 0, MAX) == 1, "樣本是 0 也算有樣本");
    rto_reset(&r); rto_sample(&r, 0xFFFFFFFFu); rto_sample(&r, 0xFFFFFFFFu);
    CHECK_AS(rto_get(&r, MIN, 0xFFFFFFFFu) == 0xFFFFFFFFu, "很大的樣本不會溢位");

    CHECK_AS(resends(0, 500, 0) == 0, "來回很快時不重送");
    CHECK_AS(resends(0, 10000, 30) == 0, "來回 10 秒，跟上之後不再白送");
    CHECK_AS(resends(0xFFFF0000u, 10000, 30) == 0, "時鐘溢位時也一樣");
    return 0;
}
