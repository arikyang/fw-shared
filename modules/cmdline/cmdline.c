#include <string.h>
#include "cmdline.h"

void cmdline_init(cmdline_t *c, char *buf, size_t cap, unsigned flags)
{
    c->buf = buf;
    c->cap = cap;
    c->count = 0u;
    c->flags = flags;
    c->overflow = 0u;
}

cmdline_event_t cmdline_put(cmdline_t *c, uint8_t ch, size_t *len)
{
    int sticky = (c->flags & CMDLINE_STICKY_OVERFLOW) != 0u;

    if (ch == '\r' || ch == '\n') {
        cmdline_event_t ev;
        if (c->overflow || c->count > c->cap) {
            ev = CMDLINE_TOOLONG;
        } else if (c->count > 0u) {
            *len = c->count;
            ev = CMDLINE_LINE;
        } else {
            ev = CMDLINE_NONE;
        }
        c->count = 0u;
        c->overflow = 0u;
        return ev;
    }
    if (ch == 0x08u || ch == 0x7Fu) {
        if (sticky && c->overflow) return CMDLINE_NONE;
        if (c->count > 0u) c->count--;
        return CMDLINE_NONE;
    }
    if (ch == 0u && (c->flags & CMDLINE_SKIP_NUL) != 0u) return CMDLINE_NONE;

    if (sticky) {
        if (c->overflow) return CMDLINE_NONE;
        if (c->count == c->cap) {
            c->overflow = 1u;
            c->count = 0u;
            return CMDLINE_NONE;
        }
        c->buf[c->count++] = (char)ch;
        return CMDLINE_NONE;
    }
    if (c->count < c->cap) c->buf[c->count] = (char)ch;
    c->count++;
    return CMDLINE_NONE;
}

size_t cmdline_tokenize(const char *s, size_t n, cmdline_tok_t *t, size_t max)
{
    size_t cnt = 0, i = 0;
    while (i < n) {
        while (i < n && (s[i] == ' ' || s[i] == '\t')) i++;
        if (i >= n) break;
        size_t start = i;
        while (i < n && s[i] != ' ' && s[i] != '\t') i++;
        if (cnt < max) {
            t[cnt].p = s + start;
            t[cnt].n = i - start;
        }
        cnt++;
    }
    return cnt;
}

int cmdline_is_word(const cmdline_tok_t *t, const char *word)
{
    size_t n = strlen(word);
    return t->n == n && memcmp(t->p, word, n) == 0;
}

int cmdline_parse_num(const char *s, size_t n, unsigned flags, uint32_t *mag, int *negative)
{
    uint32_t base = 10u, v = 0u;
    int sat = 0, neg = 0;
    size_t i = 0;

    if ((flags & CMDLINE_NUM_SIGN) && n >= 1u && (s[0] == '+' || s[0] == '-')) {
        neg = (s[0] == '-');
        i = 1u;
    }
    if ((flags & CMDLINE_NUM_HEX) && n - i >= 2u && s[i] == '0' && (s[i + 1u] == 'x' || s[i + 1u] == 'X')) {
        base = 16u;
        i += 2u;
    }
    if (i >= n) return -1;

    for (; i < n; i++) {
        char c = s[i];
        uint32_t d;
        if (c >= '0' && c <= '9') {
            d = (uint32_t)(c - '0');
        } else if (base == 16u && c >= 'a' && c <= 'f') {
            d = (uint32_t)(c - 'a' + 10);
        } else if (base == 16u && c >= 'A' && c <= 'F') {
            d = (uint32_t)(c - 'A' + 10);
        } else {
            return -1;
        }
        if (!sat) {
            if (v > (0xFFFFFFFFu - d) / base) sat = 1;
            else v = v * base + d;
        }
    }
    *mag = sat ? 0xFFFFFFFFu : v;
    *negative = neg;
    return 0;
}
