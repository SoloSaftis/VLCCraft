/*****************************************************************************
 * dlna.cpp : DLNA/UPNP (renderer) sout module
 *****************************************************************************
 * Copyright © 2018 VLC authors and VideoLAN
 *
 * Authors: Shaleen Jain <shaleen@jain.sh>
 *          William Ung <william1.ung@epitech.eu>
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

#include "dlna.hpp"
#include "dlna_shared.hpp"
#include <vlc_url.h>
#include "../cast_preflight.h"

#include <vector>
#include <string>
#include <sstream>
#include <mutex>
#include <algorithm>

#include <vlc_httpd.h>
#include <vlc_input_item.h>

#include <vlc_configuration.h>
#include <vlc_cxx_helpers.hpp>
#include <vlc_dialog.h>
#include <vlc_rand.h>
#include <vlc_sout.h>
#include <vlc_block.h>

static const char* AV_TRANSPORT_SERVICE_TYPE = "urn:schemas-upnp-org:service:AVTransport:1";
static const char* CONNECTION_MANAGER_SERVICE_TYPE = "urn:schemas-upnp-org:service:ConnectionManager:1";

static const char *const ppsz_sout_options[] = {
    "ip", "port", "http-port", "video", "base_url", "url", "device-name", nullptr
};

namespace DLNA
{

struct sout_stream_id_sys_t
{
    es_format_t           fmt;
    const char            *es_id;
    sout_stream_id_sys_t  *p_sub_id;
};

class HttpFeed;

struct sout_stream_sys_t
{
    sout_stream_sys_t(int http_port, bool supports_video)
        : p_out( nullptr )
        , es_changed( true )
        , b_supports_video( supports_video )
        , perf_warning_shown( false )
        , venc_opt_idx ( -1 )
        , http_port( http_port )
    {
    }

    std::shared_ptr<MediaRenderer> renderer;
    UpnpInstanceWrapper *p_upnp;
    httpd_host_t *httpd_host = nullptr;
    HttpFeed *feed = nullptr;

    /* Shared with the DLNA demux filter: see dlna_shared.hpp. */
    dlna_shared shared {};
    vlc_object_t *shared_owner = nullptr;
    std::mutex control_lock;   /* one UPnP action at a time */
    std::string title;
    bool ended = false;        /* the input itself reached its end */
    bool paused = false;
    bool playing = false;      /* the renderer was told to play */

    /* Audio usually reaches the output before video is ready. Data waits
     * here briefly so the renderer gets one stream with every track. */
    std::vector<std::pair<sout_stream_id_sys_t *, block_t *>> pending;
    vlc_tick_t first_send = VLC_TICK_INVALID;
    bool tracksSettled();

    ProtocolPtr chooseAudioFallback() const;
    ProtocolPtr chooseVideoFallback(unsigned width = 0, unsigned height = 0) const;

    ProtocolPtr canDecodeAudio( vlc_fourcc_t i_codec ) const;
    ProtocolPtr canDecodeVideo( vlc_fourcc_t audio_codec,
                         vlc_fourcc_t video_codec,
                         unsigned width = 0, unsigned height = 0 ) const;
    bool startSoutChain( sout_stream_t* p_stream,
                         const std::vector<sout_stream_id_sys_t*> &new_streams,
                         const std::string &sout );
    void stopSoutChain( sout_stream_t* p_stream );
    sout_stream_id_sys_t *GetSubId( sout_stream_t *p_stream,
                                    sout_stream_id_sys_t *id,
                                    bool update = true );

    sout_stream_t                       *p_out;
    bool                                es_changed;
    bool                                b_supports_video;
    bool                                perf_warning_shown;
    int                                 venc_opt_idx;
    int                                 http_port;
    std::vector<sout_stream_id_sys_t*>  streams;
    std::vector<sout_stream_id_sys_t*>  out_streams;
    std::vector<protocol_info_t>        device_protocols;

private:
    std::string GetAcodecOption( sout_stream_t *, vlc_fourcc_t *, const audio_format_t *, int );
    int UpdateOutput( sout_stream_t *p_stream );

};

static char *getServerIPAddress() {
    const char *ip = UpnpGetServerIpAddress();
    if (ip == nullptr) {
        ip = UpnpGetServerIp6Address();
    }
    return ip != nullptr ? strdup(ip) : nullptr;
}

std::string dlna_write_protocol_info (const protocol_info_t info)
{
    const dlna_org_flags_t flags = DLNA_ORG_FLAG_STREAMING_TRANSFER_MODE |
                                   DLNA_ORG_FLAG_BACKGROUND_TRANSFERT_MODE |
                                   DLNA_ORG_FLAG_CONNECTION_STALL |
                                   DLNA_ORG_FLAG_DLNA_V15;
  /* A live stream: no byte or time ranges. Renderers that see range
   * support try a Range request first, and strict ones give up when it
   * fails. */
  return dlna_write_protocol_info(info, flags, DLNA_ORG_OPERATION_NONE);
}

/* The fourth field of the protocolInfo, sent back as contentFeatures. */
static std::string dlna_content_features(const protocol_info_t &info)
{
    const std::string full = dlna_write_protocol_info(info);
    const size_t colon = full.rfind(':');
    return colon == std::string::npos ? std::string() : full.substr(colon + 1);
}

std::vector<std::string> split(const std::string &s, char delim) {
    std::stringstream ss(s);
    std::string item;
    std::vector<std::string> elems;
    while (std::getline(ss, item, delim)) {
        elems.push_back(std::move(item));
    }
    return elems;
}

/* The stream the renderer fetches. The output is paced by the input clock
 * (see Control), so this only needs to bridge the time until the renderer
 * connects, and the renderers that connect twice: many TVs read the start,
 * close the connection and open it again. */
#define DLNA_FEED_HOLD_MAX  (int64_t)(64 * 1024 * 1024)
#define DLNA_FEED_COPY_MAX  (int64_t)(4 * 1024 * 1024)
#define DLNA_FEED_CHUNK     (size_t)(64 * 1024)

class HttpFeed
{
public:
    HttpFeed(vlc_object_t *obj, httpd_host_t *host, const std::string &path,
             const std::string &mime, const std::string &features)
        : obj(obj), mime(mime), features(features)
    {
        fifo = block_FifoNew();
        if (!fifo)
            throw std::bad_alloc();
        url = httpd_UrlNew(host, path.c_str(), nullptr, nullptr);
        if (!url)
        {
            block_FifoRelease(fifo);
            throw std::runtime_error("httpd_UrlNew failed");
        }
        httpd_UrlCatch(url, HTTPD_MSG_GET, Callback, (httpd_callback_sys_t *)this);
        httpd_UrlCatch(url, HTTPD_MSG_HEAD, Callback, (httpd_callback_sys_t *)this);
    }

    ~HttpFeed()
    {
        vlc_fifo_Lock(fifo);
        closed = true;
        eof = true;
        vlc_fifo_Unlock(fifo);
        vlc_fifo_Signal(fifo);
        httpd_UrlDelete(url);
        block_ChainRelease(copy);
        if (header)
            block_Release(header);
        block_FifoRelease(fifo);
    }

