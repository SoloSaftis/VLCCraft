/*****************************************************************************
 * pipewire.c: PipeWire audio output plugin for VLC
 *****************************************************************************
 * Copyright (C) 2022 Rémi Denis-Courmont
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation; either version 2.1 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with this program; if not, write to the Free Software Foundation,
 * Inc., 51 Franklin Street, Fifth Floor, Boston MA 02110-1301, USA.
 *****************************************************************************/

#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include <assert.h>
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <search.h>
#include <spa/param/audio/format-utils.h>
#include <spa/param/props.h>
#include <pipewire/pipewire.h>
#include <pipewire/extensions/metadata.h>
#include <spa/utils/json.h>
#include <vlc_common.h>
#include <vlc_plugin.h>
#include <vlc_aout.h>
#include <vlc_tick.h>
#include <vlc_list.h>
#include "vlc_pipewire.h"

struct vlc_pw_stream {
    struct vlc_pw_context *context;
    struct pw_stream *stream;
    struct spa_hook listener;
    size_t stride;

    struct {
        vlc_frame_t *head;
        vlc_frame_t **tailp;
        size_t size;
    } queue;

    struct {
        vlc_tick_t pts;
        ptrdiff_t frames;
        unsigned int rate;
        uint64_t injected;
        vlc_tick_t next_update;
    } time;

    vlc_tick_t start;
    vlc_tick_t first_pts;
    vlc_tick_t hold_until;
    bool starting;
    bool draining;
    bool error;
    bool connected;
    bool active;
    bool follows_default;
    enum spa_audio_iec958_codec encoding;
    char negotiated[64];

    audio_output_t *aout;
};

/**
 * Stream control callback.
 *
 * This monitors the stream for control changes and reports them as applicable.
 */
static void stream_control_info(void *data, uint32_t id,
                                const struct pw_stream_control *control)
{
    struct vlc_pw_stream *s = data;

    vlc_pw_debug(s->context, "control %"PRIu32" %s", id, control->name);

    switch (id) {
        case SPA_PROP_mute:
            aout_MuteReport(s->aout, control->values[0] != 0.f);
            break;

        case SPA_PROP_channelVolumes: {
            float vol = 0.f;

            for (size_t i = 0; i < control->n_values; i++)
                 vol = fmaxf(vol, control->values[i]);

            /* Cubic root as the reciprocal mapping of set_volume()'s */
            aout_VolumeReport(s->aout, cbrtf(vol));
            break;
        }
    }
}

/* Only publish the negotiated client stream, never infer a hardware format
 * from the source codec or a receiver's advertised capabilities. */
static void stream_param_changed(void *data, uint32_t id, const struct spa_pod *param)
{
    struct vlc_pw_stream *s = data;
    if (id != SPA_PARAM_Format)
        return;

    struct spa_audio_info info = { 0 };
    const char *codec = NULL;
    unsigned channels = 0, rate = 0;
    if (param && spa_format_audio_parse(param, &info) >= 0 &&
        info.media_type == SPA_MEDIA_TYPE_audio)
    {
        if (info.media_subtype == SPA_MEDIA_SUBTYPE_raw &&
            s->encoding == SPA_AUDIO_IEC958_CODEC_PCM)
        {
            channels = info.info.raw.channels;
            rate = info.info.raw.rate;
            switch (info.info.raw.format) {
                case SPA_AUDIO_FORMAT_F64: codec = "F64"; break;
                case SPA_AUDIO_FORMAT_F32: codec = "F32"; break;
                case SPA_AUDIO_FORMAT_S32: codec = "S32"; break;
                case SPA_AUDIO_FORMAT_S16: codec = "S16"; break;
                case SPA_AUDIO_FORMAT_U8: codec = "U8"; break;
                default: break;
            }
        }
        else if (info.media_subtype == SPA_MEDIA_SUBTYPE_iec958 &&
                 s->encoding == info.info.iec958.codec &&
                 s->time.rate == info.info.iec958.rate)
        {
            rate = info.info.iec958.rate;
            switch (s->encoding) {
                case SPA_AUDIO_IEC958_CODEC_AC3: codec = "AC3"; break;
                case SPA_AUDIO_IEC958_CODEC_EAC3: codec = "EAC3"; break;
                case SPA_AUDIO_IEC958_CODEC_DTS: codec = "DTS"; break;
                case SPA_AUDIO_IEC958_CODEC_TRUEHD: codec = "TRUEHD"; break;
                case SPA_AUDIO_IEC958_CODEC_DTSHD: codec = "DTSHD"; break;
                default: break;
            }
        }
    }
    s->negotiated[0] = 0;
    if (codec && rate)
        snprintf(s->negotiated, sizeof(s->negotiated), "PipeWire|%s|%u|%u",
                 codec, channels, rate);
    if (s->connected)
        var_SetString(s->aout, "vlccraft-audio-status", s->negotiated);
    vlc_pw_signal(s->context);
}

/**
 * Stream state callback.
 *
 * This monitors the stream for state change, looking out for fatal errors.
 */
static void stream_state_changed(void *data, enum pw_stream_state old,
                                 enum pw_stream_state state, const char *err)
{
    struct vlc_pw_stream *s = data;

