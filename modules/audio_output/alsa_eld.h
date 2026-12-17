/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef VLC_ALSA_ELD_H
#define VLC_ALSA_ELD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* HDMI ELD baseline layout, as in Linux include/drm/drm_eld.h. Compare
 * the encoded sample rate, before conversion to the IEC carrier clock. */
static inline bool alsa_eld_supports(const uint8_t *eld, size_t size,
                                     unsigned coding, unsigned rate)
{
    if (size < 20 || ((eld[0] >> 3) != 2 && (eld[0] >> 3) != 31))
        return false;

    const size_t end = 4 + 4 * eld[2];
    const unsigned name_len = eld[4] & 31;
    const unsigned count = eld[5] >> 4;
    if (name_len > 16 || end > size || 20 + name_len + count * 3 > end)
        return false;

    static const unsigned rates[] = { 32000, 44100, 48000, 88200, 96000, 176400, 192000 };
    for (unsigned i = 0; i < count; i++)
    {
        const uint8_t *sad = eld + 20 + name_len + 3 * i;
        if (((sad[0] >> 3) & 15) != coding)
            continue;
        for (unsigned j = 0; j < sizeof(rates) / sizeof(rates[0]); j++)
            if (rate == rates[j] && (sad[1] & (1u << j)))
                return true;
    }
    return false;
}
#endif