    void write(block_t *block)
    {
        vlc_fifo_Lock(fifo);
        if (block->i_flags & BLOCK_FLAG_HEADER)
        {
            if (header)
                block_Release(header);
            header = block;
        }
        else
        {
            /* Only when the renderer never reads: keep the newest data. */
            while (vlc_fifo_GetBytes(fifo) >= DLNA_FEED_HOLD_MAX)
            {
                block_t *old = vlc_fifo_DequeueUnlocked(fifo);
                if (!dropped)
                    msg_Warn(obj, "the renderer is not reading the stream");
                dropped = true;
                block_Release(old);
            }
            vlc_fifo_QueueUnlocked(fifo, block);
        }
        vlc_fifo_Unlock(fifo);
        vlc_fifo_Signal(fifo);
    }

    /* The mux has written everything: the renderer gets the rest, then the
     * end of the response. */
    void finish()
    {
        vlc_fifo_Lock(fifo);
        eof = true;
        vlc_fifo_Unlock(fifo);
        vlc_fifo_Signal(fifo);
    }

    /* Wait until the renderer has read everything, or the time is up. */
    bool drain(vlc_tick_t timeout)
    {
        const vlc_tick_t deadline = vlc_tick_now() + timeout;
        for (;;)
        {
            vlc_fifo_Lock(fifo);
            const bool done = served && vlc_fifo_GetBytes(fifo) == 0;
            vlc_fifo_Unlock(fifo);
            if (done)
                return true;
            if (vlc_tick_now() >= deadline)
                return false;
            vlc_tick_sleep(VLC_TICK_FROM_MS(100));
        }
    }

    bool connected()
    {
        vlc_fifo_Lock(fifo);
        const bool c = served;
        vlc_fifo_Unlock(fifo);
        return c;
    }

private:
    static int Callback(httpd_callback_sys_t *data, httpd_client_t *cl,
                        httpd_message_t *answer, const httpd_message_t *query)
    {
        return reinterpret_cast<HttpFeed *>(data)->serve(cl, answer, query);
    }

    void restoreCopy()
    {
        if (!copy)
            return;
        block_t *rest = vlc_fifo_DequeueAllUnlocked(fifo);
        vlc_fifo_QueueUnlocked(fifo, copy);
        vlc_fifo_QueueUnlocked(fifo, rest);
        copy = nullptr;
        copy_last = &copy;
        copy_size = 0;
    }

    void keepCopy(block_t *block)
    {
        while (copy && copy_size >= DLNA_FEED_COPY_MAX)
        {
            block_t *old = copy;
            copy = old->p_next;
            copy_size -= old->i_buffer;
            block_Release(old);
        }
        if (!copy)
        {
            copy_size = 0;
            copy_last = &copy;
        }
        block->p_next = nullptr;
        block_ChainLastAppend(&copy_last, block);
        copy_size += block->i_buffer;
    }

    void addHeaders(httpd_message_t *answer)
    {
        httpd_MsgAdd(answer, "Content-Type", "%s", mime.c_str());
        httpd_MsgAdd(answer, "transferMode.dlna.org", "Streaming");
        if (!features.empty())
            httpd_MsgAdd(answer, "contentFeatures.dlna.org", "%s", features.c_str());
        httpd_MsgAdd(answer, "Cache-Control", "no-cache");
        httpd_MsgAdd(answer, "Connection", "close");
    }

    int serve(httpd_client_t *cl, httpd_message_t *answer,
              const httpd_message_t *query)
    {
        if (!answer || !query || !cl)
            return VLC_SUCCESS;

        answer->i_proto   = HTTPD_PROTO_HTTP;
        answer->i_version = 0;   /* HTTP/1.0: the response ends with the connection */
        answer->i_type    = HTTPD_MSG_ANSWER;
        answer->i_status  = 200;

        if (query->i_type == HTTPD_MSG_HEAD)
        {
            addHeaders(answer);
            return VLC_SUCCESS;
        }

        vlc_fifo_Lock(fifo);
        if (answer->i_body_offset == 0)
        {
            /* A new request starts again from what the last one got. */
            restoreCopy();
            client = cl;
            served = true;
            msg_Dbg(obj, "the renderer is reading the stream");
        }

        /* The HTTP host answers every client on one thread: send what is
         * there instead of waiting for a full chunk, which takes seconds
         * at audio bitrates. */
        while (!closed && client == cl && !eof && vlc_fifo_GetBytes(fifo) == 0)
            vlc_fifo_Wait(fifo);

        block_t *out = nullptr;
        if (!closed && client == cl && vlc_fifo_GetBytes(fifo) > 0)
        {
            block_t *chain = vlc_fifo_DequeueAllUnlocked(fifo);
            size_t size = 0;
            block_t **next = &chain;
            /* Take at most a few chunks, put the rest back. */
            while (*next && size < 4 * DLNA_FEED_CHUNK)
            {
                size += (*next)->i_buffer;
                next = &(*next)->p_next;
            }
            block_t *rest = *next;
            *next = nullptr;
            vlc_fifo_QueueUnlocked(fifo, rest);
            out = block_ChainGather(chain);
        }

        const bool first = answer->i_body_offset == 0;
        if (first)
            addHeaders(answer);
        if (out)
        {
            const bool with_header = first && header;
            const size_t size = out->i_buffer + (with_header ? header->i_buffer : 0);
            answer->p_body = (uint8_t *)malloc(size);
            if (answer->p_body)
            {
                size_t at = 0;
                if (with_header)
                {
                    memcpy(answer->p_body, header->p_buffer, header->i_buffer);
                    at = header->i_buffer;
                }
                memcpy(answer->p_body + at, out->p_buffer, out->i_buffer);
                answer->i_body = size;
                answer->i_body_offset += size;
            }
            keepCopy(out);
        }
        vlc_fifo_Unlock(fifo);
        return VLC_SUCCESS;
    }

    vlc_object_t *obj;
    std::string mime;
    std::string features;
    httpd_url_t *url = nullptr;
    block_fifo_t *fifo = nullptr;
    block_t *header = nullptr;
    block_t *copy = nullptr;
    block_t **copy_last = &copy;
    int64_t copy_size = 0;
    httpd_client_t *client = nullptr;
    bool served = false;
    bool eof = false;
    bool closed = false;
    bool dropped = false;
};

/* The "dlna_http" access the mux writes into: it hands every block to the
 * feed that the output published on itself. */
struct access_sys
{
    HttpFeed *feed;
};

static ssize_t AccessWrite(sout_access_out_t *access, block_t *block)
{
    access_sys *sys = static_cast<access_sys *>(access->p_sys);
    size_t total = 0;
    while (block)
    {
        block_t *next = block->p_next;
        block->p_next = nullptr;
        total += block->i_buffer;
        sys->feed->write(block);
        block = next;
    }
    return total;
}

static int AccessControl(sout_access_out_t *, int query, va_list args)
{
    if (query == ACCESS_OUT_CONTROLS_PACE)
    {
        /* The input clock paces the output. */
        *va_arg(args, bool *) = false;
        return VLC_SUCCESS;
    }
    return VLC_EGENERIC;
}

