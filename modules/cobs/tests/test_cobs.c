/* 只在電腦上跑：一次收很多段，RAM 放不下 */
#include <string.h>
#include "check.h"
#include "crc16.h"
#include "cobs.h"

#define MAX 1040u
#define ENC COBS_ENC(MAX)

static uint64_t rng = 3;
static unsigned rnd(unsigned n) { rng = rng * 6364136223846793005ull + 1442695040888963407ull; return (unsigned)(rng >> 33) % n; }
static uint8_t rx_buf[ENC + 8];
static cobs_t rx;
static struct { uint8_t type; int n; uint8_t b[MAX]; } got[64];
static int n_got;
static void feed(const uint8_t *b, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        uint8_t t = 0xEE; const uint8_t *p = NULL;
        int k = cobs_byte(&rx, b[i], &t, &p);
        if (k < 0) continue;
        if (n_got < 64) { got[n_got].type = t; got[n_got].n = k; if (k) memcpy(got[n_got].b, p, (size_t)k); }
        n_got++;
    }
}
static void fresh(void) { rx = (cobs_t){ .buf = rx_buf, .max = MAX }; memset(rx_buf + ENC, 0x5A, 8); n_got = 0; }

int main(void)
{
    static uint8_t body[MAX + 1], out[ENC + 1], all[80000];
    int bad = 0;

    /* 固定的位元組：種類 2、內容 11 00 22，crc 用共用庫另外算 */
    static const uint8_t in[] = { 0x02, 0x11, 0x00, 0x22 };
    uint16_t crc = crc16_calc(&CRC16_CCITT_FALSE, in, 4);
    uint8_t want[] = { 0x03, 0x02, 0x11, 0x04, 0x22, (uint8_t)crc, (uint8_t)(crc >> 8), 0x00 };
    size_t n = cobs_put(out, ENC, 2, in + 1, 3);
    CHECK_AS(crc & 0xFF && crc >> 8 && n == sizeof want && !memcmp(out, want, n), "frame 的位元組固定");

    /* 各種長度和內容，來回相同；中間沒有 0 */
    static const unsigned len[] = { 0, 1, 2, 250, 251, 252, 253, 254, 255, 256, 505, 506, 507, 508, 509, 510, 762, 956, 1023, 1024 };
    for (unsigned i = 0; i < sizeof len / sizeof *len; i++) for (int k = 0; k < 4; k++) {
        for (unsigned j = 0; j < len[i]; j++) body[j] = (uint8_t)(k == 0 ? 0 : k == 1 ? 0xFF : k == 2 ? rnd(256) : rnd(3));
        memset(out, 0x5A, sizeof out);
        n = cobs_put(out, ENC, (uint8_t)(k * 77), body, len[i]);
        bad += n == 0 || n > ENC || out[ENC] != 0x5A || out[n - 1] || (n > 1 && memchr(out, 0, n - 1));
        fresh(); feed(out, n);
        bad += n_got != 1 || got[0].type != (uint8_t)(k * 77) || got[0].n != (int)len[i] || memcmp(got[0].b, body, len[i]);
    }
    printf("  0～1024 位元組，編碼再解碼都相同：不對 %d\n", bad); CHECK_AS(!bad, "0～1024 位元組，編碼再解碼都相同");
    CHECK_AS(!cobs_put(out, ENC, 1, body, MAX + 1), "太長不收");

    /* 隨機壞掉：每個 frame 都有編號，收到的內容一定對；沒被碰到、前面也沒壞的一定收到 */
    int lost = 0, wrong = 0, sent = 0;
    for (int round = 0; round < 300; round++) {
        size_t at = 0, end[40]; unsigned k = 1 + rnd(39); uint8_t hurt[41] = { 0 };
        for (unsigned i = 0; i < k; i++) {
            unsigned m = 4 + rnd(rnd(4) ? 200 : 1000);
            for (unsigned j = 0; j < m; j++) body[j] = (uint8_t)(j * 7 + i * 31 + (unsigned)round);
            body[0] = (uint8_t)i; body[1] = (uint8_t)round; body[2] = (uint8_t)m; body[3] = (uint8_t)(m >> 8);
            at += cobs_put(all + at, sizeof all - at, (uint8_t)i, body, m); end[i] = at;
        }
        for (unsigned e = rnd(6); e; e--) {
            size_t x = rnd((unsigned)at); unsigned i = 0;
            while (end[i] <= x) i++;
            hurt[i] = 1; if (x == end[i] - 1) hurt[i + 1] = 1;          /* 分隔的 0 壞掉，兩個黏在一起 */
            all[x] ^= (uint8_t)(1 + rnd(255));
        }
        fresh(); feed(all, at);
        uint8_t seen[41] = { 0 };
        for (int g = 0; g < n_got && g < 64; g++) {
            unsigned i = got[g].b[0], m = got[g].b[2] | got[g].b[3] << 8; int ok = got[g].n >= 4 && i < k && got[g].type == i && (int)m == got[g].n && got[g].b[1] == (uint8_t)round;
            for (unsigned j = 4; ok && j < m; j++) ok = got[g].b[j] == (uint8_t)(j * 7 + i * 31 + (unsigned)round);
            wrong += !ok; if (ok) seen[i] = 1;
        }
        for (unsigned i = 0; i < k; i++) { sent++; lost += !hurt[i] && !seen[i]; }
    }
    printf("  壞掉的不會當成好的：%d\n", wrong); CHECK_AS(!wrong, "壞掉的不會當成好的");
    printf("  沒壞的都收得到：%d 個裡少了 %d\n", sent, lost); CHECK_AS(sent > 1000 && !lost, "沒壞的都收得到");

    /* 從中間開始聽、一直沒有 0、亂七八糟 */
    n = cobs_put(out, ENC, 9, "hello", 5);
    fresh(); feed(out + 3, n - 3); feed(out, n);
    CHECK_AS(n_got == 1 && got[0].n == 5, "從中間開始聽，下一個就對齊");
    fresh(); for (int i = 0; i < 5000; i++) feed((const uint8_t *)"\x01", 1);
    feed((const uint8_t *)"", 1); feed(out, n);
    CHECK_AS(n_got == 1, "太長的丟掉，下一個照收");
    fresh(); for (int i = 0; i < 300000; i++) { uint8_t c = (uint8_t)(rnd(8) ? rnd(256) : 0); feed(&c, 1); }
    printf("  雜訊幾乎不會被當成 frame：%d\n", n_got); CHECK_AS(n_got < 20, "雜訊幾乎不會被當成 frame");
    for (int i = 0; i < 9; i++) feed((const uint8_t *)"", 1);
    fresh(); feed(out, n); CHECK(n_got == 1);

    /* The bounds are the caller's: too small a buffer is refused, a body over max is not delivered, nothing is written past the end */
    int over = 0;
    for (unsigned len2 = 0; len2 < 1030; len2++) {
        memset(body, (int)(len2 % 3), len2);
        over += cobs_put(out, COBS_ENC(len2) - 1u, 1, body, len2) != 0;
        n = cobs_put(out, COBS_ENC(len2), 1, body, len2);
        over += !n || n > COBS_ENC(len2);
        rx = (cobs_t){ .buf = rx_buf, .max = len2 }; memset(rx_buf + COBS_ENC(len2), 0x5A, 8); n_got = 0; feed(out, n);
        over += n_got != 1 || got[0].n != (int)len2;
        if (len2) { rx = (cobs_t){ .buf = rx_buf, .max = len2 - 1 }; memset(rx_buf + COBS_ENC(len2 - 1), 0x5A, 8); n_got = 0; feed(out, n); over += n_got != 0;
                    for (unsigned j = 0; j < 8; j++) over += rx_buf[COBS_ENC(len2 - 1) + j] != 0x5A; }
    }
    CHECK_AS(!over, "緩衝區剛好夠就能用，少一個位元組就拒絕，不會寫到外面");
    return 0;
}
