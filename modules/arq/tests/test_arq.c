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

static int test_empty_and_ack_idle(void)
{
    arq_t a; uint16_t mem[4]; uint16_t v = 7;
    make(&a, mem, 4u, t4, 4u);
    CHECK(arq_step(&a, 0u, ack_src, 0) == 0 && arq_count(&a) == 0u && !arq_waiting(&a));
    pending = 1;
    CHECK(arq_step(&a, 5u, ack_src, 0) == 0);                          /* an ACK while idle is consumed, changes nothing */
    pending = 0;
    CHECK(arq_dropped(&a) == 0u);
    CHECK(arq_push(&a, &v, FIFO_REJECT_NEW) == FIFO_OK);
    CHECK(arq_count(&a) == 1u);
    return 0;
}

static int test_ack_pops_and_sends_next(void)
{
    arq_t a; uint16_t mem[4]; uint16_t v;
    make(&a, mem, 4u, t4, 4u);
    v = 1; (void)arq_push(&a, &v, FIFO_REJECT_NEW);
    v = 2; (void)arq_push(&a, &v, FIFO_REJECT_NEW);
    CHECK(arq_step(&a, 0u, ack_src, 0) == 1);                          /* first item */
    CHECK(*(uint16_t *)arq_front(&a) == 1u && arq_waiting(&a));
    CHECK(arq_step(&a, 3u, ack_src, 0) == 0);                          /* still waiting */
    pending = 1;
    CHECK(arq_step(&a, 4u, ack_src, 0) == 1);                          /* ACK: pop, send item 2 */
    CHECK(*(uint16_t *)arq_front(&a) == 2u && arq_count(&a) == 1u);
    pending = 1;
    CHECK(arq_step(&a, 5u, ack_src, 0) == 0);                          /* ACK for item 2: removed, nothing next */
    CHECK(arq_count(&a) == 0u && !arq_waiting(&a));
    CHECK(arq_dropped(&a) == 0u);
    return 0;
}

static int test_timeout_schedule_and_giveup(void)
{
    arq_t a; uint16_t mem[4]; uint16_t v = 9;
    make(&a, mem, 4u, t4, 4u);
    (void)arq_push(&a, &v, FIFO_REJECT_NEW);
    CHECK(arq_step(&a, 0u, ack_src, 0) == 1);                          /* transmission 1, deadline 10 */
    CHECK(arq_step(&a, 9u, ack_src, 0) == 0);
    CHECK(arq_step(&a, 10u, ack_src, 0) == 1);                         /* resend 2, deadline 30 */
    CHECK(arq_step(&a, 29u, ack_src, 0) == 0);
    CHECK(arq_step(&a, 30u, ack_src, 0) == 1);                         /* resend 3, deadline 70 */
    CHECK(arq_step(&a, 70u, ack_src, 0) == 1);                         /* resend 4, deadline 150 */
    CHECK(arq_step(&a, 149u, ack_src, 0) == 0);
    CHECK(arq_step(&a, 150u, ack_src, 0) == 0);                        /* 4 sends done: give up */
    CHECK(arq_count(&a) == 0u && arq_dropped(&a) == 1u && !arq_waiting(&a));
    return 0;
}

static int test_fixed_timeout_and_next_after_giveup(void)
{
    arq_t a; uint16_t mem[4]; uint16_t v;
    static const uint16_t t[2] = { 5u, 5u };
    make(&a, mem, 4u, t, 2u);
    v = 1; (void)arq_push(&a, &v, FIFO_REJECT_NEW);
    v = 2; (void)arq_push(&a, &v, FIFO_REJECT_NEW);
    CHECK(arq_step(&a, 0u, ack_src, 0) == 1);
    CHECK(arq_step(&a, 5u, ack_src, 0) == 1);                          /* second and last send */
    CHECK(arq_step(&a, 10u, ack_src, 0) == 1);                         /* give up item 1, send item 2 */
    CHECK(*(uint16_t *)arq_front(&a) == 2u && arq_dropped(&a) == 1u);
    return 0;
}

static int test_reject_when_full(void)
{
    arq_t a; uint16_t mem[2]; uint16_t v;
    make(&a, mem, 2u, t4, 4u);
    v = 1; CHECK(arq_push(&a, &v, FIFO_REJECT_NEW) == FIFO_OK);
    v = 2; CHECK(arq_push(&a, &v, FIFO_REJECT_NEW) == FIFO_OK);
    v = 3; CHECK(arq_push(&a, &v, FIFO_REJECT_NEW) == FIFO_REJECTED);
    CHECK(arq_dropped(&a) == 1u && arq_count(&a) == 2u);
    CHECK(*(uint16_t *)arq_front(&a) == 1u);
    return 0;
}

static int test_evict_front_while_waiting(void)
{
    arq_t a; uint16_t mem[2]; uint16_t v;
    make(&a, mem, 2u, t4, 4u);
    v = 1; (void)arq_push(&a, &v, FIFO_EVICT_OLDEST);
    CHECK(arq_step(&a, 0u, ack_src, 0) == 1 && arq_waiting(&a));       /* item 1 in flight */
    v = 2; (void)arq_push(&a, &v, FIFO_EVICT_OLDEST);
    v = 3; CHECK(arq_push(&a, &v, FIFO_EVICT_OLDEST) == FIFO_EVICTED);
    CHECK(arq_dropped(&a) == 1u && !arq_waiting(&a));
    CHECK(arq_step(&a, 1u, ack_src, 0) == 1);                          /* the new front is sent at once */
    CHECK(*(uint16_t *)arq_front(&a) == 2u);
    return 0;
}

static int test_wraparound(void)
{
    arq_t a; uint16_t mem[1]; uint16_t v = 4;
    static const uint16_t t[1] = { 10u };
    make(&a, mem, 1u, t, 1u);
    (void)arq_push(&a, &v, FIFO_REJECT_NEW);
    CHECK(arq_step(&a, 0xFFFFFFF0u, ack_src, 0) == 1);                 /* deadline 0xFFFFFFFA */
    CHECK(arq_step(&a, 0xFFFFFFF9u, ack_src, 0) == 0);
    CHECK(arq_step(&a, 0x00000000u, ack_src, 0) == 0);                 /* crosses zero: deadline passed, given up */
    CHECK(arq_count(&a) == 0u && arq_dropped(&a) == 1u);      /* one send, so given up */
    return 0;
}

int main(void)
{
    if (test_empty_and_ack_idle()) return 1;
    if (test_ack_pops_and_sends_next()) return 1;
    if (test_timeout_schedule_and_giveup()) return 1;
    if (test_fixed_timeout_and_next_after_giveup()) return 1;
    if (test_reject_when_full()) return 1;
    if (test_evict_front_while_waiting()) return 1;
    if (test_wraparound()) return 1;
    return 0;
}