int OpenAccess(vlc_object_t *obj)
{
    sout_access_out_t *access = reinterpret_cast<sout_access_out_t *>(obj);
    HttpFeed *feed = static_cast<HttpFeed *>(
        var_InheritAddress(access, SOUT_CFG_PREFIX "feed"));
    if (!feed)
        return VLC_EGENERIC;
    access_sys *sys = new (std::nothrow) access_sys{feed};
    if (!sys)
        return VLC_ENOMEM;
    access->p_sys = sys;
    access->pf_write = AccessWrite;
    access->pf_control = AccessControl;
    return VLC_SUCCESS;
}

void CloseAccess(vlc_object_t *obj)
{
    sout_access_out_t *access = reinterpret_cast<sout_access_out_t *>(obj);
    access_sys *sys = static_cast<access_sys *>(access->p_sys);
    sys->feed->finish();
    delete sys;
}

ProtocolPtr sout_stream_sys_t::canDecodeAudio(vlc_fourcc_t audio_codec) const
{
    for (protocol_info_t protocol : device_protocols) {
        if (protocol.profile.media == DLNA_CLASS_AUDIO
                && protocol.profile.audio_codec == audio_codec)
        {
            return std::unique_ptr<protocol_info_t>(new protocol_info_t(protocol));
        }
    }
    return nullptr;
}

/* How well a container suits a live stream: plain MPEG-TS first, then
 * streaming MP4. Timestamped TS (video/vnd.dlna.mpeg-tts) needs 192-byte
 * packets, which the TS muxer does not write. */
static int containerRank(const dlna_profile_t &p)
{
    if (p.mime.find("mpeg-tts") != std::string::npos)
        return 30;
    if (p.mux == "ts")
        return 0;
    if (p.mux == "mp4stream" || p.mux == "mp4")
        return 10;
    return 20;
}

/* How well a profile's size class suits the video: a profile named for
 * smaller pictures (CIF, QCIF, Baseline, SD) is chosen only when the video
 * fits it, or when nothing else is listed. 0x0 means the size is unknown. */
static int sizeRank(const dlna_profile_t &p, unsigned width, unsigned height)
{
    const std::string &n = p.name;
    const bool tiny = n.find("CIF") != std::string::npos || n.find("_BL_") != std::string::npos;
    const bool sd = n.find("_SD") != std::string::npos;
    if (width == 0 || height == 0)
        return tiny ? 8 : sd ? 4 : 0;
    if (tiny && (width > 352 || height > 288))
        return 8;
    if (sd && (width > 720 || height > 576))
        return 4;
    return 0;
}

ProtocolPtr sout_stream_sys_t::canDecodeVideo(vlc_fourcc_t audio_codec,
                vlc_fourcc_t video_codec, unsigned width, unsigned height) const
{
    /* The renderer lists its profiles in no useful order: take the one that
     * best suits a live stream of this size, not the first that matches. */
    const protocol_info_t *best = nullptr;
    int best_rank = 0;
    for (const protocol_info_t &protocol : device_protocols) {
        if (protocol.profile.media != DLNA_CLASS_AV
                || protocol.profile.audio_codec != audio_codec
                || protocol.profile.video_codec != video_codec)
            continue;
        const int rank = containerRank(protocol.profile)
                       + sizeRank(protocol.profile, width, height);
        if (!best || rank < best_rank)
        {
            best = &protocol;
            best_rank = rank;
        }
    }
    if (!best)
        return nullptr;
    return std::unique_ptr<protocol_info_t>(new protocol_info_t(*best));
}

/* Formats to convert to, best first. Only formats the renderer listed are
 * used; without a usable list, the formats every DLNA certified device must
 * play: MPEG-2 video in a program stream, and LPCM audio. */
static int videoRank(const dlna_profile_t &p)
{
    if (p.video_codec == VLC_CODEC_H264)
        return p.mux == "ts" ? (p.audio_codec == VLC_CODEC_MP4A ? 0 : 1)
             : p.mux == "mp4stream" ? 2 : 3;
    if (p.video_codec == VLC_CODEC_MP2V)
        return p.mux == "ts" ? 4 : 5;
    return 100;
}

static bool canEncodeAudio(vlc_fourcc_t codec)
{
    switch (codec)
    {
        case VLC_CODEC_MP4A: case VLC_CODEC_A52: case VLC_CODEC_MPGA:
        case VLC_CODEC_MP3: case VLC_CODEC_MP2: case VLC_CODEC_S16B:
            return true;
        default:
            return false;
    }
}

static int audioRank(const dlna_profile_t &p)
{
    switch (p.audio_codec)
    {
        case VLC_CODEC_MP3: case VLC_CODEC_MPGA: return 0;
        case VLC_CODEC_MP4A: return 1;
        case VLC_CODEC_S16B: return 2;
        default: return 100;
    }
}

ProtocolPtr sout_stream_sys_t::chooseVideoFallback(unsigned width, unsigned height) const
{
    const protocol_info_t *best = nullptr;
    int best_rank = 0;
    for (const protocol_info_t &proto : device_protocols)
    {
        if (proto.profile.media != DLNA_CLASS_AV || videoRank(proto.profile) >= 100
            || !canEncodeAudio(proto.profile.audio_codec)
            || proto.profile.mime.find("mpeg-tts") != std::string::npos)
            continue;
        const int rank = videoRank(proto.profile) * 10
                       + sizeRank(proto.profile, width, height);
        if (!best || rank < best_rank)
        {
            best = &proto;
            best_rank = rank;
        }
    }
    protocol_info_t chosen = best ? *best : protocol_info_t(DLNA_TRANSPORT_PROTOCOL_HTTP,
                                     DLNA_ORG_CONVERSION_TRANSCODED, mandatory_video_profile);
    chosen.ci = DLNA_ORG_CONVERSION_TRANSCODED;
    return make_protocol(chosen);
}

ProtocolPtr sout_stream_sys_t::chooseAudioFallback() const
{
    const protocol_info_t *best = nullptr;
    for (const protocol_info_t &proto : device_protocols)
        if (proto.profile.media == DLNA_CLASS_AUDIO && audioRank(proto.profile) < 100
            && (!best || audioRank(proto.profile) < audioRank(best->profile)))
            best = &proto;
    protocol_info_t chosen = best ? *best : protocol_info_t(DLNA_TRANSPORT_PROTOCOL_HTTP,
                                     DLNA_ORG_CONVERSION_TRANSCODED, mandatory_audio_profile);
    chosen.ci = DLNA_ORG_CONVERSION_TRANSCODED;
    return make_protocol(chosen);
}

bool sout_stream_sys_t::startSoutChain(sout_stream_t *p_stream,
                                       const std::vector<sout_stream_id_sys_t*> &new_streams,
                                       const std::string &sout)
{
    stopSoutChain(p_stream);
    msg_Dbg( p_stream, "Creating chain %s", sout.c_str() );
    out_streams = new_streams;

    p_out = sout_StreamChainNew(VLC_OBJECT(p_stream), sout.c_str(), nullptr);
    if (p_out == nullptr) {
        msg_Err(p_stream, "could not create sout chain:%s", sout.c_str());
        out_streams.clear();
        return false;
    }

    /* check the streams we can actually add */
    for (std::vector<sout_stream_id_sys_t*>::iterator it = out_streams.begin();
            it != out_streams.end(); )
    {
        sout_stream_id_sys_t *p_sys_id = *it;
        p_sys_id->p_sub_id = static_cast<sout_stream_id_sys_t *>(
            sout_StreamIdAdd( p_out, &p_sys_id->fmt, p_sys_id->es_id ) );
        if ( p_sys_id->p_sub_id == nullptr )
        {
            msg_Err( p_stream, "can't handle %4.4s stream",
                    (char *)&p_sys_id->fmt.i_codec );
            es_format_Clean( &p_sys_id->fmt );
            it = out_streams.erase( it );
        }
        else
            ++it;
    }

    if (out_streams.empty())
    {
        stopSoutChain( p_stream );
        return false;
    }

    return true;
}

