#include <stdio.h>
#include <stdint.h>
#include "fifo.h"

#include "check.h"

static uint16_t smem[3];
static fifo_t sfifo = FIFO_STATIC_INIT(smem, sizeof smem[0], 3u);

int main(void)
{
    uint16_t mem[3];
    fifo_t f;
    uint16_t v;

    fifo_init(&f, mem, sizeof mem[0], 3u);
    CHECK(fifo_front(&f) == NULL && fifo_count(&f) == 0u);
    fifo_pop(&f);                                         /* no-op on empty */
    CHECK(fifo_count(&f) == 0u);

    v = 1; CHECK(fifo_push(&f, &v, FIFO_REJECT_NEW) == FIFO_OK);
    v = 2; CHECK(fifo_push(&f, &v, FIFO_REJECT_NEW) == FIFO_OK);
    v = 3; CHECK(fifo_push(&f, &v, FIFO_REJECT_NEW) == FIFO_OK);
    CHECK(fifo_count(&f) == 3u);

    /* reject policy keeps the existing items */
    v = 4; CHECK(fifo_push(&f, &v, FIFO_REJECT_NEW) == FIFO_REJECTED);
    CHECK(fifo_count(&f) == 3u);
    CHECK(*(uint16_t *)fifo_front(&f) == 1u);

    /* evict policy drops the oldest and keeps the order of the rest */
    v = 5; CHECK(fifo_push(&f, &v, FIFO_EVICT_OLDEST) == FIFO_EVICTED);
    CHECK(fifo_count(&f) == 3u);
    CHECK(*(uint16_t *)fifo_front(&f) == 2u);
    fifo_pop(&f); CHECK(*(uint16_t *)fifo_front(&f) == 3u);
    fifo_pop(&f); CHECK(*(uint16_t *)fifo_front(&f) == 5u);
    fifo_pop(&f); CHECK(fifo_front(&f) == NULL);

    /* many wrap-arounds through the static initializer */
    for (uint16_t i = 0; i < 100u; i++) {
        if (fifo_count(&sfifo) == 3u) {
            CHECK(*(uint16_t *)fifo_front(&sfifo) == (uint16_t)(i - 3u));
            fifo_pop(&sfifo);
        }
        v = i;
        CHECK(fifo_push(&sfifo, &v, FIFO_REJECT_NEW) == FIFO_OK);
    }
    CHECK(fifo_count(&sfifo) == 3u);
    CHECK(*(uint16_t *)fifo_front(&sfifo) == 97u);

    /* zero capacity never stores */
    fifo_t z;
    fifo_init(&z, mem, sizeof mem[0], 0u);
    v = 9; CHECK(fifo_push(&z, &v, FIFO_EVICT_OLDEST) == FIFO_REJECTED);
    return 0;
}
