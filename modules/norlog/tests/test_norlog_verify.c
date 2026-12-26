/* 只在電腦上跑。搬移時，Flash 回報寫入成功，內容其實少寫一個位元：舊的不能作廢，資料要還在。 */
#include "norlog_model.h"

static model_t m;
static nor_sim_t f;
static nor_t real;
static int nth, copies;     /* 第幾次搬移寫壞，到目前搬了幾筆 */

static int weak_write(void *ctx, uint32_t off, const void *buf, size_t n)
{
    const uint8_t *b = buf;
    uint8_t bad[NORLOG_SLOT_MAX];
    if (n != 8u + MODEL_LEN || bytes_get_le(b, 2) == 0 || bytes_get_le(b + 8 + model_cfg.seq_at, 4) == m.next || ++copies != nth)
        return real.write(ctx, off, buf, n);
    memcpy(bad, buf, n);
    for (size_t i = 8; i < n; i++) if (bad[i] != 0xFF) { bad[i] = (uint8_t)(bad[i] | (bad[i] + 1u)); break; }   /* 最低的 0 沒寫下去 */
    return real.write(ctx, off, bad, n);
}

static int once(int at)
{
    nor_sim_init(&f, 5 * NORLOG_SECTOR, 3);
    real = f.nor; f.nor.write = weak_write; nth = at; copies = 0;
    memset(&m, 0, sizeof m); m.sectors = 5; m.next = 1;
    int bad = model_boot(&m, &f);
    for (int i = 0; i < 300 && !bad; i++) {
        int before = copies, rc = model_append(&m);
        if (rc != NORLOG_OK) {
            if (!(at && before < at && copies >= at) || model_diff(&m)) bad = 1;    /* 只有寫壞的那一次可以拒收 */
            else if (model_append(&m) != NORLOG_OK) bad = 2;                        /* 再試一次就要成功 */
        }
        if (i % 8 == 7) for (uint32_t q = m.next - 8; q + 1 < m.next; q++) { bad |= norlog_delete(&m.ns, q, q); model_gone(&m, q); }
        if (!bad) bad = model_diff(&m);
    }
    if (!bad) bad = model_boot(&m, &f) || model_diff(&m) || f.misuse;
    nor_sim_free(&f);
    return bad;
}

int main(void)
{
    CHECK_AS(once(0) == 0 && copies > 30, "沒有寫壞時正常，有搬移");
    int total = copies, fails = 0;
    for (int at = 1; at <= total; at++) fails += once(at) != 0;
    CHECK_AS(fails == 0, "搬移的每一筆各寫壞一次");
    return 0;
}
