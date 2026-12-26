#ifndef RSET_H
#define RSET_H
#include <stdint.h>

/*
 * A set of sequence numbers kept as ascending, non-adjacent, inclusive ranges. When it overflows, the highest range is
 * dropped: forgetting is only safe where it means "do it once more", such as resending something already acknowledged.
 */
#define RSET_MAX 16u

typedef struct { uint32_t from, to; } range_t;
typedef struct { unsigned n; range_t r[RSET_MAX]; } rset_t;

void     rset_clear(rset_t *s);
void     rset_add(rset_t *s, uint32_t from, uint32_t to);     /* no-op if from > to */
int      rset_has(const rset_t *s, uint32_t q);
uint32_t rset_next_out(const rset_t *s, uint32_t q);          /* lowest number >= q not in the set, 0 if none */

#endif