    if (state == PW_STREAM_STATE_ERROR)
    {
        vlc_pw_error(s->context, "stream error: %s", err);
        s->error = true;
    }
    else
        vlc_pw_debug(s->context, "stream %s",
                     pw_stream_state_as_string(state));
    if (state == PW_STREAM_STATE_ERROR || state == PW_STREAM_STATE_UNCONNECTED)
    {
        if (s->connected)
            var_SetString(s->aout, "vlccraft-audio-status", "");
        s->connected = false;
        /* Only restart a stream handed to the core, never a failed candidate
         * or an intentional disconnect during Stop(). */
        if (s->active)
        {
            s->active = false;
            aout_RestartRequest(s->aout, true);
        }
    }
    else if (state == PW_STREAM_STATE_STREAMING && !s->connected)
    {
        s->connected = true;
        var_SetString(s->aout, "vlccraft-audio-status", s->negotiated);
        vlc_pw_debug(s->context, "negotiated stream %s", s->negotiated);
    }
    if (old != state)
        vlc_pw_signal(s->context);
}

/**
 * Retrieve latest timings
 */
static int stream_update_latency(struct vlc_pw_stream *s, vlc_tick_t *now)
{
    struct pw_time ts;

#if PW_CHECK_VERSION(1, 1, 0)
    /* PW monotonic clock, same than vlc_tick_now() */
    *now = VLC_TICK_FROM_NS(pw_stream_get_nsec(s->stream));
#else
    *now = vlc_tick_now();
#endif

    if (pw_stream_get_time_n(s->stream, &ts, sizeof (ts)) < 0
     || ts.rate.denom == 0)
        return -1;

    s->time.pts = VLC_TICK_FROM_NS(ts.now);
    s->time.pts += vlc_tick_from_frac(ts.delay * ts.rate.num, ts.rate.denom);
    s->time.frames = ts.buffered + ts.queued;

    return 0;
}

/**
 * Stream processing callback.
 *
 * This fills in the next audio buffer.
 */
static void stream_process(void *data)
{
    struct vlc_pw_stream *s = data;
    vlc_tick_t now;
    int val = stream_update_latency(s, &now);
    struct pw_buffer *b = pw_stream_dequeue_buffer(s->stream);

    if (likely(b != NULL)) {
        /* One should have more indirection layers than pizza condiments */
        struct spa_buffer *buf = b->buffer;
        struct spa_data *d = &buf->datas[0];
        struct spa_chunk *chunk = d->chunk;
        unsigned char *dst = d->data;
        size_t frame_room = d->maxsize / s->stride;
        size_t room = frame_room * s->stride;
        vlc_frame_t *block;

        chunk->offset = 0;
        chunk->stride = s->stride;
        chunk->size = 0;

        /* During a TrueHD seek keep the HBR carrier running with IEC 61937
         * pause bursts. No old programme data or media time is consumed. */
        if (s->hold_until && !s->draining && now < s->hold_until) {
            static const uint8_t pause[64] = { 0x72, 0xf8, 0x1f, 0x4e, 3, 0, 32, 0 };
            if (b->requested && b->requested < frame_room)
                frame_room = b->requested;
            frame_room -= frame_room % 4; /* whole pause bursts only */
            size_t frames = frame_room;
            if (s->starting && s->queue.head) {
                vlc_tick_t gap = s->start - (val == 0 ? s->time.pts : now);
                frames = gap > 0 ? samples_from_vlc_tick(gap, s->time.rate) : 0;
                if (frames < frame_room) {
                    s->hold_until = 0;
                    s->starting = false;
                } else
                    frames = frame_room;
            }
            room = frame_room * s->stride;
            size_t bytes = frames / 4 * sizeof(pause);
            for (size_t i = 0; i < bytes; i += sizeof(pause))
                memcpy(dst + i, pause, sizeof(pause));
            chunk->size = bytes;
            dst += bytes;
            room -= bytes;
        } else
            s->hold_until = 0;

        /* Adjust start time */
        if (s->starting && !s->hold_until) {
            /*
             * If timing data is not available (val != 0), we can at least
             * assume that the playback delay is no less than zero.
             */
            vlc_tick_t pts = (val == 0) ? s->time.pts : now;
            vlc_tick_t gap = s->start - pts;
            vlc_tick_t span = vlc_tick_from_samples(frame_room, s->time.rate);
            size_t skip;

            if (gap >= span) { /* Buffer too early, fill with silence */
                vlc_pw_debug(s->context, "too early to start, silence");
                skip = frame_room;

            } else if (gap >= 0) {
                vlc_pw_debug(s->context, "starting %s time",
                             val ? "without" : "on");
                skip = samples_from_vlc_tick(gap, s->time.rate);
                s->starting = false;

            } else {
                vlc_pw_warn(s->context, "starting late");
                skip = 0;
                s->starting = false;
            }

            skip *= s->stride;
            assert(skip <= room);
            memset(dst, 0, skip);
            dst += skip;
            room -= skip;
        }

        if (!s->starting && s->time.pts != VLC_TICK_INVALID
         && now >= s->time.next_update && s->first_pts != VLC_TICK_INVALID) {
            vlc_tick_t elapsed = now - s->time.pts;
            /* A sample injected now would be delayed by the following amount of vlc_tick_t */
            vlc_tick_t delay = vlc_tick_from_samples(s->time.frames, s->time.rate)
                             - elapsed;
            vlc_tick_t audio_ts = vlc_tick_from_samples(s->time.injected, s->time.rate)
                                + s->first_pts;
            aout_TimingReport(s->aout, now + delay, audio_ts);
            /* Once we have enough points to initiate the clock we can delay the reports */
            if (now >= s->start + VLC_TICK_FROM_SEC(1))
                s->time.next_update = now + VLC_TICK_FROM_SEC(1);
        }

        while ((block = s->queue.head) != NULL) {
            size_t avail = block->i_buffer;
            size_t length = (avail < room) ? avail : room;

            memcpy(dst, block->p_buffer, length);
            block->p_buffer += length;
            block->i_buffer -= length;
            dst += length;
            room -= length;
            chunk->size += length;
            assert((length % s->stride) == 0);
            const size_t written = length / s->stride;
            s->time.injected += written;
            s->queue.size -= length;

            if (block->i_buffer > 0) {
                assert(room == 0);
                break;
            }

            s->queue.head = block->p_next;
            vlc_frame_Release(block);
        }

        if (s->queue.head == NULL)
            s->queue.tailp = &s->queue.head;

        b->size = chunk->size / s->stride;
        pw_stream_queue_buffer(s->stream, b);
    }

    if (s->queue.head == NULL && s->draining) {
        s->first_pts = s->start = VLC_TICK_INVALID;
        s->starting = false;
        s->draining = false;
        pw_stream_flush(s->stream, true);
    }
}

