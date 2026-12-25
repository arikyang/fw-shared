#include <stdio.h>
#include <string.h>
#include "cmdline.h"

#include "check.h"

/* Feeds a string; returns the last event and the length of the last line seen. */
static cmdline_event_t feed(cmdline_t *c, const char *s, size_t *len_out, int *lines)
{
    cmdline_event_t last = CMDLINE_NONE;
    for (; *s; s++) {
        size_t n = 0;
        cmdline_event_t ev = cmdline_put(c, (uint8_t)*s, &n);
        if (ev == CMDLINE_LINE) {
            if (len_out) *len_out = n;
            if (lines) (*lines)++;
        }
        if (ev != CMDLINE_NONE) last = ev;
    }
    return last;
}

/* Feeds exactly n bytes (for input that contains NUL). */
static cmdline_event_t feedn(cmdline_t *c, const char *s, size_t n, size_t *len_out)
{
    cmdline_event_t last = CMDLINE_NONE;
    for (size_t i = 0; i < n; i++) {
        size_t len = 0;
        cmdline_event_t ev = cmdline_put(c, (uint8_t)s[i], &len);
        if (ev == CMDLINE_LINE && len_out) *len_out = len;
        if (ev != CMDLINE_NONE) last = ev;
    }
    return last;
}

static int test_counted(void)
{
    char buf[3];
    cmdline_t c;
    size_t n = 0;
    cmdline_init(&c, buf, sizeof buf, 0u);

    CHECK(feed(&c, "abc\n", &n, NULL) == CMDLINE_LINE && n == 3u && memcmp(buf, "abc", 3) == 0);
    CHECK(feed(&c, "\r\n", NULL, NULL) == CMDLINE_NONE);           /* empty line ignored, CRLF tail too */
    CHECK(feed(&c, "abcd\n", NULL, NULL) == CMDLINE_TOOLONG);      /* 4 > cap 3 */

    /* counted mode: backspace can bring an overlong line back within the limit */
    CHECK(feed(&c, "abcde\x08\x08", NULL, NULL) == CMDLINE_NONE);
    CHECK(feed(&c, "\n", &n, NULL) == CMDLINE_LINE && n == 3u && memcmp(buf, "abc", 3) == 0);

    /* backspace on empty is ignored */
    CHECK(feed(&c, "\x08\x7F", NULL, NULL) == CMDLINE_NONE);
    CHECK(feed(&c, "x\x7F" "yz\n", &n, NULL) == CMDLINE_LINE && n == 2u && memcmp(buf, "yz", 2) == 0);

    /* NUL is an ordinary character in counted mode without SKIP_NUL */
    CHECK(feedn(&c, "a\0b\n", 4, &n) == CMDLINE_LINE && n == 3u && buf[1] == '\0');
    return 0;
}

static int test_sticky(void)
{
    char buf[3];
    cmdline_t c;
    size_t n = 0;
    cmdline_init(&c, buf, sizeof buf, CMDLINE_STICKY_OVERFLOW | CMDLINE_SKIP_NUL);

    CHECK(feed(&c, "abc\n", &n, NULL) == CMDLINE_LINE && n == 3u);
    CHECK(feed(&c, "abcd\n", NULL, NULL) == CMDLINE_TOOLONG);

    /* sticky: backspace is ignored once overflowed, so the line stays too long */
    CHECK(feed(&c, "abcde\x08\x08\n", NULL, NULL) == CMDLINE_TOOLONG);

    /* the flag clears at the line end */
    CHECK(feed(&c, "ok\n", &n, NULL) == CMDLINE_LINE && n == 2u && memcmp(buf, "ok", 2) == 0);

    /* a line of exactly cap characters with a backspace in the middle is fine */
    CHECK(feed(&c, "ab\x08" "cd\n", &n, NULL) == CMDLINE_LINE && n == 3u && memcmp(buf, "acd", 3) == 0);
    CHECK(feed(&c, "xy\x08z\n", &n, NULL) == CMDLINE_LINE && n == 2u && memcmp(buf, "xz", 2) == 0);

    /* NUL bytes are dropped and do not count */
    CHECK(feedn(&c, "a\0b\0c\n", 6, &n) == CMDLINE_LINE && n == 3u && memcmp(buf, "abc", 3) == 0);
    return 0;
}

