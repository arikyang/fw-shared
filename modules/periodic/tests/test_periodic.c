#include <stdio.h>
#include "periodic.h"

#include "check.h"

/* Counts events in the window [from, from + span] of the clock, stepping 1 ms at a time. */
static int count_grid(uint32_t from, uint32_t span, uint32_t period)
{
    periodic_t p;
    int n = 0;
    periodic_grid_start(&p, from, period);
    for (uint32_t i = 0; i <= span; i++) {
        while (periodic_grid_due(&p, from + i, period)) n++;
    }
    return n;
}

int main(void)
{
    periodic_t p;

    /* grid: first event at start + period, then every period */
    periodic_grid_start(&p, 1000u, 100u);
    CHECK(!periodic_grid_due(&p, 1099u, 100u));
    CHECK(periodic_grid_due(&p, 1100u, 100u));
    CHECK(!periodic_grid_due(&p, 1100u, 100u));
    CHECK(!periodic_grid_due(&p, 1199u, 100u));
    CHECK(periodic_grid_due(&p, 1200u, 100u));

    /* grid: a late caller catches up one event per call */
    periodic_grid_start(&p, 0u, 10u);
    CHECK(periodic_grid_due(&p, 50u, 10u));
    CHECK(periodic_grid_due(&p, 50u, 10u));
    CHECK(periodic_grid_due(&p, 50u, 10u));
    CHECK(periodic_grid_due(&p, 50u, 10u));
    CHECK(periodic_grid_due(&p, 50u, 10u));
    CHECK(!periodic_grid_due(&p, 50u, 10u));

    /* grid: a changed period applies from the next event on */
    periodic_grid_start(&p, 0u, 100u);
    CHECK(periodic_grid_due(&p, 100u, 100u));           /* next at 200 */
    CHECK(!periodic_grid_due(&p, 150u, 30u));
    CHECK(periodic_grid_due(&p, 200u, 30u));            /* next at 230 */
    CHECK(!periodic_grid_due(&p, 229u, 30u));
    CHECK(periodic_grid_due(&p, 230u, 30u));

    /* grid: works across the 32-bit wrap */
    periodic_grid_start(&p, 0xFFFFFF00u, 100u);
    CHECK(!periodic_grid_due(&p, 0xFFFFFF63u, 100u));
    CHECK(periodic_grid_due(&p, 0x00000000u, 100u));
    CHECK(count_grid(0xFFFFF000u, 5000u, 1000u) == 5);

    /* rearm: first event one period after start */
    periodic_rearm_start(&p, 500u);
    CHECK(!periodic_rearm_due(&p, 599u, 100u));
    CHECK(periodic_rearm_due(&p, 607u, 100u));          /* fires 7 ms late */
    /* the next event is measured from the one that happened */
    CHECK(!periodic_rearm_due(&p, 706u, 100u));
    CHECK(periodic_rearm_due(&p, 707u, 100u));
    CHECK(!periodic_rearm_due(&p, 806u, 100u));
    CHECK(periodic_rearm_due(&p, 807u, 100u));

    /* rearm: restart re-times from now */
    periodic_rearm_start(&p, 2000u);
    CHECK(!periodic_rearm_due(&p, 2050u, 100u));
    CHECK(periodic_rearm_due(&p, 2100u, 100u));

    /* rearm: works across the 32-bit wrap */
    periodic_rearm_start(&p, 0xFFFFFFF0u);
    CHECK(!periodic_rearm_due(&p, 0x00000017u, 40u));   /* 39 ms after the start */
    CHECK(periodic_rearm_due(&p, 0x00000018u, 40u));    /* 40 ms after the start */
    return 0;
}