void sout_stream_sys_t::stopSoutChain(sout_stream_t *p_stream)
{
    msg_Dbg( p_stream, "Destroying dlna sout chain");

    for ( size_t i = 0; i < out_streams.size(); i++ )
    {
        sout_StreamIdDel( p_out, out_streams[i]->p_sub_id );
        out_streams[i]->p_sub_id = nullptr;
    }
    out_streams.clear();
    sout_StreamChainDelete( p_out, nullptr );
    p_out = nullptr;
}

sout_stream_id_sys_t *sout_stream_sys_t::GetSubId( sout_stream_t *p_stream,
                                                   sout_stream_id_sys_t *id,
                                                   bool update)
{
    assert( p_stream->p_sys == this );

    if ( update && UpdateOutput( p_stream ) != VLC_SUCCESS )
        return nullptr;

    for (size_t i = 0; i < out_streams.size(); ++i)
    {
        if ( id == (sout_stream_id_sys_t*) out_streams[i] )
            return out_streams[i]->p_sub_id;
    }

    /* A track the renderer stream does not carry, such as video for an
     * audio-only renderer. */
    return nullptr;
}

std::string
sout_stream_sys_t::GetAcodecOption( sout_stream_t *p_stream, vlc_fourcc_t *p_codec_audio,
                                    const audio_format_t *p_aud, int i_quality )
{
    VLC_UNUSED(p_aud);
    VLC_UNUSED(i_quality);
    std::stringstream ssout;

    msg_Dbg( p_stream, "Converting audio to %.4s", (const char*)p_codec_audio );

    const int64_t kbps = var_GetInteger(p_stream, "cast-audio-kbps");
    switch (*p_codec_audio)
    {
        case VLC_CODEC_MP4A:
            ssout << "acodec=mp4a,aenc=avcodec{codec=aac},ab=" << kbps << ",";
            break;
        case VLC_CODEC_A52:
            ssout << "acodec=a52,aenc=avcodec{codec=ac3},ab=" << std::min<int64_t>(kbps * 2, 640) << ",";
            break;
        case VLC_CODEC_MP2:
            ssout << "acodec=mp2a,aenc=avcodec{codec=mp2},ab=" << std::min<int64_t>(kbps, 384)
                  << ",channels=2,samplerate=48000,";
            break;
        case VLC_CODEC_MP3:
        case VLC_CODEC_MPGA:
            *p_codec_audio = VLC_CODEC_MP3;
            ssout << "acodec=mp3,ab=" << std::min<int64_t>(kbps, 320) << ",channels=2,";
            break;
        case VLC_CODEC_S16B:
            /* LPCM, which every DLNA audio renderer must play. */
            ssout << "acodec=s16b,channels=2,samplerate=48000,";
            break;
        default:
            ssout << "acodec=mp4a,aenc=avcodec{codec=aac},ab=" << kbps << ",";
            *p_codec_audio = VLC_CODEC_MP4A;
            break;
    }
    return ssout.str();
}

