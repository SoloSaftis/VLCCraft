// SPDX-License-Identifier: LGPL-2.1-or-later
#include "../../../modules/stream_out/chromecast/retry.hpp"

// Every available output format must converge in at most three changes:
// UHD fallback, video conversion and audio conversion, in that order.
static constexpr bool boundedRetries()
{
    for (int tracks = 0; tracks < 4; ++tracks)
        for (int converted = 0; converted < 4; ++converted)
            for (int uhd = 0; uhd <= 1; ++uhd)
            {
                int state = converted | (uhd ? TRANSCODING_UHD : 0);
                for (int i = 0; i < 3; ++i)
                    state = castNextConversion(state, tracks & TRANSCODING_VIDEO,
                                               tracks & TRANSCODING_AUDIO);
                const int expected = converted | tracks | (uhd ? TRANSCODING_UHD_FAILED : 0);
                if (state != expected || castNextConversion(state, tracks & TRANSCODING_VIDEO,
                                                            tracks & TRANSCODING_AUDIO) != state)
                    return false;
            }
    return true;
}

int main()
{
    static_assert(boundedRetries(), "no cycle after queue or quality changes");
    constexpr int none = TRANSCODING_NONE;
    constexpr int video = TRANSCODING_VIDEO;
    constexpr int audio = TRANSCODING_AUDIO;
    constexpr int both = video | audio;
    static_assert(castNextConversion(none, false, false) == none, "no media");
    static_assert(castNextConversion(none, false, true) == audio, "audio-only");
    static_assert(castNextConversion(audio, false, true) == audio, "no MP3 retry loop");
    static_assert(castNextConversion(none, true, false) == video, "video-only");
    static_assert(castNextConversion(video, true, false) == video, "no video retry loop");
    static_assert(castNextConversion(none, true, true) == video, "video first");
    static_assert(castNextConversion(video, true, true) == both, "keep video");
    static_assert(castNextConversion(audio, true, true) == both, "keep MP3");
    static_assert(castNextConversion(both, true, true) == both, "stop on exhaustion");

    constexpr int fallback = castNextConversion(both | TRANSCODING_UHD, true, true);
    static_assert(fallback == (both | TRANSCODING_UHD_FAILED), "fall back to HD");
    static_assert(castNextConversion(fallback, true, true) == fallback, "no UHD retry loop");

    static_assert(castDiscVideo(true, 4113, 0, true, 4352), "Blu-ray PIDs");
    static_assert(castDiscVideo(true, 0, 3840, true, 1), "UHD remux");
    static_assert(!castDiscVideo(true, 0, 1920, true, 1), "ordinary HEVC");
    static_assert(!castDiscVideo(true, 4113, 3840, false, 4352), "non-TrueHD");
    static_assert(!castDiscVideo(false, 4113, 3840, true, 4352), "H.264");
    static_assert(castStereoAudio(true, 4352, true, false), "disc audio first");
    static_assert(castStereoAudio(true, 1, false, false), "audio receiver");
    static_assert(!castStereoAudio(false, 4352, false, false), "other codecs");
    static_assert(!castStereoAudio(true, 1, true, false), "ordinary TrueHD");

    static_assert(castAvcCompatible(100, 1920, 1088), "padded HD AVC");
    static_assert(!castAvcCompatible(110, 1920, 1080), "High 10 AVC");
    static_assert(!castAvcCompatible(100, 3840, 2160), "UHD AVC");
    static_assert(castMp3Compatible(true, false, -1), "explicit MP3");
    static_assert(castMp3Compatible(false, true, 3), "mpga layer III");
    static_assert(!castMp3Compatible(false, true, 2), "mpga layer II");
    static_assert(!castMp3Compatible(false, false, 3), "unrelated profile");
    static_assert(castMp3Rate(44100) == 44100, "preserve CD audio rate");
    static_assert(castMp3Rate(192000) == 48000, "resample high-resolution music");
    static_assert(castMp3Rate(8000) == 48000, "resample voice clips");

    static_assert(castDiscVideo(true, 0x1011, 1920, true, 0x11ff), "last disc PID");
    static_assert(!castDiscVideo(true, 0x1011, 1920, true, 0x1200), "outside disc PID range");
    static_assert(!castStereoAudio(true, 0x10ff, true, false), "below disc audio range");
    static_assert(!castStereoAudio(true, 0x1200, true, false), "above disc audio range");
    static_assert(castAvcCompatible(-1, 1920, 1088), "unknown AVC profile gets a trial");
    static_assert(!castAvcCompatible(100, 1920, 1089), "oversized AVC height");
    static_assert(!castAvcCompatible(122, 1920, 1080), "High 4:2:2 AVC");
    static_assert(!castAvcCompatible(244, 1920, 1080), "High 4:4:4 AVC");

    // Model the HTTP reader receiving one packet at a time. A partial tail
    // must drain on EOF, and an old client must not hold up a new stream.
    static_assert(cast_ahead(false, true) == 48 * 1024 * 1024, "UHD send queue");
    static_assert(cast_ahead(true, true) == cast_ahead(true), "audio queue unchanged");
    constexpr size_t target = cast_target(cast_chunk(true), true);
    static_assert(target == 16384, "audio startup");
    static_assert(cast_target(cast_chunk(true), false) == 4096, "audio refill");
    static_assert(cast_target(cast_chunk(false), true) == 262144, "video startup");
    static_assert(cast_target(cast_chunk(false), false) == 65536, "video refill");
    static_assert(cast_wait(true, target - 1, target, false), "not enough");
    static_assert(!cast_wait(true, target, target, false), "ready");
    static_assert(!cast_wait(true, 1, target, true), "tail");
    static_assert(!cast_wait(false, 0, target, false), "old client");
}