/**
 * Stream drain callback.
 *
 * This monitors the stream for completion of draining.
 */
static void stream_drained(void *data)
{
    struct vlc_pw_stream *s = data;

    vlc_pw_debug(s->context, "stream drained");
    aout_DrainedReport(s->aout);
}

static void stream_trigger_done(void *data)
{
    struct vlc_pw_stream *s = data;

    vlc_pw_debug(s->context, "stream trigger done");
}

static const struct pw_stream_events stream_events = {
    PW_VERSION_STREAM_EVENTS,
    .state_changed = stream_state_changed,
    .param_changed = stream_param_changed,
    .control_info = stream_control_info,
    .process = stream_process,
    .drained = stream_drained,
    .trigger_done = stream_trigger_done,
};

static enum pw_stream_state vlc_pw_stream_get_state(struct vlc_pw_stream *s)
{
    /* PW Workaround: The error state can be notified via
     * stream_state_changed() but never returned by pw_stream_get_state() */
    return s->error ? PW_STREAM_STATE_ERROR
                    : pw_stream_get_state(s->stream, NULL);
}

/**
 * Queues an audio buffer for playback.
 */
static void vlc_pw_stream_play(struct vlc_pw_stream *s, vlc_frame_t *block,
                               vlc_tick_t date)
{
    assert((block->i_buffer % s->stride) == 0);
    vlc_pw_lock(s->context);
    if (vlc_pw_stream_get_state(s) == PW_STREAM_STATE_ERROR) {
        vlc_frame_Release(block);
        goto out;
    }

    if (s->start == VLC_TICK_INVALID) {
        /* Upon flush or drain, the stream is implicitly inactivated. This
         * re-activates it. In other cases, this should be a no-op. */
        pw_stream_set_active(s->stream, true);
        assert(!s->starting);
        s->starting = true;
        s->time.next_update = VLC_TICK_0;
        s->first_pts = block->i_pts;
    }
    if (s->starting)
        s->start = date
                 - vlc_tick_from_samples(s->queue.size / s->stride, s->time.rate);

    *(s->queue.tailp) = block;
    s->queue.tailp = &block->p_next;
    s->queue.size += block->i_buffer;
out:
    s->draining = false;
    vlc_pw_unlock(s->context);
}

/**
 * Pauses or resumes the playback.
 */
static void vlc_pw_stream_set_pause(struct vlc_pw_stream *s, bool paused,
                                    vlc_tick_t date)
{
    vlc_pw_lock(s->context);
    s->hold_until = 0;
    pw_stream_set_active(s->stream, !paused);
    s->time.pts = VLC_TICK_INVALID;
    if (unlikely(s->starting)) {
        assert(s->start != VLC_TICK_INVALID);
        if (paused)
            s->start -= date;
        else
            s->start += date;
    }
    vlc_pw_unlock(s->context);
}

/**
 * Flushes (discards) all pending audio buffers.
 */
static void vlc_pw_stream_flush(struct vlc_pw_stream *s, bool seeking)
{
    vlc_pw_lock(s->context);
    bool hold = seeking && s->encoding == SPA_AUDIO_IEC958_CODEC_TRUEHD &&
                s->stride == 16 && (s->time.injected || s->hold_until) &&
                vlc_pw_stream_get_state(s) == PW_STREAM_STATE_STREAMING;
    vlc_frame_ChainRelease(s->queue.head);
    s->queue.head = NULL;
    s->queue.tailp = &s->queue.head;
    s->queue.size = 0;
    s->time.pts = VLC_TICK_INVALID;
    s->time.injected = 0;
    s->first_pts = s->start = VLC_TICK_INVALID;
    s->starting = false;
    s->draining = false;
    s->error = false;
    pw_stream_flush(s->stream, false);
    s->hold_until = hold ? vlc_tick_now() + VLC_TICK_FROM_SEC(8) : 0;
    if (hold) {
        vlc_pw_debug(s->context, "TrueHD seek carrier active");
        pw_stream_set_active(s->stream, true);
    }
    vlc_pw_unlock(s->context);
}

/**
 * Starts draining.
 *
 * This flags the start of draining. stream_drained() will be called by the
 * thread loop whence draining completes.
 */
static void vlc_pw_stream_drain(struct vlc_pw_stream *s)
{
    vlc_pw_lock(s->context);
    bool empty = s->start == VLC_TICK_INVALID;
    s->first_pts = s->start = VLC_TICK_INVALID;
    if (vlc_pw_stream_get_state(s) == PW_STREAM_STATE_ERROR || empty)
        stream_drained(s); /* Don't wait on a failed stream */
    else if (s->queue.head == NULL)
        pw_stream_flush(s->stream, true); /* Drain now */
    else
        s->draining = true; /* Let ->process() drain */
    vlc_pw_unlock(s->context);
}