int sout_stream_sys_t::UpdateOutput( sout_stream_t *p_stream )
{
    assert( p_stream->p_sys == this );

    if ( !es_changed )
        return VLC_SUCCESS;

    es_changed = false;

    bool canRemux = true;
    // To keep track of which stream needs transcoding if at all.
    vlc_fourcc_t i_codec_video = 0, i_codec_audio = 0;
    const es_format_t *p_original_audio = nullptr;
    const es_format_t *p_original_video = nullptr;
    std::vector<sout_stream_id_sys_t*> new_streams;

    for (sout_stream_id_sys_t *stream : streams)
    {
        const es_format_t *p_es = &stream->fmt;
        if (p_es->i_cat == AUDIO_ES)
        {
            p_original_audio = p_es;
            new_streams.push_back(stream);
        }
        else if (b_supports_video && p_es->i_cat == VIDEO_ES)
        {
            p_original_video = p_es;
            new_streams.push_back(stream);
        }
    }

    if (new_streams.empty())
        return VLC_SUCCESS;

    ProtocolPtr stream_protocol;
    // check if we have an audio only stream
    if (!p_original_video && p_original_audio)
    {
        if( !(stream_protocol = canDecodeAudio(p_original_audio->i_codec)) )
        {
            msg_Dbg( p_stream, "can't remux audio track %d codec %4.4s",
                p_original_audio->i_id, (const char*)&p_original_audio->i_codec );
            stream_protocol = chooseAudioFallback();
            canRemux = false;
        }
        else
            i_codec_audio = p_original_audio->i_codec;
    }
    // video only stream
    else if (p_original_video && !p_original_audio)
    {
        if( !(stream_protocol = canDecodeVideo(VLC_CODEC_NONE,
                        p_original_video->i_codec,
                        p_original_video->video.i_visible_width,
                        p_original_video->video.i_visible_height)) )
        {
            msg_Dbg(p_stream, "can't remux video track %d codec: %4.4s",
                p_original_video->i_id, (const char*)&p_original_video->i_codec);
            stream_protocol = chooseVideoFallback(p_original_video->video.i_visible_width,
                                                  p_original_video->video.i_visible_height);
            canRemux = false;
        }
        else
            i_codec_video = p_original_video->i_codec;
    }
    else
    {
        if( !(stream_protocol = canDecodeVideo( p_original_audio->i_codec,
                        p_original_video->i_codec,
                        p_original_video->video.i_visible_width,
                        p_original_video->video.i_visible_height)) )
        {
            msg_Dbg(p_stream, "can't remux video track %d with audio: %4.4s and video: %4.4s",
                p_original_video->i_id, (const char*)&p_original_audio->i_codec,
                    (const char*)&p_original_video->i_codec);
            stream_protocol = chooseVideoFallback(p_original_video->video.i_visible_width,
                                                  p_original_video->video.i_visible_height);
            canRemux = false;

            // check which codec needs transcoding
            if (stream_protocol->profile.audio_codec == p_original_audio->i_codec)
                i_codec_audio = p_original_audio->i_codec;
            if (stream_protocol->profile.video_codec == p_original_video->i_codec)
                i_codec_video = p_original_video->i_codec;
        }
        else
        {
            i_codec_audio = p_original_audio->i_codec;
            i_codec_video = p_original_video->i_codec;
        }
    }

    msg_Dbg( p_stream, "using DLNA profile %s:%s",
                stream_protocol->profile.mime.c_str(),
                stream_protocol->profile.name.c_str() );

    std::ostringstream ssout;
    if ( !canRemux )
    {
        if ( !perf_warning_shown && i_codec_video == 0 && p_original_video
          && var_InheritInteger( p_stream, RENDERER_CFG_PREFIX "show-perf-warning" ) )
        {
            int res = vlc_dialog_wait_question( p_stream,
                          VLC_DIALOG_QUESTION_WARNING,
                         _("Cancel"), _("OK"), _("OK, don't warn me again"),
                         _("Performance warning"),
                         _("Casting this video requires conversion. "
                           "This conversion can use all the available power and "
                           "could quickly drain your battery." ) );
            perf_warning_shown = true;
            if ( res <= 0 )
                 return VLC_EGENERIC;
            if ( res == 2 )
                config_PutInt(RENDERER_CFG_PREFIX "show-perf-warning", 0 );
        }

        int i_quality = vlc_sout_renderer_ResolveConversionQuality(
            var_InheritInteger( p_stream, SOUT_CFG_PREFIX "conversion-quality" ) );

        if (i_quality == CONVERSION_QUALITY_UHD && var_GetInteger(p_stream, "cast-uhd-kbps") < 12000)
            i_quality = CONVERSION_QUALITY_DEFAULT;
        /* TODO: provide audio samplerate and channels */
        ssout << "transcode{";
        if ( i_codec_audio == 0 && p_original_audio )
        {
            i_codec_audio = stream_protocol->profile.audio_codec;
            ssout << GetAcodecOption( p_stream, &i_codec_audio,
                                      &p_original_audio->audio, i_quality );
        }
        if ( i_codec_video == 0 && p_original_video )
        {
            i_codec_video = stream_protocol->profile.video_codec;
            try {
                ssout << vlc_sout_renderer_GetVcodecOption( p_stream,
                                        { i_codec_video },
                                        &i_codec_video,
                                        &p_original_video->video, i_quality );
            } catch(const std::exception& e) {
                msg_Err( p_stream, "cannot convert the video for this renderer: %s", e.what() );
                return VLC_EGENERIC ;
            }
            /* The MPEG-2 program stream profiles are standard definition. */
            if ( stream_protocol->profile.mux == "ps" )
                ssout << ( stream_protocol->profile.name == "MPEG_PS_NTSC"
                           ? "maxwidth=720,maxheight=480,fps=29.97,"
                           : "maxwidth=720,maxheight=576,fps=25," );
        }
        ssout << "}:";
    }

    std::ostringstream ss;
    ss << "/dlna"
       << "/" << vlc_tick_now()
       << "/" << static_cast<uint64_t>( vlc_mrand48() )
       << "/stream";
    std::string root_url = ss.str();

    ssout << "http{dst=:" << http_port << root_url
          << ",mux=" << stream_protocol->profile.mux
          << ",access=dlna_http}";

    /* The renderer reads from this feed; the mux writes into it through the
     * dlna_http access, which finds it on this object. */
    /* Close the old chain first: its access still writes to the old feed. */
    if (p_out)
        stopSoutChain(p_stream);
    delete feed;
    feed = nullptr;
    try {
        feed = new HttpFeed(VLC_OBJECT(p_stream), httpd_host, root_url,
                            stream_protocol->profile.mime,
                            dlna_content_features(*stream_protocol));
    } catch (const std::exception &e) {
        msg_Err(p_stream, "cannot serve the stream: %s", e.what());
        return VLC_EGENERIC;
    }
    var_SetAddress(p_stream, SOUT_CFG_PREFIX "feed", feed);

    auto ip = vlc::wrap_cptr<char>(getServerIPAddress());
    if (ip == nullptr)
    {
        msg_Err(p_stream, "could not get the local ip address");
        return VLC_EGENERIC;
    }

    char *uri;
    if (asprintf(&uri, "http://%s:%d%s", ip.get(), http_port, root_url.c_str()) < 0) {
        return VLC_ENOMEM;
    }

    if ( !startSoutChain( p_stream, new_streams, ssout.str() ) ) {
        free(uri);
        return VLC_EGENERIC;
    }

    {
        std::lock_guard<std::mutex> lock(control_lock);
        renderer->PrepareForConnection(dlna_write_protocol_info(*stream_protocol).c_str());

        msg_Dbg(p_stream, "AVTransportURI: %s", uri);
        renderer->Stop();
        const int set = renderer->SetAVTransportURI(uri, *stream_protocol, title);
        const int play = renderer->Play("1");
        playing = set == VLC_SUCCESS && play == VLC_SUCCESS;
        if (!playing)
            msg_Err(p_stream, "the renderer refused the stream");
        else if (paused && renderer->Pause() == VLC_SUCCESS)
            msg_Dbg(p_stream, "the renderer starts paused");
    }

    free(uri);
    return VLC_SUCCESS;
}

char *MediaRenderer::getServiceURL(const char* type, const char *service)
{
    IXML_Document *p_description_doc = nullptr;
    if (UpnpDownloadXmlDoc(device_url.c_str(), &p_description_doc) != UPNP_E_SUCCESS)
        return nullptr;

    IXML_NodeList* p_device_list = ixmlDocument_getElementsByTagName( p_description_doc, "device");
    free(p_description_doc);
    if ( !p_device_list )
        return nullptr;

    for (unsigned int i = 0; i < ixmlNodeList_length(p_device_list); ++i)
    {
        IXML_Element* p_device_element = ( IXML_Element* ) ixmlNodeList_item( p_device_list, i );
        if( !p_device_element )
            continue;

        IXML_NodeList* p_service_list = ixmlElement_getElementsByTagName( p_device_element, "service" );
        if ( !p_service_list )
            continue;
        for ( unsigned int j = 0; j < ixmlNodeList_length( p_service_list ); j++ )
        {
            IXML_Element* p_service_element = (IXML_Element*)ixmlNodeList_item( p_service_list, j );

            const char* psz_service_type = xml_getChildElementValue( p_service_element, "serviceType" );
            if ( !psz_service_type || !strstr(psz_service_type, type))
                continue;
            const char* psz_control_url = xml_getChildElementValue( p_service_element,
                                                                    service );
            if ( !psz_control_url )
                continue;

            char* psz_url = NULL;
            if ( UpnpResolveURL2( base_url.c_str(), psz_control_url, &psz_url ) == UPNP_E_SUCCESS )
                return psz_url;
            return nullptr;
        }
    }
    return nullptr;
}

/**
 * Send an action to the control url of the service specified.
 *
 * \return the response as a IXML document or nullptr for failure
 **/
IXML_Document *MediaRenderer::SendAction(const char* action_name,const char *service_type,
                    std::list<std::pair<const char*, const char*>> arguments)
{
    /* Create action */
    IXML_Document *action = UpnpMakeAction(action_name, service_type, 0, nullptr);

    /* Add argument to action */
    for (std::pair<const char*, const char*> arg : arguments) {
      const char *arg_name, *arg_val;
      arg_name = arg.first;
      arg_val  = arg.second;
      UpnpAddToAction(&action, action_name, service_type, arg_name, arg_val);
    }

    /* Get the controlURL of the service */
    char *control_url = getServiceURL(service_type, "controlURL");

    /* Send action */
    IXML_Document *response = nullptr;
    int ret = UpnpSendAction(handle, control_url, service_type,
                                    nullptr, action, &response);

    /* Free action */
    ixmlDocument_free(action);
    free(control_url);

    if (ret != UPNP_E_SUCCESS) {
        msg_Err(parent, "Unable to send action: %s (%d: %s) response: %s",
                action_name, ret, UpnpGetErrorMessage(ret), ixmlPrintDocument(response));
        if (response) ixmlDocument_free(response);
        return nullptr;
    }

    return response;
}

