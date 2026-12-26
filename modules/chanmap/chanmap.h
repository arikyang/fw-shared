#ifndef CHANMAP_H
#define CHANMAP_H
#include <stdint.h>

/*
 * Decides which of the 37 BLE data channels to use, from the result of every connection event.
 * A central keeps one, fed by all its connections. Milliseconds, may wrap. Integers only.
 *
 * - Each channel counts results and failures; at `window` results both are halved, so old results fade.
 * - Once per tick_ms: base = average failure rate of the `min` best channels that have min_n results.
 *   A channel is switched off only if it is `bad` percentage points worse than base. With a weak signal, or
 *   noise over the whole band, all channels are equally bad and none is blamed.
 * - At least `min` channels always stay on; the worst go first.
 * - After off_ms a channel is tried again. If it is still bad, the time doubles, up to off_max_ms. At most
 *   `trying` channels are on trial at once: switching all back on during interference would ruin the link.
 *   A channel that stays good for good_ms starts from off_ms again.
 */
#define CHANMAP_N 37u

typedef struct {
    uint8_t  min;           /* 2..37, BLE needs at least 2 */
    uint8_t  min_n;         /* results needed before a channel is judged, 1..window / 2 */
    uint8_t  window;        /* 2..255 */
    uint8_t  bad;           /* percentage points, 1..100. Few samples cannot tell a small difference from luck */
    uint8_t  trying;        /* at least 1 */
    uint32_t tick_ms, off_ms, off_max_ms, good_ms;      /* 0 < off_ms < off_max_ms, all below 2^31 */
} chanmap_cfg_t;

/* Values that worked in simulation with Wi-Fi next to connection events every 50 ms. Not measured on hardware. */
#define CHANMAP_CFG_DEFAULT { 8u, 12u, 32u, 40u, 2u, 2000u, 30000u, 480000u, 60000u }

typedef struct {
    const chanmap_cfg_t *cfg;
    struct {
        uint8_t  n, bad, on;
        uint8_t  times;     /* how often the next off time is doubled */
        uint32_t at;        /* when it was switched off or on */
    } ch[CHANMAP_N];
    uint32_t tick_at;
} chanmap_t;

/* Starts with all channels on. cfg must stay valid. Returns 0, or -1 if cfg is out of range (do not use m then). */
int  chanmap_init(chanmap_t *m, const chanmap_cfg_t *cfg, uint32_t now);
/* Result of one connection event. ok: heard the other side without a CRC error. Channels above 36 and channels
 * that are off are ignored: a new map takes a few events to come into use. */
void chanmap_event(chanmap_t *m, unsigned ch, int ok);
/* Call often. Returns 1 if the channels changed, and writes them to map (bit 0 is channel 0, as in HCI).
 * Returns 0 if not, and leaves map alone: every change costs an exchange with each peer. */
int  chanmap_poll(chanmap_t *m, uint32_t now, uint8_t map[5]);

#endif