static void vlc_pw_stream_set_volume(struct vlc_pw_stream *s, float vol)
{
    const struct pw_stream_control *old;

    vol = vol * vol * vol; /* same cubic mapping as VLC's software volume */
    vlc_pw_lock(s->context);
    old = pw_stream_get_control(s->stream, SPA_PROP_channelVolumes);
    if (old != NULL) {
        float values[SPA_AUDIO_MAX_CHANNELS];
        float oldvol = 0.f;

        assert(old->n_values <= ARRAY_SIZE(values));
        /* Try to preserve the balance */
        for (size_t i = 0; i < old->n_values; i++)
            oldvol = fmaxf(oldvol, old->values[i]);

        float delta = vol - oldvol;

        for (size_t i = 0; i < old->n_values; i++)
            values[i] = fmaxf(0.f, old->values[i] + delta);

        pw_stream_set_control(s->stream, SPA_PROP_channelVolumes,
                              old->n_values, values, 0);
    }
    vlc_pw_unlock(s->context);
}

static void vlc_pw_stream_set_mute(struct vlc_pw_stream *s, bool mute)
{
    float value = mute ? 1.f : 0.f;

    vlc_pw_lock(s->context);
    pw_stream_set_control(s->stream, SPA_PROP_mute, 1, &value, 0);
    vlc_pw_unlock(s->context);
}

static void vlc_pw_stream_destroy(struct vlc_pw_stream *s)
{
    vlc_pw_stream_flush(s, false);
    vlc_pw_lock(s->context);
    pw_stream_disconnect(s->stream);
    pw_stream_destroy(s->stream);
    vlc_pw_unlock(s->context);
    free(s);
}

struct vlc_pw_aout {
    struct vlc_pw_context *context;
    struct vlc_pw_stream *stream;
    struct spa_hook listener;
    void *nodes;
    struct vlc_list node_list;
    /* "default" metadata: lets the device list show where a default-following
     * stream actually plays (upstream reported no current device at all). */
    struct pw_metadata *metadata;
    uint32_t metadata_id;
    bool metadata_seen;
    struct spa_hook metadata_listener;
    char default_sink[256];
    struct {
        uint64_t target;
        float volume;
        signed char mute;
    } initial;
};

