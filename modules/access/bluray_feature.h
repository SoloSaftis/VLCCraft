// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <libbluray/bluray.h>

/* Some discs interleave separately playable featurettes with the movie.
 * Keep the library selection unless a chapter-matched alternative contains
 * substantially the same footage without those inserts. Use only the
 * playlist metadata already read for the title menu. */
struct bd_feature_scan {
    char extras[128][6];
    unsigned extra_count;
    BLURAY_TITLE_INFO *movies[12];
    unsigned indices[12];
    unsigned count;
    bool overflow;
};

static inline bool bdFeatureRemember(struct bd_feature_scan *scan,
                                     BLURAY_TITLE_INFO *t, unsigned index)
{
    if (!t->clip_count || !t->clips[0].video_stream_count)
        return false;
    if (t->clip_count == 1 && t->duration <= 900 * 90000 &&
        scan->extra_count < 128 && t->clips[0].clip_id[0])
        memcpy(scan->extras[scan->extra_count++], t->clips[0].clip_id, 6);
    if (t->duration < 3600 * 90000 || t->duration > UINT64_C(43200) * 90000 ||
        t->clip_count > 256 || t->chapter_count < 4)
        return false;
    if (scan->count == 12) {
        scan->overflow = true;
        return false;
    }
    scan->indices[scan->count] = index;
    scan->movies[scan->count++] = t;
    return true;
}

static inline unsigned bdFeatureExtras(const struct bd_feature_scan *scan,
                                       const BLURAY_TITLE_INFO *t)
{
    bool seen[128] = { false };
    unsigned count = 0;
    for (unsigned i = 0; i < t->clip_count; i++) {
        for (unsigned j = 0; j < scan->extra_count; j++) {
            if (!memcmp(t->clips[i].clip_id, scan->extras[j], 5)) {
                if (!seen[j]) {
                    seen[j] = true;
                    ++count;
                }
                break;
            }
        }
    }
    return count;
}

/* Match the common timeline in order. Repeated references cannot reuse
 * an earlier match. Count only intersecting time ranges within a clip. */
static inline uint64_t bdFeatureOverlap(const BLURAY_TITLE_INFO *a,
                                         const BLURAY_TITLE_INFO *b)
{
    uint64_t total = 0;
    unsigned next = 0;
    for (unsigned i = 0; i < a->clip_count; i++) {
        const BLURAY_CLIP_INFO *x = &a->clips[i];
        for (unsigned j = next; j < b->clip_count; j++) {
            const BLURAY_CLIP_INFO *y = &b->clips[j];
            if (!x->clip_id[0] || memcmp(x->clip_id, y->clip_id, 5))
                continue;
            uint64_t start = x->in_time > y->in_time ? x->in_time : y->in_time;
            uint64_t end = x->out_time < y->out_time ? x->out_time : y->out_time;
            if (end > start && end - start <= a->duration - total) {
                total += end - start;
                next = j + 1;
                break;
            }
        }
    }
    return total;
}

static inline unsigned bdFeatureChoice(const struct bd_feature_scan *scan,
                                        unsigned fallback)
{
    const BLURAY_TITLE_INFO *original = NULL;
    for (unsigned i = 0; i < scan->count; i++)
        if (scan->indices[i] == fallback)
            original = scan->movies[i];
    if (scan->overflow || !original || bdFeatureExtras(scan, original) < 3)
        return fallback;

    uint64_t longest = 0;
    unsigned coverage = 0, chosen = fallback;
    for (unsigned i = 0; i < scan->count; i++) {
        const BLURAY_TITLE_INFO *t = scan->movies[i];
        if (t->chapter_count != original->chapter_count ||
            t->duration * 10 < original->duration * 6 ||
            t->duration * 10 > original->duration * 9 ||
            bdFeatureExtras(scan, t) ||
            bdFeatureOverlap(t, original) * 4 < t->duration * 3)
            continue;
        const BLURAY_CLIP_INFO *clip = &t->clips[0];
        const unsigned tracks = clip->audio_stream_count + clip->pg_stream_count;
        if (t->duration > longest || (t->duration == longest && tracks > coverage)) {
            longest = t->duration;
            coverage = tracks;
            chosen = scan->indices[i];
        }
    }
    return chosen;
}
