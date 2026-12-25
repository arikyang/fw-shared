#include <stddef.h>
#include <stdint.h>
#include "arq.h"

void arq_init(arq_t *a, void *mem, size_t elem, unsigned cap, const uint16_t *timeout_ms, unsigned sends)
{
    fifo_init(&a->q, mem, elem, cap);
    a->timeout_ms = timeout_ms;
    a->sends = sends;
    a->sent = 0u;
    a->waiting = 0;
    a->deadline = 0u;
    a->dropped = 0u;
}

static void stop_waiting(arq_t *a)
{
    a->waiting = 0;
    a->sent = 0u;
}

fifo_result_t arq_push(arq_t *a, const void *item, fifo_policy_t when_full)
{
    fifo_result_t r = fifo_push(&a->q, item, when_full);

    if (r == FIFO_REJECTED) {
        a->dropped++;
    } else if (r == FIFO_EVICTED) {
        a->dropped++;
        if (a->waiting) stop_waiting(a);    /* the evicted front was the one awaiting its ACK */
    }
    return r;
}

static int transmit(arq_t *a, uint32_t now)
{
    a->deadline = now + a->timeout_ms[a->sent];
    a->sent++;
    a->waiting = 1;
    return 1;
}

static void pop_front(arq_t *a)
{
    fifo_pop(&a->q);
    stop_waiting(a);
}

int arq_step(arq_t *a, uint32_t now, arq_ack_fn ack_fn, void *ctx)
{
    int ack = ack_fn(ctx);          /* always consumed, so a stale ACK cannot wait for the next frame */

    if (a->waiting) {
        if (ack) {
            pop_front(a);
        } else if ((int32_t)(now - a->deadline) >= 0) {
            if (a->sent < a->sends) return transmit(a, now);
            a->dropped++;                   /* last transmission has timed out: give up */
            pop_front(a);
        }
    }
    if (!a->waiting && fifo_count(&a->q) > 0u) return transmit(a, now);
    return 0;
}

void *arq_front(arq_t *a)
{
    return fifo_front(&a->q);
}

unsigned arq_count(const arq_t *a)
{
    return fifo_count(&a->q);
}

int arq_waiting(const arq_t *a)
{
    return a->waiting;
}

uint32_t arq_dropped(const arq_t *a)
{
    return a->dropped;
}