static struct vlc_pw_stream *vlc_pw_stream_create(audio_output_t *aout,
                                           audio_sample_format_t *restrict fmt)
{
    struct vlc_pw_aout *sys = aout->sys;
    struct vlc_pw_context *ctx = sys->context;
    struct spa_audio_info_raw rawfmt = {
        .rate = fmt->i_rate,
        .channels = fmt->i_channels,
    };

    enum spa_audio_iec958_codec encoding = SPA_AUDIO_IEC958_CODEC_PCM; /* PCM by default */

    /* Map possible audio output formats */
    switch (fmt->i_format) {
        case VLC_CODEC_FL64:
            rawfmt.format = SPA_AUDIO_FORMAT_F64;
            break;
        case VLC_CODEC_FL32:
            rawfmt.format = SPA_AUDIO_FORMAT_F32;
            break;
        case VLC_CODEC_S32N:
            rawfmt.format = SPA_AUDIO_FORMAT_S32;
            break;
        case VLC_CODEC_S16N:
            rawfmt.format = SPA_AUDIO_FORMAT_S16;
            break;
        case VLC_CODEC_U8:
            rawfmt.format = SPA_AUDIO_FORMAT_U8;
            break;
        case VLC_CODEC_A52: encoding = SPA_AUDIO_IEC958_CODEC_AC3; break;
        case VLC_CODEC_EAC3: encoding = SPA_AUDIO_IEC958_CODEC_EAC3; break;
        case VLC_CODEC_DTS: encoding = SPA_AUDIO_IEC958_CODEC_DTS; break;
        case VLC_CODEC_TRUEHD: encoding = SPA_AUDIO_IEC958_CODEC_TRUEHD; break;
        case VLC_CODEC_DTSHD: encoding = SPA_AUDIO_IEC958_CODEC_DTSHD; break;
        default:
            vlc_pw_error(sys->context, "unknown format");
            errno = ENOTSUP;
            return NULL;
    }

    if (encoding != SPA_AUDIO_IEC958_CODEC_PCM)
    {
        const bool hbr = encoding == SPA_AUDIO_IEC958_CODEC_TRUEHD ||
                         encoding == SPA_AUDIO_IEC958_CODEC_DTSHD;
        if (!var_InheritBool(aout, "pipewire-passthrough") ||
            (hbr && fmt->i_rate != 48000 && fmt->i_rate != 96000 && fmt->i_rate != 192000))
        {
            errno = ENOTSUP;
            return NULL;
        }

        /* Transport clock and stride of the IEC 61937 bursts. */
        if (hbr)
            fmt->i_rate = 192000;
        else if (encoding == SPA_AUDIO_IEC958_CODEC_EAC3 && fmt->i_rate <= 48000)
            fmt->i_rate *= 4;
        fmt->i_format = VLC_CODEC_SPDIFL;
        fmt->i_bytes_per_frame = hbr ? 16 : 4;
        fmt->i_frame_length = 1;
        fmt->i_physical_channels = hbr ? AOUT_CHANS_7_1 : AOUT_CHANS_2_0;
        fmt->i_channels = hbr ? 8 : 2;
    }

    /* Map audio channels */
    if (encoding == SPA_AUDIO_IEC958_CODEC_PCM)
    {
        size_t mapped = 0;

        if (fmt->i_channels > SPA_AUDIO_MAX_CHANNELS) {
            vlc_pw_error(sys->context, "too many channels");
            errno = ENOTSUP;
            return NULL;
        }

        // NOTE: MUST match VLC (WG4) order
        static const unsigned char map[] = {
            SPA_AUDIO_CHANNEL_FL,
            SPA_AUDIO_CHANNEL_FR,
            SPA_AUDIO_CHANNEL_SL,
            SPA_AUDIO_CHANNEL_SR,
            SPA_AUDIO_CHANNEL_RL,
            SPA_AUDIO_CHANNEL_RR,
            SPA_AUDIO_CHANNEL_RC,
            SPA_AUDIO_CHANNEL_FC,
            SPA_AUDIO_CHANNEL_LFE,
        };

        static_assert (ARRAY_SIZE(map) <= ARRAY_SIZE(pi_vlc_chan_order_wg4),
                       "Array size mismatch");

        for (size_t i = 0; i < ARRAY_SIZE(map); i++)
            if (fmt->i_physical_channels & pi_vlc_chan_order_wg4[i])
                rawfmt.position[mapped++] = map[i];

        while (mapped < fmt->i_channels) {
            rawfmt.position[mapped] = SPA_AUDIO_CHANNEL_START_Aux + mapped;
            mapped++;
        }
    }

    /* Assemble the stream format */
    const struct spa_pod *params[1];
    unsigned char buf[1024];
    struct spa_pod_builder builder = SPA_POD_BUILDER_INIT(buf, sizeof (buf));

    if (encoding == SPA_AUDIO_IEC958_CODEC_PCM)
    {
        params[0] = spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat,
                                               &rawfmt);
    }
    else /* pass-through */
    {
        struct spa_audio_info_iec958 iecfmt = {
            .rate = fmt->i_rate,
            .codec = encoding
        };
        params[0] = spa_format_audio_iec958_build(&builder, SPA_PARAM_EnumFormat,
                                                  &iecfmt);
    }

    /* Assemble stream properties */
    struct pw_properties *props;

    props = pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio",
                              PW_KEY_MEDIA_CATEGORY, "Playback",
                              NULL);
    if (unlikely(props == NULL))
        return NULL;

    char *role = var_InheritString(aout, "role");
    if (role != NULL) { /* Capitalise the first character */
        pw_properties_setf(props, PW_KEY_MEDIA_ROLE, "%c%s",
                           toupper((unsigned char)role[0]), role + 1);
        free(role);
    }

    if (fmt->channel_type == AUDIO_CHANNEL_TYPE_AMBISONICS)
    {
        fmt->channel_type = AUDIO_CHANNEL_TYPE_BITMAP;

        /* Setup low latency in order to quickly react to ambisonics
         * filters viewpoint changes. */
        pw_properties_setf(props, PW_KEY_NODE_LATENCY, "%"PRId64"/%u",
                           samples_from_vlc_tick(3 * AOUT_MIN_PREPARE_TIME,
                                                 fmt->i_rate),
                           fmt->i_rate);
    }

    /* Create the stream */
    struct vlc_pw_stream *s = malloc(sizeof (*s));
    if (unlikely(s == NULL)) {
        pw_properties_free(props);
        return NULL;
    }

    enum pw_stream_flags flags =
        PW_STREAM_FLAG_AUTOCONNECT |
        PW_STREAM_FLAG_MAP_BUFFERS;
        /*PW_STREAM_FLAG_EXCLUSIVE TODO*/
    enum pw_stream_state state;

    s->context = ctx;
    s->listener = (struct spa_hook){ };
    s->hold_until = 0;
    s->stride = fmt->i_bytes_per_frame;
    s->queue.head = NULL;
    s->queue.tailp = &s->queue.head;
    s->queue.size = 0;
    s->time.pts = VLC_TICK_INVALID;
    s->time.rate = fmt->i_rate;
    s->time.injected = 0;
    s->first_pts = s->start = VLC_TICK_INVALID;
    s->starting = false;
    s->draining = false;
    s->error = false;
    s->encoding = encoding;
    s->negotiated[0] = 0;
    s->connected = false;
    s->active = false;
    s->aout = aout;

    vlc_pw_lock(s->context);
    s->stream = vlc_pw_stream_new(s->context, "audio stream", props);
    if (unlikely(s->stream == NULL)) {
        vlc_pw_unlock(s->context);
        free(s);
        return NULL;
    }

    s->follows_default = sys->initial.target == SPA_ID_INVALID;
    if (!s->follows_default || (encoding != SPA_AUDIO_IEC958_CODEC_PCM && sys->default_sink[0])) {
        char serial[21];
        const char *target = sys->default_sink;
        if (!s->follows_default) {
            snprintf(serial, sizeof(serial), "%"PRIu64, sys->initial.target);
            target = serial;
        }
        struct spa_dict_item items[] = {
            SPA_DICT_ITEM_INIT(PW_KEY_TARGET_OBJECT, target),
            /* Never send an encoded stream to a different device when the
             * selected sink supports only PCM. Let Start retry with PCM. */
            SPA_DICT_ITEM_INIT("node.dont-fallback", "true"),
            /* During an exclusive passthrough rescan WirePlumber can see
             * our own link as busy. Keep it alive. Start still bounds the
             * initial negotiation and destroys unlinked streams. */
            SPA_DICT_ITEM_INIT("node.linger", encoding == SPA_AUDIO_IEC958_CODEC_PCM ? NULL : "true"),
        };
        struct spa_dict dict = SPA_DICT_INIT(items, ARRAY_SIZE(items));

        pw_stream_update_properties(s->stream, &dict);
    }

    pw_stream_add_listener(s->stream, &s->listener, &stream_events, s);
    int ret = pw_stream_connect(s->stream, PW_DIRECTION_OUTPUT, PW_ID_ANY,
                                flags, params, ARRAY_SIZE(params));
    /* A paused encoded stream is not proof of a compatible route. Some
     * session managers leave it paused forever if no sink accepts it. */
    const vlc_tick_t deadline = vlc_tick_now() + VLC_TICK_FROM_SEC(2);
    while (ret >= 0)
    {
        state = vlc_pw_stream_get_state(s);
        if (state != PW_STREAM_STATE_CONNECTING &&
            (encoding == SPA_AUDIO_IEC958_CODEC_PCM ||
             (state != PW_STREAM_STATE_PAUSED &&
              (state != PW_STREAM_STATE_STREAMING || s->negotiated[0]))))
            break;
        vlc_tick_t left = deadline - vlc_tick_now();
        ret = left > 0 ? vlc_pw_timedwait(s->context, NS_FROM_VLC_TICK(left))
                       : -ETIMEDOUT;
    }
    if (ret < 0)
    {
        vlc_pw_debug(s->context, "stream negotiation failed: %s", strerror(-ret));
        state = PW_STREAM_STATE_ERROR;
    }
    vlc_pw_unlock(s->context);

    switch (state) {
        case PW_STREAM_STATE_PAUSED:
        case PW_STREAM_STATE_STREAMING:
            break;
        default:
            vlc_pw_stream_destroy(s);
            errno = ENOBUFS;
            return NULL;
    }

    /* Apply initial controls. The target is kept: one restart can create several
     * streams (failed passthrough, then PCM, then again after a filter restart),
     * and each must go to the selected device, not to the default. */

    if (sys->initial.mute >= 0) {
        vlc_pw_stream_set_mute(s, sys->initial.mute);
        sys->initial.mute = -1;
    }
    if (!isnan(sys->initial.volume)) {
        vlc_pw_stream_set_volume(s, sys->initial.volume);
        sys->initial.volume = NAN;
    }
    return s;
}

