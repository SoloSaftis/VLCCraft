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

// Unknown profiles can still use the existing retry path. Do not send
// known High 10, 4:2:2 or 4:4:4 AVC to an 8-bit Cast decoder.
constexpr bool castAvcCompatible(int profile, unsigned width, unsigned height)
{
    return (profile <= 0 || profile == 66 || profile == 77 || profile == 100)
           && width <= 1920 && height <= 1088;
}

// MPEG audio (mpga) is only MP3 when the packetizer reports layer III.
constexpr bool castMp3Compatible(bool mp3, bool mpga, int layer)
{
    return mp3 || (mpga && layer == 3);
}

// The 320 kb/s fallback encoder needs MPEG-1 rates. In particular, do not
// ask it to encode 96/192 kHz lossless sources or 8/16 kHz voice clips.
constexpr unsigned castMp3Rate(unsigned rate)
{
    return rate == 44100 ? 44100 : 48000;
}

// Separate the producer's high-water mark from HTTP response granularity.
// A 512 KiB minimum stalled 128 kb/s audio for about 33 seconds.
static constexpr size_t cast_chunk(bool audio) { return audio ? 4096 : 65536; }
static constexpr size_t cast_ahead(bool audio, bool uhd = false)
{
    return audio ? 256 * 1024 : (uhd ? 48 : 4) * 1024 * 1024;
}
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

// Compressed audio waiting for the first video keyframe. Keep the queue
// intrusive so buffering does not allocate or copy packet payloads.
template<class Block, void (*ReleaseChain)(Block *)>
class CastPendingAudio
{
    Block *head = nullptr;
    Block **tail = &head;
    size_t bytes = 0;
    unsigned count = 0;
    void *id = nullptr;

public:
    CastPendingAudio() = default;
    CastPendingAudio(const CastPendingAudio &) = delete;
    CastPendingAudio &operator=(const CastPendingAudio &) = delete;
    ~CastPendingAudio() { clear(); }

    bool empty() const { return head == nullptr; }

    void clear()
    {
        ReleaseChain(head);
        head = nullptr;
        tail = &head;
        bytes = count = 0;
        id = nullptr;
    }

    void push(void *stream, Block *chain)
    {
        if (id && id != stream)
            clear();
        id = stream;
        while (chain)
        {
            if (count >= 256 || chain->i_buffer > 1024 * 1024 - bytes)
            {
                ReleaseChain(chain);
                clear();
                return;
            }
            bytes += chain->i_buffer;
            ++count;
            *tail = chain;
            tail = &chain->p_next;
            chain = chain->p_next;
            // Release the prefix and the remainder separately on overflow.
            *tail = nullptr;
        }
    }

    // The sender consumes one detached packet even on error. A failed
    // keyframe or audio send discards the remaining packets.
    template<class Send>
    int drain(int status, Send send)
    {
        while (head && status == 0)
        {
            Block *first = head;
            head = first->p_next;
            first->p_next = nullptr;
            status = send(id, first);
        }
        clear();
        return status;
    }
};
