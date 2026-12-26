#ifndef RTO_H
#define RTO_H
#include <stdint.h>

/*
 * How long to wait before resending. Any time unit, used consistently.
 *
 * Smoothed average (a new sample weighs 1/8, the first is taken as is), times 1.5, clamped to min..max.
 *
 * Take samples from the FIRST transmission to the acknowledgement, also for resent items. Measured from the last
 * transmission, an acknowledgement of an earlier copy looks fast, so the timeout never catches up and resends go on.
 * Call rto_reset when the path changes (reconnected, peer rebooted).
 */
typedef struct { uint32_t avg; } rto_t;         /* 0: no sample yet */

static inline void rto_reset(rto_t *r) { r->avg = 0; }

static inline void rto_sample(rto_t *r, uint32_t took)
{
    r->avg = r->avg ? (uint32_t)(((uint64_t)r->avg * 7u + took) / 8u) : took ? took : 1u;
}

static inline uint32_t rto_get(const rto_t *r, uint32_t min, uint32_t max)
{
    uint64_t t = (uint64_t)r->avg + r->avg / 2u;
    return t < min ? min : t > max ? max : (uint32_t)t;
}

#endif