static void Play(audio_output_t *aout, vlc_frame_t *block, vlc_tick_t date)
{
    struct vlc_pw_aout *sys = aout->sys;
    vlc_pw_stream_play(sys->stream, block, date);
}

static void Pause(audio_output_t *aout, bool paused, vlc_tick_t date)
{
    struct vlc_pw_aout *sys = aout->sys;
    vlc_pw_stream_set_pause(sys->stream, paused, date);
}

static void Flush(audio_output_t *aout)
{
    struct vlc_pw_aout *sys = aout->sys;
    vlc_pw_stream_flush(sys->stream, true);
}

static void Drain(audio_output_t *aout)
{
    struct vlc_pw_aout *sys = aout->sys;
    vlc_pw_stream_drain(sys->stream);
}

/* The PipeWire loop lock must be held when clearing an obsolete target. */
static void clear_stream_target(struct vlc_pw_stream *stream)
{
    const struct spa_dict_item items[] = {
        SPA_DICT_ITEM_INIT(PW_KEY_TARGET_OBJECT, NULL),
        SPA_DICT_ITEM_INIT("node.dont-fallback", NULL),
    };
    const struct spa_dict dict = SPA_DICT_INIT(items, ARRAY_SIZE(items));
    pw_stream_update_properties(stream->stream, &dict);
}

static void Stop(audio_output_t *aout)
{
    struct vlc_pw_aout *sys = aout->sys;
    vlc_pw_lock(sys->context);
    struct vlc_pw_stream *stream = sys->stream;
    stream->active = false;
    sys->stream = NULL;
    vlc_pw_unlock(sys->context);
    vlc_pw_stream_destroy(stream);
    var_SetString(aout, "vlccraft-audio-status", "");
}

static int Start(audio_output_t *aout, audio_sample_format_t *restrict fmt)
{
    struct vlc_pw_aout *sys = aout->sys;

    audio_sample_format_t candidate = *fmt;
    struct vlc_pw_stream *stream = vlc_pw_stream_create(aout, &candidate);
    if (stream == NULL)
        return -errno;
    vlc_pw_lock(sys->context);
    if (vlc_pw_stream_get_state(stream) <= PW_STREAM_STATE_UNCONNECTED)
    {
        vlc_pw_unlock(sys->context);
        vlc_pw_stream_destroy(stream);
        return VLC_EGENERIC;
    }
    *fmt = candidate;
    stream->active = true;
    sys->stream = stream;
    if (!stream->follows_default && sys->initial.target == SPA_ID_INVALID
     && pw_properties_get(pw_stream_get_properties(stream->stream), PW_KEY_TARGET_OBJECT) != NULL)
        clear_stream_target(stream);
    vlc_pw_unlock(sys->context);
    return VLC_SUCCESS;
}

static int VolumeSet(audio_output_t *aout, float volume)
{
    struct vlc_pw_aout *sys = aout->sys;

    if (sys->stream != NULL) {
        vlc_pw_stream_set_volume(sys->stream, volume);
        return 0;
    }

    sys->initial.volume = volume;
    aout_VolumeReport(aout, volume);
    return 0;
}

static int MuteSet(audio_output_t *aout, bool mute)
{
    struct vlc_pw_aout *sys = aout->sys;

    if (sys->stream != NULL) {
        vlc_pw_stream_set_mute(sys->stream, mute);
        return 0;
    }

    sys->initial.mute = mute;
    aout_MuteReport(aout, mute);
    return 0;
}

struct vlc_pw_node {
    uint32_t id;
    uint64_t serial;
    char *name; /* node.name, to match the default sink */
    struct vlc_list entry;
};

