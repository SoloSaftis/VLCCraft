/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef VLC_PL_VA_LAYOUT_H
#define VLC_PL_VA_LAYOUT_H

#include <va/va.h>
#include <va/va_drmcommon.h>

// Reject composed or auxiliary layers and reversed chroma channels.
// Layer tags are DRM fourcc values, distinct from the VA surface fourcc.
static inline bool va_import_layout(const VADRMPRIMESurfaceDescriptor *d, bool ten,
                             unsigned width, unsigned height)
{
    if (d->fourcc != (ten ? VA_FOURCC_P010 : VA_FOURCC_NV12) ||
        d->num_layers != 2 || !d->num_objects || d->num_objects > 4 ||
        !width || !height || width > d->width || height > d->height)
        return false;
    for (unsigned i = 0; i < 2; i++) {
        const unsigned obj = d->layers[i].object_index[0];
        const uint64_t row = (((uint64_t)width + i) >> i) << (ten + i);
        const uint64_t rows = ((uint64_t)height + i) >> i;
        const uint32_t drm = i ? (ten ? VA_FOURCC('G','R','3','2') : VA_FOURCC('G','R','8','8'))
                               : (ten ? VA_FOURCC('R','1','6',' ') : VA_FOURCC('R','8',' ',' '));
        if (d->layers[i].drm_format != drm || d->layers[i].num_planes != 1 || obj >= d->num_objects ||
            d->objects[obj].fd < 0 || d->layers[i].pitch[0] < row ||
            d->layers[i].offset[0] + (rows - 1) * d->layers[i].pitch[0] + row > d->objects[obj].size)
            return false;
    }
    return true;
}

#endif
