#ifndef PERIODIC_H
#define PERIODIC_H
#include <stdint.h>

/*
 * Time base helpers for millisecond clocks that wrap at 2^32. Header-only (static inline).
 * The due functions return 1 at most once per call and advance their state only when they return 1.
 */
typedef struct {
    uint32_t t;
} periodic_t;

/* Grid timer: events fall at start + period, start + 2*period, ... A late caller
 * gets one event per call until it has caught up (no burst, no drift). */
static inline void periodic_grid_start(periodic_t *p, uint32_t now, uint32_t period)
{
    p->t = now + period;
}

static inline int periodic_grid_due(periodic_t *p, uint32_t now, uint32_t period)
{
    if ((int32_t)(now - p->t) < 0) return 0;
    p->t += period;
    return 1;
}

/* Rearm timer: the first event is one period after the start, and each later event
 * is one period after the previous event actually happened. */
static inline void periodic_rearm_start(periodic_t *p, uint32_t now)
{
    p->t = now;
}

static inline int periodic_rearm_due(periodic_t *p, uint32_t now, uint32_t period)
{
    if ((uint32_t)(now - p->t) < period) return 0;
    p->t = now;
    return 1;
}

#endif