int MediaRenderer::Play(const char *speed)
{
    std::list<std::pair<const char*, const char*>> arg_list = {
        {"InstanceID", AVTransportID.c_str()},
        {"Speed", speed},
    };

    IXML_Document *p_response = SendAction("Play", AV_TRANSPORT_SERVICE_TYPE, arg_list);
    if(!p_response)
    {
        return VLC_EGENERIC;
    }
    ixmlDocument_free(p_response);
    return VLC_SUCCESS;
}

int MediaRenderer::Pause()
{
    std::list<std::pair<const char*, const char*>> arg_list = {
        {"InstanceID", AVTransportID.c_str()},
    };

    IXML_Document *p_response = SendAction("Pause", AV_TRANSPORT_SERVICE_TYPE, arg_list);
    if(!p_response)
        return VLC_EGENERIC;
    ixmlDocument_free(p_response);
    return VLC_SUCCESS;
}

bool HasVideoSink(const std::vector<protocol_info_t> &protocols)
{
    for (const protocol_info_t &proto : protocols)
        if (proto.profile.media == DLNA_CLASS_AV)
            return true;
    return false;
}

int MediaRenderer::Stop()
{
    std::list<std::pair<const char*, const char*>> arg_list = {
        {"InstanceID", AVTransportID.c_str()},
    };

    IXML_Document *p_response = SendAction("Stop", AV_TRANSPORT_SERVICE_TYPE, arg_list);
    if(!p_response)
    {
        return VLC_EGENERIC;
    }
    ixmlDocument_free(p_response);
    return VLC_SUCCESS;
}

std::vector<protocol_info_t> MediaRenderer::GetProtocolInfo()
{
    std::string protocol_csv;
    std::vector<protocol_info_t> supported_protocols;
    std::list<std::pair<const char*, const char*>> arg_list;

    IXML_Document *response = SendAction("GetProtocolInfo",
                                CONNECTION_MANAGER_SERVICE_TYPE, arg_list);
    if(!response)
    {
        return supported_protocols;
    }

    // Get the CSV list of protocols/profiles supported by the device
    IXML_NodeList *protocol_list = ixmlDocument_getElementsByTagName( response , "Sink" );
    if( protocol_list )
    {
        IXML_Node* protocol_node = ixmlNodeList_item( protocol_list, 0 );
        if ( protocol_node )
        {
            IXML_Node* p_text_node = ixmlNode_getFirstChild( protocol_node );
            if ( p_text_node )
            {
                protocol_csv.assign(ixmlNode_getNodeValue( p_text_node ));
            }
        }
        ixmlNodeList_free( protocol_list);
    }
    ixmlDocument_free(response);

    msg_Dbg(parent, "Device supports protocols: %s", protocol_csv.c_str());
    // parse the CSV list
    // format: <transportProtocol>:<network>:<mime>:<additionalInfo>
    std::vector<std::string> protocols = split(protocol_csv, ',');
    for (std::string protocol : protocols ) {
        std::vector<std::string> protocol_info = split(protocol, ':');

        // We only support http transport for now.
        if (protocol_info.size() == 4 && protocol_info.at(0) == "http-get")
        {
            protocol_info_t proto;

            // Get the DLNA profile name
            std::string profile_name;
            std::string tag = "DLNA.ORG_PN=";
            std::size_t index = protocol_info.at(3).find(tag);

            if (protocol_info.at(3) == "*")
            {
               profile_name = "*";
            }
            else if (index != std::string::npos)
            {
                const std::size_t start = index + tag.length();
                const std::size_t end = protocol_info.at(3).find(';', start);
                profile_name = protocol_info.at(3).substr(start,
                    end == std::string::npos ? std::string::npos : end - start);
            }

            // Match our supported profiles to device profiles
            // LPCM is listed with its rate and channels: audio/L16;rate=...
            const std::string mime = protocol_info.at(2);
            const std::string base = mime.substr(0, mime.find(';'));
            for (dlna_profile_t profile : dlna_profile_list) {
                const std::string profile_base = profile.mime.substr(0, profile.mime.find(';'));
                const bool same_mime = mime == profile.mime
                    || (base == "audio/L16" && profile_base == base);
                if (same_mime
                        && (profile_name == profile.name || profile_name == "*"
                            || profile.name == "*"))
                {
                    proto.profile = std::move(profile);
                    supported_protocols.push_back(proto);
                    // we do not break here to account for wildcards
                    // as protocolInfo's fourth field aka <additionalInfo>
                }
            }
        }
    }

    msg_Dbg( parent , "Got %zu supported profiles", supported_protocols.size() );
    return supported_protocols;
}

int MediaRenderer::PrepareForConnection(const char* protocol_str)
{
    std::list<std::pair<const char*, const char*>> arg_list = {
        { "PeerConnectionID", "-1" },
        { "PeerConnectionManager", "" },
        { "Direction", "Input" },
        { "RemoteProtocolInfo", protocol_str },
    };

    IXML_Document *response = SendAction("PrepareForConnection",
                                    CONNECTION_MANAGER_SERVICE_TYPE, arg_list);
    if(!response)
    {
        return VLC_EGENERIC;
    }

    msg_Dbg(parent, "PrepareForConnection response: %s",
                                    ixmlPrintDocument(response));

    IXML_NodeList *node_list =
            ixmlDocument_getElementsByTagName(response , "ConnectionID");
    if (node_list)
    {
        IXML_Node* node = ixmlNodeList_item(node_list, 0);
        if (node)
        {
            IXML_Node* p_text_node = ixmlNode_getFirstChild(node);
            if (p_text_node)
            {
                ConnectionID.assign(ixmlNode_getNodeValue(p_text_node));
            }
        }
        ixmlNodeList_free(node_list);
    }

    node_list =
            ixmlDocument_getElementsByTagName(response , "AVTransportID");
    if (node_list)
    {
        IXML_Node* node = ixmlNodeList_item(node_list, 0);
        if (node)
        {
            IXML_Node* p_text_node = ixmlNode_getFirstChild(node);
            if (p_text_node)
            {
                AVTransportID.assign(ixmlNode_getNodeValue(p_text_node));
            }
        }
        ixmlNodeList_free(node_list);
    }

    node_list =
            ixmlDocument_getElementsByTagName(response , "RcsID");
    if (node_list)
    {
        IXML_Node* node = ixmlNodeList_item(node_list, 0);
        if (node)
        {
            IXML_Node* p_text_node = ixmlNode_getFirstChild(node);
            if (p_text_node)
            {
                RcsID.assign(ixmlNode_getNodeValue(p_text_node));
            }
        }
        ixmlNodeList_free(node_list);
    }

    ixmlDocument_free(response);
    return VLC_SUCCESS;
}

int MediaRenderer::ConnectionComplete()
{
    std::list<std::pair<const char*, const char*>> arg_list = {
        {"ConnectionID", ConnectionID.c_str()},
    };

    IXML_Document *p_response = SendAction("ConnectionComplete",
                                    CONNECTION_MANAGER_SERVICE_TYPE, arg_list);
    if(!p_response)
    {
        return VLC_EGENERIC;
    }

    ixmlDocument_free(p_response);
    return VLC_SUCCESS;
}

