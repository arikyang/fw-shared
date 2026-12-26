/* 對照組：用最簡單的陣列記住「應該還在的資料」，再和 norlog 逐筆比對。 */
#ifndef NORLOG_MODEL_H
#define NORLOG_MODEL_H
#include <string.h>
#include "bytepack.h"
#include "check.h"
#include "nor_sim.h"

#define MODEL_MAX 60000u
/* 紀錄長度與序號位置可以換。預設用短的，每一步都斷電一次的測試才跑得快 */
static norlog_cfg_t model_cfg = { 0x474F4C4Eu, 32, 4 };
#define MODEL_LEN (model_cfg.rec_len)

typedef struct {
    norlog_t    ns;
    norlog_sector_t tab[64];
    uint16_t    sectors;
    uint8_t     keep[MODEL_MAX];    /* 這個 seq 還要留 */
    uint32_t    next, src, live;
} model_t;

/* 內容由序號決定，所以讀回來可以直接核對 */
static void model_rec(uint32_t seq, uint8_t *out)
{
    for (unsigned i = 0; i < MODEL_LEN; i++) out[i] = (uint8_t)(seq * 31u + i * 7u + (seq >> 8));
    bytes_put_le(out + model_cfg.seq_at, seq, 4);
}

static inline uint32_t model_src(uint32_t seq) { return seq * 3u; }

/* 目前的內容和對照組完全相同就回傳 0，否則回傳第幾種不同 */
static inline int model_diff(model_t *m)
{
    uint8_t got[NORLOG_REC_MAX], want[NORLOG_REC_MAX];
    uint32_t q = 1, n = 0;
    if (m->ns.next_seq != m->next) return 1;
    if (m->ns.cursor != m->src) return 2;
    if (m->ns.live != m->live) return 3;
    for (uint32_t i = 1; i < m->next; i++) {
        if (!m->keep[i]) continue;
        uint32_t f = norlog_find(&m->ns, q, got);
        if (f != i) return 4;
        model_rec(i, want);
        if (memcmp(got, want, MODEL_LEN)) return 5;
        q = i + 1; n++;
    }
    if (norlog_find(&m->ns, q, NULL) != 0) return 6;
    return n == m->live ? 0 : 7;
}

static inline int model_boot(model_t *m, nor_sim_t *f)
{
    memset(&m->ns, 0xA5, sizeof m->ns);
    memset(m->tab, 0xA5, sizeof m->tab);
    return norlog_init(&m->ns, &f->nor, &model_cfg, 0, m->sectors, m->tab);
}

static inline void model_added(model_t *m) { m->keep[m->next] = 1; m->live++; m->src = model_src(m->next); m->next++; }
static inline void model_gone(model_t *m, uint32_t q) { if (m->keep[q]) { m->keep[q] = 0; m->live--; } }

static inline int model_append(model_t *m)
{
    uint8_t r[NORLOG_REC_MAX];
    model_rec(m->next, r);
    int rc = norlog_append(&m->ns, r, model_src(m->next));
    if (rc == NORLOG_OK) model_added(m);
    return rc;
}

static inline void model_start(model_t *m, nor_sim_t *f, uint16_t sectors, uint64_t seed)
{
    memset(m, 0, sizeof *m);
    m->sectors = sectors; m->next = 1;
    nor_sim_init(f, sectors * NORLOG_SECTOR, seed);
    CHECK_AS(model_boot(m, f) == 0 && model_diff(m) == 0, "seed %u 空白 flash 開機", (unsigned)seed);
}
#endif