static void node_free(void *p)
{
    struct vlc_pw_node *node = p;
    vlc_list_remove(&node->entry);
    free(node->name);
    free(node);
}

/* While following the system default, report the default sink as the current device. */
static void report_default(audio_output_t *aout)
{
    struct vlc_pw_aout *sys = aout->sys;

    if (sys->initial.target != SPA_ID_INVALID)
        return;

    struct vlc_pw_node *node;
    vlc_list_foreach(node, &sys->node_list, entry) {
        if (node->name != NULL && strcmp(node->name, sys->default_sink) == 0) {
            char serialstr[21];
            snprintf(serialstr, sizeof (serialstr), "%"PRIu64, node->serial);
            aout_DeviceReport(aout, serialstr);
            return;
        }
    }
    /* No default, or its node has disappeared: clear the previous device. */
    aout_DeviceReport(aout, NULL);
}

static int metadata_property(void *data, uint32_t subject, const char *key,
                             const char *type, const char *value)
{
    audio_output_t *aout = data;
    struct vlc_pw_aout *sys = aout->sys;

    if ((subject != PW_ID_CORE && subject != PW_ID_ANY)
     || (key != NULL && strcmp(key, "default.audio.sink")))
        return 0;

    char previous[sizeof(sys->default_sink)];
    memcpy(previous, sys->default_sink, sizeof(previous));
    sys->default_sink[0] = '\0';
    if (value != NULL) {
        /* value is JSON: {"name":"alsa_output..."} */
        struct spa_json it[2];
        char k[16];

        spa_json_init(&it[0], value, strlen(value));
        if (spa_json_enter_object(&it[0], &it[1]) > 0)
            while (spa_json_get_string(&it[1], k, sizeof (k)) > 0) {
                if (strcmp(k, "name") == 0) {
                    if (spa_json_get_string(&it[1], sys->default_sink,
                                            sizeof (sys->default_sink)) <= 0)
                        sys->default_sink[0] = '\0';
                    break;
                }
                const char *skip;
                if (spa_json_next(&it[1], &skip) <= 0)
                    break;
            }
    }
    report_default(aout);
    /* A new default can require PCM instead of a bitstream, or vice versa.
     * Renegotiate the device without choosing a different language or track. */
    if (sys->initial.target == SPA_ID_INVALID && sys->stream != NULL
        && sys->default_sink[0] && strcmp(previous, sys->default_sink) != 0)
        aout_RestartRequest(aout, true);
    (void) type;
    return 0;
}

static const struct pw_metadata_events metadata_events = {
    PW_VERSION_METADATA_EVENTS,
    .property = metadata_property,
};

static int node_by_id(const void *a, const void *b)
{
    const struct vlc_pw_node *na = a, *nb = b;

    if (na->id > nb->id)
        return +1;
    if (na->id < nb->id)
        return -1;
    return 0;
}

static int DeviceSelect(audio_output_t *aout, const char *name)
{
    struct vlc_pw_aout *sys = aout->sys;

    /* A running stream cannot be retargeted through its own properties (the old code set
     * object.serial, the stream's own id, which PipeWire ignores). Like alsa.c: remember the
     * target, report it, and restart the output so the new stream is created with
     * target.object set. */
    uint64_t target = SPA_ID_INVALID;
    if (name != NULL && name[0] != '\0'
     && (name[0] == '-' || !spa_atou64(name, &target, 10)))
        return VLC_EGENERIC;

    /* Registry and metadata callbacks also access the target and node list. */
    vlc_pw_lock(sys->context);
    sys->initial.target = target;
    if (target != SPA_ID_INVALID)
        aout_DeviceReport(aout, name);
    else
        report_default(aout);
    vlc_pw_unlock(sys->context);
    if (sys->stream != NULL)
        aout_RestartRequest(aout, true);
    return 0;
}

static void registry_node(audio_output_t *aout, uint32_t id, uint32_t perms,
                          uint32_t version, const struct spa_dict *props)
{
    struct vlc_pw_aout *sys = aout->sys;
    char serialstr[21];
    uint64_t serial;

    if (props == NULL)
        return;

    const char *class = spa_dict_lookup(props, PW_KEY_MEDIA_CLASS);
    if (class == NULL)
        return;
    if (strcmp(class, "Audio/Sink") && strcmp(class, "Audio/Duplex"))
        return; /* Not an audio output */
    if (!spa_atou64(spa_dict_lookup(props, PW_KEY_OBJECT_SERIAL), &serial, 0))
        return;

    const char *desc = spa_dict_lookup(props, PW_KEY_NODE_DESCRIPTION);
    if (unlikely(desc == NULL))
        desc = "???";

    struct vlc_pw_node *node = malloc(sizeof (*node));
    if (unlikely(node == NULL))
        return;

    vlc_list_init(&node->entry);
    node->id = id;
    node->serial = serial;
    const char *nodename = spa_dict_lookup(props, PW_KEY_NODE_NAME);
    node->name = nodename != NULL ? strdup(nodename) : NULL;

    struct vlc_pw_node **pp = tsearch(node, &sys->nodes, node_by_id);
    if (unlikely(pp == NULL)) { /* Memory allocation error in the tree */
        node_free(node);
        return;
    }
    if (*pp != node) { /* Existing node, update it */
        node_free(*pp);
        *pp = node;
    }

    vlc_list_append(&node->entry, &sys->node_list);
    snprintf(serialstr, sizeof (serialstr), "%"PRIu64, serial);
    aout_HotplugReport(aout, serialstr, desc);
    if (node->name != NULL && strcmp(node->name, sys->default_sink) == 0)
        report_default(aout);
    (void) perms; (void) version;
}

