/* 假的 SPI NOR：寫入只能 1 變 0，可以在任何一次寫入或抹除途中斷電。 */
#ifndef NOR_SIM_H
#define NOR_SIM_H
#include <setjmp.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "norlog.h"

typedef struct {
    nor_t    nor;           /* 交給 norlog_init */
    uint8_t *mem;
    uint32_t size;
    uint8_t *weak;          /* 每個 sector：抹到一半，還沒重新抹除 */
    uint32_t *erases;
    long     ops;           /* 寫入與抹除的總次數 */
    long     cut;           /* 第幾次操作途中斷電，0 表示不斷電 */
    long     fail;          /* 第幾次操作回報失敗（沒有寫進去），0 表示不會 */
    long     more;          /* fail 之後緊接著再失敗幾次 */
    int      torn;          /* fail 的那一次其實寫了，但回報失敗。1：寫了一部分，2：整筆，
                               3：整筆，但接著的 more 次都沒寫進去 */
    long     reads, fail_read;      /* 讀取次數、第幾次讀取回報失敗 */
    uint64_t read_bytes;
    uint64_t rng;
    jmp_buf  off;           /* 斷電時跳回這裡 */
    uint32_t misuse;        /* 把 0 寫成 1、寫到抹一半的 sector、超出範圍、沒對齊的抹除 */
} nor_sim_t;

static inline uint32_t nor_sim_rand(nor_sim_t *s)
{
    s->rng = s->rng * 6364136223846793005ull + 1442695040888963407ull;
    return (uint32_t)(s->rng >> 33);
}

static inline int bad_range(nor_sim_t *s, uint32_t off, size_t n)
{
    if (off <= s->size && n <= s->size - off) return 0;
    s->misuse++;
    return 1;
}

static inline int rd(void *ctx, uint32_t off, void *buf, size_t n)
{
    nor_sim_t *s = ctx;
    if (bad_range(s, off, n)) return -1;
    s->read_bytes += n;
    if (++s->reads == s->fail_read) return -1;
    memcpy(buf, s->mem + off, n);
    return 0;
}

static inline int wr(void *ctx, uint32_t off, const void *buf, size_t n)
{
    nor_sim_t *s = ctx;
    const uint8_t *b = buf;
    if (bad_range(s, off, n)) return -1;
    s->ops++;
    int fail = s->fail && s->ops >= s->fail && s->ops <= s->fail + s->more;
    if (fail && (!s->torn || (s->torn == 3 && s->ops > s->fail))) return -1;
    size_t whole = s->ops == s->cut || (fail && s->torn == 1) ? nor_sim_rand(s) % (n + 1) : n;
    for (size_t i = 0; i < n; i++) {
        uint8_t *c = &s->mem[off + i];
        if (s->weak[(off + i) / NORLOG_SECTOR]) { s->misuse++; s->weak[(off + i) / NORLOG_SECTOR] = 0; }
        if (b[i] & ~*c) s->misuse++;
        if (i < whole) *c &= b[i];
        else if (i == whole) *c &= b[i] | (uint8_t)nor_sim_rand(s);     /* 這個位元組只寫好一部分位元 */
    }
    if (s->ops == s->cut) longjmp(s->off, 1);
    return fail ? -1 : 0;
}

static inline int er(void *ctx, uint32_t off)
{
    nor_sim_t *s = ctx;
    if (off % NORLOG_SECTOR) { s->misuse++; return -1; }
    if (bad_range(s, off, NORLOG_SECTOR)) return -1;
    s->ops++;
    if (s->fail && s->ops >= s->fail && s->ops <= s->fail + s->more) return -1;
    if (s->ops == s->cut) {
        /* 抹到一半：可能看起來全空白，也可能部分位元還沒翻回 1 */
        int mode = nor_sim_rand(s) % 3;
        for (uint32_t i = 0; i < NORLOG_SECTOR; i++)
            s->mem[off + i] = mode == 0 ? 0xFF : s->mem[off + i] | (mode == 1 ? (uint8_t)nor_sim_rand(s) : 0);
        s->weak[off / NORLOG_SECTOR] = 1;
        longjmp(s->off, 1);
    }
    memset(s->mem + off, 0xFF, NORLOG_SECTOR);
    s->weak[off / NORLOG_SECTOR] = 0;
    s->erases[off / NORLOG_SECTOR]++;
    return 0;
}

static inline void nor_sim_init(nor_sim_t *s, uint32_t size, uint64_t seed)
{
    memset(s, 0, sizeof *s);
    s->nor = (nor_t){ rd, wr, er, s };
    s->size = size;
    s->rng = seed * 2654435761u + 1;
    s->mem = malloc(size);
    for (uint32_t i = 0; i < size; i++) s->mem[i] = 0xFF;
    s->weak = calloc(size / NORLOG_SECTOR, 1);
    s->erases = calloc(size / NORLOG_SECTOR, sizeof *s->erases);
}

static inline void nor_sim_free(nor_sim_t *s) { free(s->mem); free(s->weak); free(s->erases); }

/* 執行 stmt，途中斷電就回傳 1。stmt 裡不能改區域變數（除非是 volatile），其他變數不受 longjmp 影響，所以關掉這個警告 */
#pragma GCC diagnostic ignored "-Wclobbered"
#define NOR_CUT(s, stmt) (setjmp((s)->off) ? 1 : ((void)(stmt), 0))
#endif
