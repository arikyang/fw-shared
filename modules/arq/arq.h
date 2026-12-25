#ifndef ARQ_H
#define ARQ_H
#include <stddef.h>
#include <stdint.h>
#include "fifo.h"

/*
 * Stop-and-wait sender over a bounded queue. Only the front item is in flight.
 * Each transmission of the front waits timeout_ms[k] for an ACK, where k counts the
 * transmissions of that item so far (0 for the first). After `sends` transmissions without
 * an ACK the item is dropped. Every dropped item, whether refused or evicted on push or
 * given up here, is counted in arq_dropped().
 * The module decides only when to transmit. The caller builds and sends the frame, and
 * supplies the ACK flag.
 */
typedef struct {
    fifo_t          q;
    const uint16_t *timeout_ms;  /* at least `sends` entries */
    unsigned        sends;       /* transmissions per item, at least 1 */
    unsigned        sent;        /* transmissions of the front so far */
    int             waiting;     /* the front was sent and awaits its ACK */
    uint32_t        deadline;
    uint32_t        dropped;
} arq_t;

void          arq_init(arq_t *a, void *mem, size_t elem, unsigned cap, const uint16_t *timeout_ms, unsigned sends);
/* Queues an item. A full queue follows when_full: FIFO_REJECT_NEW refuses it, FIFO_EVICT_OLDEST
 * drops the front. Either way the drop is counted. Evicting the item awaiting its ACK makes
 * the next item the front, sent at the next arq_step(). */
fifo_result_t arq_push(arq_t *a, const void *item, fifo_policy_t when_full);
/* Reads the ACK source: returns 1 once after an ACK arrived, then 0 (a one-shot flag).
 * arq calls it on every arq_step(), so an ACK that arrives while idle is consumed then
 * and cannot be taken for a later frame. */
typedef int (*arq_ack_fn)(void *ctx);
/* Call once per main-loop pass. Returns 1 when the front must be transmitted now (read it
 * with arq_front). */
int           arq_step(arq_t *a, uint32_t now, arq_ack_fn ack_fn, void *ctx);
void         *arq_front(arq_t *a);       /* valid until the next arq_step() or arq_push() */
unsigned      arq_count(const arq_t *a);
int           arq_waiting(const arq_t *a);
uint32_t      arq_dropped(const arq_t *a);

#endif