/**
 * Global callback.
 *
 * This gets called for every initial, then every new, object from the PipeWire
 * server. We can find the usable playback devices through this.
 */
static void registry_global(void *data, uint32_t id, uint32_t perms,
                            const char *name, uint32_t version,
                            const struct spa_dict *props)
{
    audio_output_t *aout = data;

    if (strcmp(name, PW_TYPE_INTERFACE_Node) == 0)
        registry_node(aout, id, perms, version, props);
    else if (strcmp(name, PW_TYPE_INTERFACE_Metadata) == 0 && props != NULL) {
        struct vlc_pw_aout *sys = aout->sys;
        const char *mname = spa_dict_lookup(props, PW_KEY_METADATA_NAME);

        if (sys->metadata == NULL && mname != NULL && strcmp(mname, "default") == 0) {
            sys->metadata = vlc_pw_registry_bind(sys->context, id,
                                                 PW_TYPE_INTERFACE_Metadata,
                                                 PW_VERSION_METADATA);
            if (sys->metadata != NULL) {
                const bool recreated = sys->metadata_seen;
                sys->metadata_seen = true;
                sys->metadata_id = id;
                pw_metadata_add_listener(sys->metadata, &sys->metadata_listener,
                                         &metadata_events, aout);
                /* A new policy manager can leave the old stream unlinked.
                 * sys->stream is protected by the loop lock, so its presence
                 * also guarantees the core audio stream is still alive. */
                if (recreated && sys->stream != NULL)
                    aout_RestartRequest(aout, true);
            }
        }
    }
}

/**
 * Global removal callback.
 *
 * This gets called when an object disappers. We can detect when a playback
 * device is unplugged here.
 */
static void registry_global_remove(void *data, uint32_t id)
{
    audio_output_t *aout = data;
    struct vlc_pw_aout *sys = aout->sys;
    if (sys->metadata != NULL && sys->metadata_id == id) {
        spa_hook_remove(&sys->metadata_listener);
        pw_proxy_destroy((struct pw_proxy *)sys->metadata);
        sys->metadata = NULL;
        sys->default_sink[0] = '\0';
        report_default(aout);
    }
    struct vlc_pw_node key = { .id = id };
    struct vlc_pw_node **pp = tfind(&key, &sys->nodes, node_by_id);

    if (pp != NULL) { /* A known device has been removed */
        struct vlc_pw_node *node = *pp;
        char serialstr[21];
        bool was_target = node->serial == sys->initial.target;

        snprintf(serialstr, sizeof (serialstr), "%"PRIu64, node->serial);
        aout_HotplugReport(aout, serialstr, NULL);
        tdelete(node, &sys->nodes, node_by_id);
        node_free(node);

        /* The selected device is gone: follow the system default again. */
        if (was_target) {
            sys->initial.target = SPA_ID_INVALID;
            if (sys->stream != NULL)
                clear_stream_target(sys->stream);
        }
        report_default(aout);
    }
}

static const struct pw_registry_events events = {
    PW_VERSION_REGISTRY_EVENTS,
    .global = registry_global,
    .global_remove =  registry_global_remove
};

static void Close(vlc_object_t *obj)
{
    audio_output_t *aout = (audio_output_t *)obj;
    struct vlc_pw_aout *sys = aout->sys;

    vlc_pw_lock(sys->context);
    if (sys->metadata != NULL) {
        spa_hook_remove(&sys->metadata_listener);
        pw_proxy_destroy((struct pw_proxy *)sys->metadata);
    }
    vlc_pw_unlock(sys->context);
    vlc_pw_disconnect(sys->context);
    tdestroy(sys->nodes, node_free);
    free(sys);
}

static int Open(vlc_object_t *obj)
{
    audio_output_t *aout = (audio_output_t *)obj;

    struct vlc_pw_aout *sys = malloc(sizeof (*sys));
    if (unlikely(sys == NULL))
        return VLC_ENOMEM;

    sys->context = vlc_pw_connect(obj, "audio output");
    if (sys->context == NULL) {
        free(sys);
        return -errno;
    }

    sys->initial.target = SPA_ID_INVALID;
    sys->initial.volume = NAN;
    sys->initial.mute = -1;
    sys->nodes = NULL;
    vlc_list_init(&sys->node_list);
    sys->stream = NULL;
    sys->metadata = NULL;
    sys->metadata_id = PW_ID_ANY;
    sys->metadata_seen = false;
    sys->default_sink[0] = '\0';

    aout->sys = sys;
    var_Create(aout, "vlccraft-audio-status", VLC_VAR_STRING);
    aout->start = Start;
    aout->stop = Stop;
    aout->play = Play;
    aout->pause = Pause;
    aout->flush = Flush;
    aout->drain = Drain;
    aout->volume_set = VolumeSet;
    aout->mute_set = MuteSet;
    aout->device_select = DeviceSelect;

    vlc_pw_lock(sys->context);
    vlc_pw_registry_listen(sys->context, &sys->listener, &events, aout);
    vlc_pw_roundtrip_unlocked(sys->context); /* Enumerate device nodes */
    vlc_pw_unlock(sys->context);
    return VLC_SUCCESS;
}

vlc_module_begin()
    set_shortname("PipeWire")
    set_description(N_("PipeWire audio output"))
    set_capability("audio output", 200)
    set_subcategory(SUBCAT_AUDIO_AOUT)
    add_shortcut("pipewire", "pw")
    add_bool("pipewire-passthrough", true, N_("Allow PipeWire audio passthrough"),
             N_("Try encoded audio on compatible outputs and decode to PCM otherwise."))
    set_callbacks(Open, Close)
vlc_module_end()
