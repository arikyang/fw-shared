#include <string.h>
#include "fifo.h"

void fifo_init(fifo_t *f, void *mem, size_t elem, unsigned cap)
{
    f->mem = (uint8_t *)mem;
    f->elem = elem;
    f->cap = cap;
    f->head = 0u;
    f->count = 0u;
}

static uint8_t *slot(fifo_t *f, unsigned i)
{
    return f->mem + (size_t)i * f->elem;
}

fifo_result_t fifo_push(fifo_t *f, const void *item, fifo_policy_t when_full)
{
    fifo_result_t result = FIFO_OK;

    if (f->cap == 0u) return FIFO_REJECTED;
    if (f->count == f->cap) {
        if (when_full == FIFO_REJECT_NEW) return FIFO_REJECTED;
        f->head = (f->head + 1u) % f->cap;
        f->count--;
        result = FIFO_EVICTED;
    }
    memcpy(slot(f, (f->head + f->count) % f->cap), item, f->elem);
    f->count++;
    return result;
}

void *fifo_front(fifo_t *f)
{
    return f->count > 0u ? slot(f, f->head) : NULL;
}

void fifo_pop(fifo_t *f)
{
    if (f->count == 0u) return;
    f->head = (f->head + 1u) % f->cap;
    f->count--;
}

unsigned fifo_count(const fifo_t *f)
{
    return f->count;
}
