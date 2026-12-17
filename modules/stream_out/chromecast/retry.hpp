// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <stddef.h>

namespace {
enum {
    TRANSCODING_NONE = 0,
    TRANSCODING_VIDEO = 1,
    TRANSCODING_AUDIO = 2,
    TRANSCODING_UHD = 4,
    TRANSCODING_UHD_FAILED = 8,
};

// Retry only if the next chain can change a stream that actually exists.
// Keep earlier conversions, including video when moving on to stereo MP3.
constexpr int castNextConversion(int current, bool video, bool audio)
{
    return (current & TRANSCODING_UHD) ?
           ((current & ~TRANSCODING_UHD) | TRANSCODING_UHD_FAILED) :
           video && !(current & TRANSCODING_VIDEO) ? current | TRANSCODING_VIDEO :
           audio && !(current & TRANSCODING_AUDIO) ? current | TRANSCODING_AUDIO :
           current;
}

// Renderer outputs can outlive their input. Identify Blu-ray transport streams
// from selected ES metadata, without retaining an input or a disc URI.
constexpr bool castDiscVideo(bool hevc, int video_pid, unsigned width,
                             bool truehd, int audio_pid)
{
    return hevc && truehd &&
           ((video_pid == 0x1011 && audio_pid >= 0x1100 && audio_pid < 0x1200)
            || width >= 3840);
}

constexpr bool castStereoAudio(bool truehd, int audio_pid, bool video_receiver,
                               bool disc_video)
{
    return truehd && (!video_receiver || disc_video ||
                      (audio_pid >= 0x1100 && audio_pid < 0x1200));
}

// Separate the producer's high-water mark from HTTP response granularity.
// A 512 KiB minimum stalled 128 kb/s audio for about 33 seconds.
static constexpr size_t cast_chunk(bool audio) { return audio ? 4096 : 65536; }
static constexpr size_t cast_ahead(bool audio) { return audio ? 256 * 1024 : 4 * 1024 * 1024; }
static_assert(cast_chunk(true) * 4 < cast_ahead(true), "audio must start before pacing");
static_assert(cast_chunk(false) * 4 < cast_ahead(false), "video must start before pacing");

constexpr size_t cast_target(size_t chunk, bool first)
{
    return first ? 4 * chunk : chunk;
}

constexpr bool cast_wait(bool current, size_t bytes, size_t target, bool eof)
{
    return current && bytes < target && !eof;
}
}