static int test_tokens(void)
{
    cmdline_tok_t t[2];
    const char *s = "  set \t interval   12 ";
    size_t n = strlen(s);
    CHECK(cmdline_tokenize(s, n, t, 2u) == 3u);
    CHECK(t[0].n == 3u && memcmp(t[0].p, "set", 3) == 0);
    CHECK(cmdline_is_word(&t[0], "set"));
    CHECK(!cmdline_is_word(&t[0], "se"));
    CHECK(t[1].n == 8u && memcmp(t[1].p, "interval", 8) == 0);
    CHECK(cmdline_tokenize("", 0, t, 2u) == 0u);
    CHECK(cmdline_tokenize("   \t ", 5, t, 2u) == 0u);
    return 0;
}

static int parse(const char *s, unsigned flags, uint32_t *mag, int *neg)
{
    return cmdline_parse_num(s, strlen(s), flags, mag, neg);
}

static int test_numbers(void)
{
    uint32_t m = 0;
    int neg = 0;

    CHECK(parse("1000", 0u, &m, &neg) == 0 && m == 1000u && !neg);
    CHECK(parse("007", 0u, &m, &neg) == 0 && m == 7u);
    CHECK(parse("-5", 0u, &m, &neg) != 0);                       /* no sign without the flag */
    CHECK(parse("0x10", 0u, &m, &neg) != 0);                     /* no hex without the flag */

    CHECK(parse("0xABC", CMDLINE_NUM_HEX, &m, &neg) == 0 && m == 0xABCu);
    CHECK(parse("0X1f", CMDLINE_NUM_HEX, &m, &neg) == 0 && m == 0x1Fu);
    CHECK(parse("0x", CMDLINE_NUM_HEX, &m, &neg) != 0);
    CHECK(parse("0xG", CMDLINE_NUM_HEX, &m, &neg) != 0);
    CHECK(parse("+5", CMDLINE_NUM_HEX, &m, &neg) != 0);

    CHECK(parse("-12", CMDLINE_NUM_SIGN, &m, &neg) == 0 && m == 12u && neg);
    CHECK(parse("+12", CMDLINE_NUM_SIGN, &m, &neg) == 0 && m == 12u && !neg);
    CHECK(parse("-0", CMDLINE_NUM_SIGN, &m, &neg) == 0 && m == 0u && neg);
    CHECK(parse("+", CMDLINE_NUM_SIGN, &m, &neg) != 0);
    CHECK(parse("-", CMDLINE_NUM_SIGN, &m, &neg) != 0);
    CHECK(parse("12abc", CMDLINE_NUM_SIGN, &m, &neg) != 0);
    CHECK(parse("+-1", CMDLINE_NUM_SIGN, &m, &neg) != 0);

    CHECK(parse("4294967295", 0u, &m, &neg) == 0 && m == 0xFFFFFFFFu);
    CHECK(parse("99999999999999999999999", 0u, &m, &neg) == 0 && m == 0xFFFFFFFFu);
    CHECK(parse("0xFFFFFFFF", CMDLINE_NUM_HEX, &m, &neg) == 0 && m == 0xFFFFFFFFu);
    CHECK(parse("0x100000000", CMDLINE_NUM_HEX, &m, &neg) == 0 && m == 0xFFFFFFFFu);
    return 0;
}

int main(void)
{
    if (test_counted()) return 1;
    if (test_sticky()) return 1;
    if (test_tokens()) return 1;
    if (test_numbers()) return 1;
    return 0;
}
