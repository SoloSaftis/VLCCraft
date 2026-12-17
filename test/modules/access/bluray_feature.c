// SPDX-License-Identifier: LGPL-2.1-or-later
#include <assert.h>
#include "../../../modules/access/bluray_feature.h"

#define SEC(n) (UINT64_C(90000) * (n))
#define CLIP(id, seconds) { .clip_id = id, .out_time = SEC(seconds), .video_stream_count = 1 }

int main(void)
{
    BLURAY_CLIP_INFO clips[] = {
        CLIP("00001", 1800), CLIP("00101", 600), CLIP("00002", 1800),
        CLIP("00102", 600), CLIP("00003", 1800), CLIP("00103", 600),
        CLIP("00004", 1800)
    };
    BLURAY_CLIP_INFO film[] = { clips[0], clips[2], clips[4], clips[6] };
    BLURAY_TITLE_INFO original = { .clips = clips, .clip_count = 7,
        .duration = SEC(9000), .chapter_count = 16 };
    BLURAY_TITLE_INFO shorter = { .clips = film, .clip_count = 4,
        .duration = SEC(7200), .chapter_count = 16 };
    struct bd_feature_scan scan = {0};
    assert(bdFeatureRemember(&scan, &original, 8));
    assert(bdFeatureRemember(&scan, &shorter, 9));
    assert(bdFeatureChoice(&scan, 8) == 8);
    for (unsigned i = 1; i < 7; i += 2) {
        BLURAY_TITLE_INFO extra = { .clips = clips + i, .clip_count = 1,
                                    .duration = SEC(600) };
        assert(!bdFeatureRemember(&scan, &extra, i));
    }
    assert(bdFeatureChoice(&scan, 8) == 9);
    assert(bdFeatureChoice(&scan, 9) == 9);
    assert(bdFeatureChoice(&scan, 42) == 42);
    clips[3] = clips[1];
    assert(bdFeatureChoice(&scan, 8) == 8);
    strcpy(clips[3].clip_id, "00102");
    shorter.chapter_count--;
    assert(bdFeatureChoice(&scan, 8) == 8);
    shorter.chapter_count++;
    film[0].in_time = film[1].in_time = SEC(1800);
    assert(bdFeatureChoice(&scan, 8) == 8);
    film[0].in_time = film[1].in_time = 0;
    BLURAY_CLIP_INFO localized[] = { film[0], film[1], film[2], film[3] };
    localized[0].pg_stream_count = 8;
    BLURAY_TITLE_INFO richer = shorter;
    richer.clips = localized;
    assert(bdFeatureRemember(&scan, &richer, 10));
    assert(bdFeatureChoice(&scan, 8) == 10);
    while (scan.count < 12)
        assert(bdFeatureRemember(&scan, &shorter, scan.count + 20));
    assert(!bdFeatureRemember(&scan, &shorter, 50));
    assert(bdFeatureChoice(&scan, 8) == 8);
    /* Regional variants share physical stream IDs, but other clips
     * can reuse those IDs for different languages. */
    struct bd_track_hints hints = {0};
    BLURAY_STREAM_INFO pg = { .pid = 4608, .lang = "jpn" };
    BLURAY_STREAM_INFO audio = { .pid = 4355, .lang = "jpn" };
    localized[0].pg_stream_count = 1;
    localized[0].pg_streams = &pg;
    localized[0].audio_stream_count = 1;
    localized[0].audio_streams = &audio;
    bdTrackRemember(&hints, &richer);
    assert(!bdTrackLookup(&hints, "00002", 4608, false));
    assert(!bdTrackLookup(&hints, "00001", 4608, true));
    assert(!memcmp(bdTrackLookup(&hints, "00001", 4608, false)->lang, "jpn", 3));
    assert(!memcmp(bdTrackLookup(&hints, "00001", 4355, true)->lang, "jpn", 3));
    memcpy(pg.lang, "eng", 3);
    bdTrackRemember(&hints, &richer);
    assert(!bdTrackLookup(&hints, "00001", 4608, false));
    return 0;
}
