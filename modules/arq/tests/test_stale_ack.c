#include <stdio.h>
#include <string.h>
#include "arq.h"

#include "check.h"

static int pending;                       /* the ACK source: a one-shot flag */
static int ack_src(void *ctx) { int a = pending; (void)ctx; pending = 0; return a; }

static const uint16_t t4[4] = { 10u, 20u, 40u, 80u };

static void make(arq_t *a, uint16_t *mem, unsigned cap, const uint16_t *t, unsigned sends)
{
    arq_init(a, mem, sizeof mem[0], cap, t, sends);
}

int main(void)
{
    arq_t a; uint16_t mem[4]; uint16_t v;
    make(&a, mem, 4u, t4, 4u);
    pending = 1;                                              /* a late ACK arrives while idle */
    CHECK(arq_step(&a, 0u, ack_src, 0) == 0);
    CHECK(pending == 0);                                      /* read even while idle */
    v = 5; (void)arq_push(&a, &v, FIFO_REJECT_NEW);
    CHECK(arq_step(&a, 1u, ack_src, 0) == 1);                 /* the new item is sent */
    CHECK(arq_step(&a, 2u, ack_src, 0) == 0);                 /* the stale ACK must not confirm it */
    CHECK(arq_waiting(&a) && arq_count(&a) == 1u);
    return 0;
}

