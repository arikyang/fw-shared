#include "chanmap.h"
#include "periodic.h"

static uint32_t off_time(const chanmap_t *m, unsigned ch)
{
    uint32_t ms = m->cfg->off_ms;
    for (uint8_t k = m->ch[ch].times; k > 0u; k--) {
        if (ms > m->cfg->off_max_ms / 2u) return m->cfg->off_max_ms;
        ms *= 2u;
    }
    return ms;
}

static unsigned rate(const chanmap_t *m, unsigned ch)
{
    return (unsigned)m->ch[ch].bad * 100u / m->ch[ch].n;
}

static void disable(chanmap_t *m, unsigned ch, uint32_t now)
{
    m->ch[ch].on = 0;
    m->ch[ch].n = 0;
    m->ch[ch].bad = 0;
    m->ch[ch].at = now;
}

static void enable(chanmap_t *m, unsigned ch, uint32_t now)
{
    m->ch[ch].on = 1;
    m->ch[ch].n = 0;
    m->ch[ch].bad = 0;
    m->ch[ch].at = now;
    if (off_time(m, ch) < m->cfg->off_max_ms) m->ch[ch].times++;
}

int chanmap_init(chanmap_t *m, const chanmap_cfg_t *cfg, uint32_t now)
{
    if (cfg->min < 2u || cfg->min > CHANMAP_N || cfg->window < 2u || !cfg->min_n || cfg->min_n > cfg->window / 2u) return -1;
    if (!cfg->bad || cfg->bad > 100u || !cfg->trying || !cfg->off_ms || cfg->off_ms >= cfg->off_max_ms) return -1;
    if ((cfg->tick_ms | cfg->off_max_ms | cfg->good_ms) >> 31) return -1;
    *m = (chanmap_t){ .cfg = cfg };
    m->tick_at = now;
    for (unsigned ch = 0; ch < CHANMAP_N; ch++) m->ch[ch].on = 1;
    return 0;
}

void chanmap_event(chanmap_t *m, unsigned ch, int ok)
{
    if (ch >= CHANMAP_N || !m->ch[ch].on) return;
    m->ch[ch].n++;
    if (!ok) m->ch[ch].bad++;
    if (m->ch[ch].n >= m->cfg->window) {
        m->ch[ch].n /= 2u;
        m->ch[ch].bad /= 2u;
    }
}

int chanmap_poll(chanmap_t *m, uint32_t now, uint8_t map[5])
{
    periodic_t tick = {m->tick_at};
    if (!periodic_rearm_due(&tick, now, m->cfg->tick_ms)) return 0;
    m->tick_at = tick.t;

    int changed = 0;
    unsigned trying = 0;
    for (unsigned ch = 0; ch < CHANMAP_N; ch++) {
        if (m->ch[ch].on && m->ch[ch].times &&
            m->ch[ch].n >= m->cfg->min_n &&
            (uint32_t)(now - m->ch[ch].at) >= m->cfg->good_ms) {
            m->ch[ch].times = 0;
        }
        if (m->ch[ch].on && m->ch[ch].times &&
            m->ch[ch].n < m->cfg->min_n) trying++;
    }

    while (trying < m->cfg->trying) {
        unsigned best = CHANMAP_N;
        uint32_t best_age = 0;
        for (unsigned ch = 0; ch < CHANMAP_N; ch++) {
            if (m->ch[ch].on) continue;
            uint32_t age = now - m->ch[ch].at;
            if (age < off_time(m, ch)) continue;
            if (best == CHANMAP_N || age > best_age) {
                best = ch;
                best_age = age;
            }
        }
        if (best == CHANMAP_N) break;
        enable(m, best, now);
        trying++;
        changed = 1;
    }

    uint8_t rates[CHANMAP_N];
    unsigned n_rates = 0;
    for (unsigned ch = 0; ch < CHANMAP_N; ch++) {
        if (!m->ch[ch].on || m->ch[ch].n < m->cfg->min_n) continue;
        unsigned r = rate(m, ch);
        unsigned pos = n_rates++;
        while (pos && rates[pos - 1u] > r) {
            rates[pos] = rates[pos - 1u];
            pos--;
        }
        rates[pos] = (uint8_t)r;
    }

    if (n_rates >= m->cfg->min) {
        unsigned base = 0;
        for (unsigned i = 0; i < m->cfg->min; i++) base += rates[i];
        base /= m->cfg->min;

        unsigned used = 0;
        for (unsigned ch = 0; ch < CHANMAP_N; ch++) used += m->ch[ch].on != 0;
        while (used > m->cfg->min) {
            unsigned worst = CHANMAP_N;
            unsigned worst_rate = base + m->cfg->bad;
            for (unsigned ch = 0; ch < CHANMAP_N; ch++) {
                if (!m->ch[ch].on || m->ch[ch].n < m->cfg->min_n) continue;
                unsigned r = rate(m, ch);
                if (r >= worst_rate) {
                    worst = ch;
                    worst_rate = r;
                }
            }
            if (worst == CHANMAP_N) break;
            disable(m, worst, now);
            used--;
            changed = 1;
        }
    }

    if (!changed) return 0;
    for (unsigned i = 0; i < 5; i++) map[i] = 0;
    for (unsigned ch = 0; ch < CHANMAP_N; ch++) {
        if (m->ch[ch].on) map[ch / 8u] |= (uint8_t)(1u << (ch % 8u));
    }
    return 1;
}
