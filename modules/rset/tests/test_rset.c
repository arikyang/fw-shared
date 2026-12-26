#include <string.h>
#include "check.h"
#include "rset.h"

static uint64_t z = 7;
static uint32_t rnd(uint32_t n) { z = z * 6364136223846793005ull + 1442695040888963407ull; return (uint32_t)(z >> 33) % n; }
static int well_formed(const rset_t *s)
{
    if (s->n > RSET_MAX) return 0;
    for (unsigned i = 0; i < s->n; i++) {
        if (s->r[i].from > s->r[i].to) return 0;
        if (i && s->r[i].from <= s->r[i - 1].to + 1) return 0;
    }
    return 1;
}

int main(void)
{
    rset_t s;
    int ok = 1, sub = 1, form = 1, next = 1, low = 1;
    for (int round = 0; round < 3000; round++) {
        static uint8_t bit[400];
        int lossy = 0, width = 1 + (int)rnd(30);
        memset(bit, 0, sizeof bit);
        rset_clear(&s);
        for (int k = 0; k < 40; k++) {
            uint32_t a = 1 + rnd(300), b = a + rnd((uint32_t)width);
            if (rnd(20) == 0 && a > 1) b = a - 1;       /* 空區間 */
            for (uint32_t q = a; q <= b; q++) bit[q] = 1;
            unsigned runs = 0;
            for (uint32_t q = 1; q < 399; q++) runs += bit[q] && !bit[q - 1];
            rset_add(&s, a, b);
            form &= well_formed(&s);
            if (runs > RSET_MAX) lossy = 1;
            for (uint32_t q = 1; q < 399; q++) {
                int h = rset_has(&s, q);
                if (h && !bit[q]) sub = 0;
                if (!lossy && h != bit[q]) ok = 0;
            }
            if (!lossy) for (int j = 0; j < 5; j++) {
                uint32_t q = 1 + rnd(390), e = q;
                while (bit[e]) e++;
                next &= rset_next_out(&s, q) == e;
            }
        }
    }
    /* 放不下時丟掉最大的，留下小的 */
    rset_clear(&s);
    for (uint32_t i = 0; i < RSET_MAX + 4; i++) rset_add(&s, 1000 - i * 10, 1000 - i * 10);
    low = s.n == RSET_MAX && s.r[0].from == 1000 - (RSET_MAX + 3) * 10 && !rset_has(&s, 1000);
    rset_add(&s, 2000, 2000);
    low &= s.n == RSET_MAX && !rset_has(&s, 2000);
    CHECK_AS(ok, "和逐號記錄的對照組相同");
    CHECK_AS(sub, "放不下時只會少記，不會多記");
    CHECK_AS(form, "區間遞增、互不相鄰");
    CHECK_AS(next, "下一個不在集合裡的序號");
    CHECK_AS(low, "放不下時留下序號小的");
    rset_clear(&s);
    rset_add(&s, 5, 0xFFFFFFFFu); rset_add(&s, 1, 4);
    CHECK(s.n == 1 && s.r[0].from == 1 && rset_has(&s, 0xFFFFFFFFu));
    return 0;
}
