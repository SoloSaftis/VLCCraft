/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef VLCCRAFT_CAST_RATE_H
#define VLCCRAFT_CAST_RATE_H
struct cast_rate {
    unsigned slow, healthy;
};

/* Count complete delivery windows, never individual frames. Ignore isolated
 * jitter, back off quickly and require sustained recovery before probing up. */
static inline unsigned cast_rate_sample(struct cast_rate *state, unsigned current,
                                        unsigned ceiling, bool slow, bool healthy)
{
    state->slow = slow ? state->slow + 1 : 0;
    state->healthy = !slow && healthy ? state->healthy + 1 : 0;
    if (state->slow >= 2) {
        state->slow = 0;
        unsigned floor = ceiling < 8000 ? ceiling : 8000;
        unsigned next = current * 3 / 4;
        return next < floor ? floor : next;
    }
    if (state->healthy >= 10) {
        state->healthy = 0;
        unsigned next = current + current / 12;
        return next > ceiling ? ceiling : next;
    }
    return current;
}
#endif