static std::string xmlEscape(const std::string &in)
{
    std::string out;
    for (char c : in)
        switch (c)
        {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&apos;"; break;
            default: out += c;
        }
    return out;
}

int MediaRenderer::SetAVTransportURI(const char* uri, const protocol_info_t& proto,
                                     const std::string &title)
{
    static const char didl[] =
        "<DIDL-Lite "
        "xmlns:dc=\"http://purl.org/dc/elements/1.1/\" "
        "xmlns=\"urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/\" "
        "xmlns:upnp=\"urn:schemas-upnp-org:metadata-1-0/upnp/\" "
        "xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\">"
        "<item id=\"f-0\" parentID=\"0\" restricted=\"0\">"
        "<dc:title>%s</dc:title>"
        "<upnp:class>%s</upnp:class>"
        "<res protocolInfo=\"%s\">%s</res>"
        "</item>"
        "</DIDL-Lite>";

    bool audio = proto.profile.media == DLNA_CLASS_AUDIO;
    std::string dlna_protocol = dlna_write_protocol_info(proto);

    const std::string shown = xmlEscape(!title.empty() ? title
                                        : audio ? "Audio" : "Video");
    const std::string uri_xml = xmlEscape(uri);
    char *meta_data;
    if (asprintf(&meta_data, didl,
                shown.c_str(),
                audio ? "object.item.audioItem" : "object.item.videoItem",
                dlna_protocol.c_str(),
                uri_xml.c_str()) < 0) {
        return VLC_ENOMEM;
    }

    msg_Dbg(parent, "didl: %s", meta_data);
    std::list<std::pair<const char*, const char*>> arg_list = {
        {"InstanceID", AVTransportID.c_str()},
        {"CurrentURI", uri},
        {"CurrentURIMetaData", meta_data},
    };

    IXML_Document *p_response = SendAction("SetAVTransportURI",
                                    AV_TRANSPORT_SERVICE_TYPE, arg_list);

    free(meta_data);
    if(!p_response)
    {
        return VLC_EGENERIC;
    }
    ixmlDocument_free(p_response);
    return VLC_SUCCESS;
}

static void *
Add(sout_stream_t *p_stream, const es_format_t *p_fmt, const char *es_id)
{
    sout_stream_sys_t *p_sys = static_cast<sout_stream_sys_t *>( p_stream->p_sys );

    /* An audio-only renderer still accepts the video track and drops its
     * data: a refused track leaves the input waiting for it. */
    sout_stream_id_sys_t *p_sys_id = (sout_stream_id_sys_t *)malloc(sizeof(sout_stream_id_sys_t));
    if(p_sys_id != nullptr)
    {
        es_format_Copy(&p_sys_id->fmt, p_fmt);
        p_sys_id->es_id = es_id;
        p_sys_id->p_sub_id = nullptr;
        p_sys->streams.push_back(p_sys_id);
        /* Only tracks the renderer stream carries restart it. */
        if (p_fmt->i_cat == AUDIO_ES
            || (p_fmt->i_cat == VIDEO_ES && p_sys->b_supports_video))
            p_sys->es_changed = true;
    }
    return p_sys_id;
}

bool sout_stream_sys_t::tracksSettled()
{
    if (p_out && !es_changed)
        return true;
    bool audio = false, video = false;
    for (const sout_stream_id_sys_t *s : streams)
    {
        audio |= s->fmt.i_cat == AUDIO_ES;
        video |= s->fmt.i_cat == VIDEO_ES;
    }
    if (audio && (video || !b_supports_video))
        return true;
    const vlc_tick_t now = vlc_tick_now();
    if (first_send == VLC_TICK_INVALID)
        first_send = now;
    return now - first_send >= VLC_TICK_FROM_MS(1500);
}

static int Send(sout_stream_t *p_stream, void *id,
                block_t *p_buffer)
{
    sout_stream_sys_t *p_sys = static_cast<sout_stream_sys_t *>( p_stream->p_sys );
    sout_stream_id_sys_t *id_sys = static_cast<sout_stream_id_sys_t*>( id );

    if ( !p_sys->tracksSettled() )
    {
        p_sys->pending.emplace_back( id_sys, p_buffer );
        return VLC_SUCCESS;
    }

    std::vector<std::pair<sout_stream_id_sys_t *, block_t *>> queued;
    queued.swap( p_sys->pending );
    queued.emplace_back( id_sys, p_buffer );
    for ( auto &entry : queued )
    {
        sout_stream_id_sys_t *sub = p_sys->GetSubId( p_stream, entry.first );
        /* A track the renderer stream could not take: drop its data, but keep
         * the track, so a later stream can still carry it. */
        if ( sub == nullptr )
            block_Release( entry.second );
        else
            sout_StreamIdSend( p_sys->p_out, sub, entry.second );
    }
    return VLC_SUCCESS;
}

static void Flush( sout_stream_t *p_stream, void *id )
{
    sout_stream_sys_t *p_sys = static_cast<sout_stream_sys_t *>( p_stream->p_sys );
    sout_stream_id_sys_t *id_sys = static_cast<sout_stream_id_sys_t*>( id );

    id_sys = p_sys->GetSubId( p_stream, id_sys, false );
    if ( id_sys == nullptr )
        return;

    sout_StreamFlush( p_sys->p_out, id_sys );
    p_sys->stopSoutChain( p_stream );
    p_sys->es_changed = true;
}

static void Del(sout_stream_t *p_stream, void *_id)
{
    sout_stream_sys_t *p_sys = static_cast<sout_stream_sys_t *>( p_stream->p_sys );
    sout_stream_id_sys_t *id = static_cast<sout_stream_id_sys_t *>( _id );

    for ( auto it = p_sys->pending.begin(); it != p_sys->pending.end(); )
        if ( it->first == id )
        {
            block_Release( it->second );
            it = p_sys->pending.erase( it );
        }
        else
            ++it;

    for (auto it = p_sys->streams.begin(); it != p_sys->streams.end(); ++it)
    {
        sout_stream_id_sys_t *p_sys_id = *it;
        if ( p_sys_id == id )
        {
            if ( p_sys_id->p_sub_id != nullptr )
            {
                sout_StreamIdDel( p_sys->p_out, p_sys_id->p_sub_id );
                for (auto out_it = p_sys->out_streams.begin();
                     out_it != p_sys->out_streams.end(); ++out_it)
                {
                    if (*out_it == id)
                    {
                        p_sys->out_streams.erase(out_it);
                        break;
                    }
                }
            }

            es_format_Clean( &p_sys_id->fmt );
            free( p_sys_id );
            p_sys->streams.erase( it );
            break;
        }
    }

    if (p_sys->out_streams.empty())
    {
        p_sys->stopSoutChain(p_stream);
        HttpFeed *feed = p_sys->feed;
        p_sys->feed = nullptr;
        var_SetAddress(p_stream, SOUT_CFG_PREFIX "feed", nullptr);
        /* At the real end of the media, the renderer still has to fetch what
         * the input clock sent ahead; it then ends playback by itself. */
        if (feed && p_sys->ended && feed->connected()
            && feed->drain(VLC_TICK_FROM_SEC(30)))
            msg_Dbg(p_stream, "the renderer has the whole stream");
        else
        {
            std::lock_guard<std::mutex> lock(p_sys->control_lock);
            p_sys->renderer->Stop();
            p_sys->playing = false;
        }
        delete feed;
    }
}

