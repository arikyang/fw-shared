#ifndef FIFO_H
#define FIFO_H
#include <stddef.h>
#include <stdint.h>

/* Ring buffer of fixed-size items. The caller supplies the storage (cap * elem bytes). */
typedef struct {
    uint8_t *mem;
    size_t   elem;
    unsigned cap;
    unsigned head;
    unsigned count;
} fifo_t;

typedef enum {
    FIFO_REJECT_NEW,    /* full: the new item is refused */
    FIFO_EVICT_OLDEST   /* full: the oldest item is removed to make room */
} fifo_policy_t;

typedef enum {
    FIFO_OK,            /* stored, nothing lost */
    FIFO_EVICTED,       /* stored, the oldest item was removed */
    FIFO_REJECTED       /* not stored */
} fifo_result_t;

#define FIFO_STATIC_INIT(mem_, elem_, cap_) { .mem = (uint8_t *)(mem_), .elem = (elem_), .cap = (cap_), .head = 0u, .count = 0u }

void          fifo_init(fifo_t *f, void *mem, size_t elem, unsigned cap);
fifo_result_t fifo_push(fifo_t *f, const void *item, fifo_policy_t when_full);
void         *fifo_front(fifo_t *f);   /* oldest item, NULL if empty; valid until the next pop */
void          fifo_pop(fifo_t *f);     /* removes the oldest item; no-op if empty */
unsigned      fifo_count(const fifo_t *f);

#endif
