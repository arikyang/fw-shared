#include "rset.h"

void rset_clear(rset_t *s) { s->n = 0; }

int rset_has(const rset_t *s, uint32_t q)
{
    for (unsigned i = 0; i < s->n; i++) {
        if (q < s->r[i].from) return 0;
        if (q <= s->r[i].to) return 1;
    }
    return 0;
}

uint32_t rset_next_out(const rset_t *s, uint32_t q)
{
    for (unsigned i = 0; i < s->n; i++) {
        if (q < s->r[i].from) return q;
        if (q <= s->r[i].to) {
            if (s->r[i].to == UINT32_MAX) return 0;
            q = s->r[i].to + 1u;
        }
    }
    return q;
}

void rset_add(rset_t *s, uint32_t from, uint32_t to)
{
    range_t tmp[RSET_MAX + 1u];
    unsigned n = 0, i = 0;
    if (from > to) return;
    while (i < s->n && s->r[i].to != UINT32_MAX && s->r[i].to + 1u < from)
        tmp[n++] = s->r[i++];
    while (i < s->n && (to == UINT32_MAX || s->r[i].from <= to + (to != UINT32_MAX))) {
        if (s->r[i].from < from) from = s->r[i].from;
        if (s->r[i].to > to) to = s->r[i].to;
        i++;
    }
    tmp[n++] = (range_t){ from, to };
    while (i < s->n) tmp[n++] = s->r[i++];
    if (n > RSET_MAX) n = RSET_MAX;
    s->n = n;
    for (i = 0; i < n; i++) s->r[i] = tmp[i];
}