/* Called by the DLNA demux filter, from the input thread. */
static void SetPause(void *opaque, bool paused)
{
    sout_stream_t *p_stream = static_cast<sout_stream_t *>(opaque);
    sout_stream_sys_t *p_sys = static_cast<sout_stream_sys_t *>(p_stream->p_sys);
    std::lock_guard<std::mutex> lock(p_sys->control_lock);
    if (p_sys->paused == paused)
        return;
    p_sys->paused = paused;
    if (!p_sys->playing)
        return;
    const int ret = paused ? p_sys->renderer->Pause() : p_sys->renderer->Play("1");
    msg_Dbg(p_stream, "renderer %s%s", paused ? "paused" : "resumed",
            ret == VLC_SUCCESS ? "" : " (refused)");
}

static void SetTitle(void *opaque, const char *title)
{
    sout_stream_t *p_stream = static_cast<sout_stream_t *>(opaque);
    sout_stream_sys_t *p_sys = static_cast<sout_stream_sys_t *>(p_stream->p_sys);
    std::lock_guard<std::mutex> lock(p_sys->control_lock);
    p_sys->title = title ? title : "";
}

static void SetEnded(void *opaque, bool ended)
{
    sout_stream_t *p_stream = static_cast<sout_stream_t *>(opaque);
    sout_stream_sys_t *p_sys = static_cast<sout_stream_sys_t *>(p_stream->p_sys);
    p_sys->ended = ended;
}

static int Control(sout_stream_t *, int query, va_list args)
{
    if (query == SOUT_STREAM_IS_SYNCHRONOUS)
    {
        /* Send at playback speed, like local playback: pause, seeking and
         * the position shown stay right, and no renderer has to buffer a
         * whole film. */
        *va_arg(args, bool *) = true;
        return VLC_SUCCESS;
    }
    return VLC_EGENERIC;
}

static void CloseSout( sout_stream_t *p_stream )
{
    sout_stream_sys_t *p_sys = static_cast<sout_stream_sys_t *>( p_stream->p_sys );

    if (p_sys->shared_owner)
    {
        var_SetAddress(p_sys->shared_owner, DLNA_SHARED_VAR_NAME, nullptr);
        var_Destroy(p_sys->shared_owner, DLNA_SHARED_VAR_NAME);
    }
    for (auto &entry : p_sys->pending)
        block_Release(entry.second);
    p_sys->pending.clear();
    if (p_sys->p_out)
        p_sys->stopSoutChain(p_stream);
    delete p_sys->feed;
    p_sys->feed = nullptr;
    {
        std::lock_guard<std::mutex> lock(p_sys->control_lock);
        if (p_sys->playing && !p_sys->ended)
            p_sys->renderer->Stop();
        p_sys->renderer->ConnectionComplete();
    }
    var_Destroy(p_stream, SOUT_CFG_PREFIX "feed");
    if (p_sys->httpd_host)
        httpd_HostDelete(p_sys->httpd_host);
    var_Destroy(p_stream, "http-port");
    p_sys->p_upnp->release();
    delete p_sys;
}

static const struct sout_stream_operations ops = [] {
    struct sout_stream_operations ops {};
    ops.add = Add;
    ops.del = Del;
    ops.send = Send;
    ops.flush = Flush;
    ops.control = Control;
    ops.close = CloseSout;
    return ops;
}();

int OpenSout( vlc_object_t *p_this )
{
    sout_stream_t *p_stream = reinterpret_cast<sout_stream_t*>(p_this);
    sout_stream_sys_t *p_sys = nullptr;

    config_ChainParse(p_stream, SOUT_CFG_PREFIX, ppsz_sout_options, p_stream->p_cfg);

    int http_port = var_InheritInteger(p_stream, SOUT_CFG_PREFIX "http-port");
    bool b_supports_video = var_GetBool(p_stream, SOUT_CFG_PREFIX "video");
    auto base_url = vlc::wrap_cptr(
        var_GetNonEmptyString(p_stream, SOUT_CFG_PREFIX "base_url"));
    auto device_url = vlc::wrap_cptr(
        var_GetNonEmptyString(p_stream, SOUT_CFG_PREFIX "url"));
    if ( device_url == nullptr)
    {
        msg_Err( p_stream, "missing Url" );
        goto error;
    }

    {
        vlc_url_t url;
        vlc_UrlParse(&url, device_url.get());
        auto model = vlc::wrap_cptr(var_GetNonEmptyString(p_stream, SOUT_CFG_PREFIX "device-name"));
        cast_preflight(p_stream, url.psz_host, model.get());
        vlc_UrlClean(&url);
    }
    try {
        p_sys = new sout_stream_sys_t(http_port, b_supports_video);
    }
    catch ( const std::exception& ex ) {
        msg_Err( p_stream, "Failed to instantiate sout_stream_sys_t: %s", ex.what() );
        return VLC_EGENERIC;
    }

    p_sys->p_upnp = UpnpInstanceWrapper::get( p_this );
    if ( !p_sys->p_upnp )
        goto error;
    try {
        p_sys->renderer = std::make_shared<MediaRenderer>(VLC_OBJECT(p_stream),
                            p_sys->p_upnp, base_url.get(), device_url.get());
    }
    catch ( const std::bad_alloc& ) {
        msg_Err( p_stream, "Failed to create a MediaRenderer");
        p_sys->p_upnp->release();
        goto error;
    }

    p_sys->device_protocols = p_sys->renderer->GetProtocolInfo();

    var_Create(p_stream, "http-port", VLC_VAR_INTEGER);
    var_SetInteger(p_stream, "http-port", http_port);
    p_sys->httpd_host = vlc_http_HostNew(VLC_OBJECT(p_stream));
    if (!p_sys->httpd_host)
    {
        msg_Err(p_stream, "cannot listen on HTTP port %d", http_port);
        p_sys->p_upnp->release();
        goto error;
    }
    var_Create(p_stream, SOUT_CFG_PREFIX "feed", VLC_VAR_ADDRESS);

    p_stream->p_sys = p_sys;
    p_stream->ops = &ops;

    /* Publish the controls for the DLNA demux filter on the player, where
     * Google Cast publishes its own. */
    p_sys->shared = { p_stream, SetPause, SetTitle, SetEnded };
    {
        vlc_object_t *owner = vlc_object_parent(vlc_object_parent(p_stream));
        if (owner && var_Type(owner, DLNA_SHARED_VAR_NAME) == 0
            && var_Create(owner, DLNA_SHARED_VAR_NAME, VLC_VAR_ADDRESS) == VLC_SUCCESS)
        {
            var_SetAddress(owner, DLNA_SHARED_VAR_NAME, &p_sys->shared);
            p_sys->shared_owner = owner;
            msg_Dbg(p_stream, "controls published on the %s", vlc_object_typename(owner));
        }
    }

    return VLC_SUCCESS;

error:
    delete p_sys;
    return VLC_EGENERIC;
}

}
