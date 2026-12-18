/*****************************************************************************
 * cast.cpp: Chromecast sout module for vlc
 *****************************************************************************
 * Copyright © 2014-2015 VideoLAN
 *
 * Authors: Adrien Maglo <magsoft@videolan.org>
 *          Jean-Baptiste Kempf <jb@videolan.org>
 *          Steve Lhomme <robux4@videolabs.io>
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

/*****************************************************************************
 * Preamble
 *****************************************************************************/

#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include <algorithm>
#include "../renderer_common.hpp"
#include "chromecast.h"
#include <vlc_configuration.h>
#include <vlc_dialog.h>

#include <vlc_sout.h>
#include <vlc_block.h>
#include <vlc_modules.h>
#include <vlc_httpd.h>

#include <cassert>

#include "retry.hpp"
#include "../cast_preflight.h"

namespace {

static constexpr vlc_tick_t CHROMECAST_HANDOFF_ATTACH_TIMEOUT = VLC_TICK_FROM_SEC(5);

#define SOUT_CFG_PREFIX "sout-chromecast-"

// Instance snapshot for the local status panel. The proxy sees the formats
// actually accepted by the muxer, including fallback encoders. No media URL,
// source path or receiver IP is needed.
class CastStats
{
    static constexpr const char *variable = "vlccraft-cast-stats";
    vlc_object_t *instance = nullptr;
    vlc_mutex_t lock;
    char *device = nullptr;
    sout_stream_t *owner = nullptr;
    cast_rate feedback{};
    unsigned port = 0, decoder = 0;
    char *basis = nullptr;
    char video[128]{}, audio[128]{}, scale[80]{}, source[260]{};
    char speed[48]{}, bitrate[48]{}, sampled[32]{};
    unsigned width = 0, height = 0;
    int conversion = 0;
    bool hasVideo = false;
    uint64_t bytes = 0;
    vlc_tick_t start = VLC_TICK_INVALID;

    static const char *codec(const es_format_t &fmt)
    {
        switch (fmt.i_codec) {
            case VLC_CODEC_MPGV:
            case VLC_CODEC_MP2V: return "MPEG-2";
            case VLC_CODEC_VC1: return "VC-1";
            case VLC_CODEC_H264: return "H.264";
            case VLC_CODEC_HEVC: return "HEVC";
            case VLC_CODEC_VP8: return "VP8";
            case VLC_CODEC_VP9: return "VP9";
            case VLC_CODEC_AV1: return "AV1";
            case VLC_CODEC_MP4A: return "AAC";
            case VLC_CODEC_A52: return "AC-3";
            case VLC_CODEC_EAC3: return "E-AC-3";
            case VLC_CODEC_TRUEHD: return "TrueHD";
            case VLC_CODEC_DTS: return "DTS";
            case VLC_CODEC_DTSHD: return "DTS-HD";
            case VLC_CODEC_OPUS: return "Opus";
            case VLC_CODEC_VORBIS: return "Vorbis";
            case VLC_CODEC_MP3: return "MP3";
            case VLC_CODEC_FLAC: return "FLAC";
            default: return vlc_fourcc_GetDescription(fmt.i_cat, fmt.i_codec);
        }
    }

    static void describe(char (&dest)[128], const es_format_t *fmt)
    {
        dest[0] = 0;
        if (!fmt)
            return;
        char details[64]{}, rate[32]{};
        if (fmt->i_cat == VIDEO_ES) {
            const auto &v = fmt->video;
            if (v.i_visible_width && v.i_visible_height)
                snprintf(details, sizeof(details), " %u×%u", v.i_visible_width, v.i_visible_height);
            if (v.i_frame_rate && v.i_frame_rate_base)
                snprintf(rate, sizeof(rate), " %.5g fps", double(v.i_frame_rate) / v.i_frame_rate_base);
        } else {
            const auto &a = fmt->audio;
            if (a.i_channels)
                snprintf(details, sizeof(details), " %u ch", unsigned(a.i_channels));
            if (a.i_rate)
                snprintf(rate, sizeof(rate), " %.5g kHz", a.i_rate / 1000.);
        }
        const char *name = codec(*fmt);
        snprintf(dest, sizeof(dest), "%s%s%s", name ? name : "", details, rate);
        for (char *p = dest; *p; ++p)
            if (*p == '\n' || *p == '\r')
                *p = ' ';
    }

    void publish()
    {
        if (!instance)
            return;
        char *value;
        if (asprintf(&value, "Google Cast\n%s\n%s\n%s\n%s\n%s\n%s\n%s\n%s\n%u\n%u",
                     video, audio, scale, speed, bitrate, source, device ? device : "", sampled, port, decoder) < 0)
            return;
        var_SetString(instance, variable, value);
        free(value);
    }

public:
    CastStats() { vlc_mutex_init(&lock); }

    void open(sout_stream_t *out)
    {
        auto *root = VLC_OBJECT(vlc_object_instance(out));
        if (var_Create(root, variable, VLC_VAR_STRING) != VLC_SUCCESS)
            return;
        instance = root;
        owner = out;
        port = var_GetInteger(out, "cast-link-mbps");
        decoder = var_GetInteger(out, "cast-decoder-mbps");
        basis = var_GetString(out, "cast-rate-evidence");
        device = var_GetString(out, SOUT_CFG_PREFIX "device-name");
        for (char *p = device; p && *p; ++p)
            if (*p == '\n' || *p == '\r')
                *p = ' ';
        publish();
    }

    ~CastStats()
    {
        if (instance) {
            var_SetString(instance, variable, "");
            var_Destroy(instance, variable);
        }
        free(basis);
        free(device);
    }

    void begin(const es_format_t *v, const es_format_t *a, int state)
    {
        vlc_mutex_locker guard(&lock);
        conversion = state;
        hasVideo = v != nullptr;
        width = v ? v->video.i_visible_width : 0;
        height = v ? v->video.i_visible_height : 0;
        char vs[128], as[128];
        describe(vs, v);
        describe(as, a);
        snprintf(source, sizeof(source), "%s%s%s", vs, *vs && *as ? " + " : "", as);
        video[0] = audio[0] = scale[0] = speed[0] = bitrate[0] = sampled[0] = 0;
        bytes = 0;
        start = VLC_TICK_INVALID;
        publish();
    }

    void output(const es_format_t &fmt)
    {
        if (fmt.i_cat != VIDEO_ES && fmt.i_cat != AUDIO_ES)
            return;
        vlc_mutex_locker guard(&lock);
        if (fmt.i_cat == VIDEO_ES) {
            describe(video, &fmt);
            const auto &v = fmt.video;
            scale[0] = 0;
            if (width && height && v.i_visible_width && v.i_visible_height)
                snprintf(scale, sizeof(scale), "%u×%u → %u×%u", width, height,
                         v.i_visible_width, v.i_visible_height);
        } else
            describe(audio, &fmt);

        if ((fmt.i_cat == VIDEO_ES) == hasVideo) {
            bitrate[0] = 0;
            if (fmt.i_bitrate && (conversion & (hasVideo ? TRANSCODING_VIDEO : TRANSCODING_AUDIO)))
                snprintf(bitrate, sizeof(bitrate), fmt.i_bitrate >= 1000000 ? "%.4g Mbps" : "%.4g kbps",
                         fmt.i_bitrate / (fmt.i_bitrate >= 1000000 ? 1e6 : 1e3));
            if (basis && bitrate[0] && (conversion & TRANSCODING_UHD)) {
                size_t len = strlen(bitrate);
                snprintf(bitrate + len, sizeof(bitrate) - len, " · %s", basis);
            }
        }
        publish();
    }

    // HTTP payload supplied to the client, including container overhead and
    // retries. This is neither network capacity nor decoder playback speed.
    void served(size_t size, bool queued)
    {
        vlc_mutex_locker guard(&lock);
        const vlc_tick_t now = vlc_tick_now();
        const vlc_tick_t elapsed = now - start;
        if (start == VLC_TICK_INVALID || elapsed > VLC_TICK_FROM_SEC(4)) {
            start = now;
            feedback = {};
            bytes = 0;
            return;
        }
        bytes += size;
        if (elapsed < VLC_TICK_FROM_SEC(2))
            return;
        if (owner && (conversion & TRANSCODING_UHD)) {
            const double delivered = bytes * 8. * CLOCK_FREQ / elapsed / 1000.;
            const auto current = var_GetInteger(owner, "cast-applied-kbps");
            unsigned active = cast_feedback(owner, &feedback, queued && delivered < current * .94,
                                            delivered >= current * .98);
            if (active)
                snprintf(bitrate, sizeof(bitrate), "%.2f Mbps · Auto", active / 1000.);
        }
        snprintf(speed, sizeof(speed), "%.2f Mbps", bytes * 8. * CLOCK_FREQ / elapsed / 1e6);
        snprintf(sampled, sizeof(sampled), "%" PRId64, now);
        start = now;
        bytes = 0;
        publish();
    }
};

struct sout_access_out_sys_t
{
    CastStats stats;
    sout_access_out_sys_t(httpd_host_t *httpd_host, intf_sys_t * const intf);
    ~sout_access_out_sys_t();

    void clear();
    void shutdown();
    void stop();
    void prepare(sout_stream_t *p_stream, const std::string &mime, bool uhd);
    int url_cb(httpd_client_t *cl, httpd_message_t *answer, const httpd_message_t *query);
    void fifo_put_back(block_t *);
    bool waitForClient(vlc_tick_t timeout, bool drained = false);
    ssize_t write(sout_access_out_t *p_access, block_t *p_block);
    void close();


private:
    void clearUnlocked();
    void initCopy();
    void putCopy(block_t *p_block);
    void restoreCopy();

    intf_sys_t * const m_intf;
    httpd_url_t       *m_url;
    httpd_client_t    *m_client;
    vlc_fifo_t        *m_fifo;
    block_t           *m_header;
    block_t           *m_copy_chain;
    block_t           **m_copy_last;
    size_t             m_copy_size;
    bool               m_eof;
    std::string        m_mime;
    size_t             m_pace_bytes = 0;
    size_t             m_chunk_bytes = 0;
};

typedef struct sout_stream_id_sys_t sout_stream_id_sys_t;

struct sout_stream_sys_t
{
    sout_stream_sys_t(httpd_host_t *httpd_host, intf_sys_t * const intf, bool has_video, int port)
        : httpd_host(httpd_host)
        , access_out_live(httpd_host, intf)
        , p_out(NULL)
        , p_intf(intf)
        , b_supports_video(has_video)
        , i_port(port)
        , first_video_keyframe_pts( -1 )
        , es_changed( true )
        , cc_has_input( false )
        , cc_flushing( false )
        , cc_eof( false )
        , has_video( false )
        , out_force_reload( false )
        , perf_warning_shown( false )
        , transcoding_state( TRANSCODING_NONE )
        , venc_opt_idx ( -1 )
        , out_streams_added( 0 )
    {
        assert(p_intf != NULL);
        vlc_mutex_init(&lock);
    }

    ~sout_stream_sys_t()
    {
    }

    bool canDecodeVideo( const es_format_t * ) const;
    bool canDecodeAudio( sout_stream_t* p_stream, vlc_fourcc_t i_codec,
                         const audio_format_t* p_fmt ) const;
    bool startSoutChain(sout_stream_t* p_stream,
                        const std::vector<sout_stream_id_sys_t*> &new_streams,
                        const std::string &sout, int new_transcoding_state);
    void stopSoutChain(sout_stream_t* p_stream);
    sout_stream_id_sys_t *GetSubId( sout_stream_t*, sout_stream_id_sys_t*, bool update = true );
    bool isFlushing( sout_stream_t* );

    httpd_host_t      *httpd_host;
    sout_access_out_sys_t access_out_live;

    sout_stream_t     *p_out;
    std::string        mime;

    vlc_mutex_t        lock; /* for input events cb */

    intf_sys_t * const p_intf;
    const bool b_supports_video;
    const int i_port;

    sout_stream_id_sys_t *             video_proxy_id;
    vlc_tick_t                         first_video_keyframe_pts;

    // When a software encoder delays the first keyframe, retain compressed
    // audio for that interval only. Bound both bytes and packet count.
    struct PendingAudio
    {
        block_t *head = nullptr;
        block_t **tail = &head;
        size_t bytes = 0;
        unsigned count = 0;
        void *id = nullptr;

        void clear()
        {
            block_ChainRelease(head);
            head = nullptr;
            tail = &head;
            bytes = count = 0;
            id = nullptr;
        }
        ~PendingAudio() { clear(); }

        void push(void *stream, block_t *chain)
        {
            if (id && id != stream)
                clear();
            id = stream;
            while (chain)
            {
                if (count >= 256 || chain->i_buffer > 1024 * 1024 - bytes)
                {
                    block_ChainRelease(chain);
                    clear();
                    return;
                }
                bytes += chain->i_buffer;
                ++count;
                *tail = chain;
                tail = &chain->p_next;
                chain = chain->p_next;
                // On overflow the accepted prefix and remainder are
                // released separately, so they must not share a link.
                *tail = nullptr;
            }
        }
    } pending_audio;

    bool                               es_changed;
    bool                               cc_has_input;
    bool                               cc_flushing;
    bool                               cc_eof;
    bool                               has_video;
    bool                               out_force_reload;
    bool                               perf_warning_shown;
    int                                transcoding_state;
    int                                next_conversion = TRANSCODING_NONE;
    int                                venc_opt_idx;
    std::vector<sout_stream_id_sys_t*> streams;
    std::vector<sout_stream_id_sys_t*> out_streams;
    unsigned int                       out_streams_added;
    unsigned int                       spu_streams_count;

private:
    std::string GetAcodecOption( sout_stream_t *, vlc_fourcc_t *, const audio_format_t *, int, bool );
    bool UpdateOutput( sout_stream_t * );
};

struct sout_stream_id_sys_t
{
    es_format_t           fmt;
    const char            *es_id;
    sout_stream_id_sys_t  *p_sub_id;
    bool                  flushed;
};

} // namespace


static const char DEFAULT_MUXER[] = "avformat{mux=matroska,options={live=1},reset-ts}";
static const char DEFAULT_MUXER_WEBM[] = "avformat{mux=webm,options={live=1},reset-ts}";


/*****************************************************************************
 * Local prototypes
 *****************************************************************************/
static int Open(vlc_object_t *);
static void Close(sout_stream_t *);
static int ProxyOpen(vlc_object_t *);
static int AccessOpen(vlc_object_t *);
static void AccessClose(vlc_object_t *);

static const char *const ppsz_sout_options[] = {
    "ip", "port", "http-port", "video", "device-name", NULL
};

/*****************************************************************************
 * Module descriptor
 *****************************************************************************/

#define HTTP_PORT_TEXT N_("HTTP port")
#define HTTP_PORT_LONGTEXT N_("This sets the HTTP port of the local server " \
                              "used to stream the media to the Chromecast.")

#define IP_ADDR_TEXT N_("IP Address")
#define IP_ADDR_LONGTEXT N_("IP Address of the Chromecast.")
#define PORT_TEXT N_("Chromecast port")
#define PORT_LONGTEXT N_("The port used to talk to the Chromecast.")

/* Fifo size after we drop packets (should not happen) */
#define HTTPD_BUFFER_MAX INT64_C(32 * 1024 * 1024) /* 32 MB */
#define HTTPD_BUFFER_COPY_MAX INT64_C(10 * 1024 * 1024) /* 10 MB */

vlc_module_begin ()

    set_shortname(N_("Chromecast"))
    set_description(N_("Chromecast stream output"))
    set_capability("sout output", 0)
    add_shortcut("chromecast")
    set_subcategory(SUBCAT_SOUT_STREAM)
    set_callback(Open)

    add_string(SOUT_CFG_PREFIX "ip", NULL, NULL, NULL)
        change_private()
    add_integer(SOUT_CFG_PREFIX "port", CHROMECAST_CONTROL_PORT, NULL, NULL)
        change_private()
    add_string(SOUT_CFG_PREFIX "device-name", NULL, NULL, NULL)
        change_private()
    add_bool(SOUT_CFG_PREFIX "video", true, NULL, NULL)
        change_private()
    add_integer(SOUT_CFG_PREFIX "http-port", HTTP_PORT, HTTP_PORT_TEXT, HTTP_PORT_LONGTEXT)
    add_obsolete_string(SOUT_CFG_PREFIX "mux") /* since 4.0.0 */
    add_obsolete_string(SOUT_CFG_PREFIX "mime") /* since 4.0.0 */
    add_renderer_opts(SOUT_CFG_PREFIX)

    add_submodule()
        /* sout proxy that start the cc input when all streams are loaded */
        add_shortcut("chromecast-proxy")
        set_capability("sout filter", 0)
        set_callback(ProxyOpen)
    add_submodule()
        set_subcategory(SUBCAT_SOUT_ACO)
        add_shortcut("chromecast-http")
        set_capability("sout access", 0)
        set_callbacks(AccessOpen, AccessClose)
vlc_module_end ()

static void *ProxyAdd(sout_stream_t *p_stream, const es_format_t *p_fmt, const char* es_id)
{
    sout_stream_sys_t *p_sys = reinterpret_cast<sout_stream_sys_t *>( p_stream->p_sys );
    sout_stream_id_sys_t *id = reinterpret_cast<sout_stream_id_sys_t *>( sout_StreamIdAdd(p_stream->p_next, p_fmt, es_id) );
    if (id)
    {
        if (p_fmt->i_cat == VIDEO_ES)
            p_sys->video_proxy_id = id;
        p_sys->access_out_live.stats.output(*p_fmt);
        p_sys->out_streams_added++;
    }
    return id;
}

static void ProxyDel(sout_stream_t *p_stream, void *_id)
{
    sout_stream_sys_t *p_sys = reinterpret_cast<sout_stream_sys_t *>( p_stream->p_sys );
    sout_stream_id_sys_t *id = reinterpret_cast<sout_stream_id_sys_t *>( _id );
    p_sys->pending_audio.clear();
    p_sys->out_streams_added--;
    if (id == p_sys->video_proxy_id)
        p_sys->video_proxy_id = NULL;
    return sout_StreamIdDel(p_stream->p_next, id);
}

static int ProxySendNow(sout_stream_t *p_stream, void *_id, block_t *p_buffer)
{
    sout_stream_sys_t *p_sys = reinterpret_cast<sout_stream_sys_t *>( p_stream->p_sys );
    sout_stream_id_sys_t *id = reinterpret_cast<sout_stream_id_sys_t *>( _id );
    if (p_sys->cc_has_input
     || p_sys->out_streams_added >= p_sys->out_streams.size() - p_sys->spu_streams_count)
    {
        if (p_sys->has_video)
        {
            // In case of video, the first block must be a keyframe
            if (id == p_sys->video_proxy_id)
            {
                if (p_sys->first_video_keyframe_pts == -1
                 && p_buffer->i_flags & BLOCK_FLAG_TYPE_I)
                    p_sys->first_video_keyframe_pts = p_buffer->i_pts;
            }
            else // no keyframe for audio
                p_buffer->i_flags &= ~BLOCK_FLAG_TYPE_I;

            if (p_buffer->i_pts < p_sys->first_video_keyframe_pts
             || p_sys->first_video_keyframe_pts == -1)
            {
                block_ChainRelease(p_buffer);
                return VLC_SUCCESS;
            }
        }

        int ret = sout_StreamIdSend(p_stream->p_next, id, p_buffer);
        if (ret == VLC_SUCCESS && !p_sys->cc_has_input)
        {
            /* Start the chromecast only when all streams are added into the
             * last sout (the http one) */
            p_sys->p_intf->setHasInput(p_sys->mime);
            p_sys->cc_has_input = true;
        }
        return ret;
    }
    else
    {
        block_ChainRelease(p_buffer);
        return VLC_SUCCESS;
    }
}

static int ProxySend(sout_stream_t *p_stream, void *id, block_t *block)
{
    auto *sys = static_cast<sout_stream_sys_t *>(p_stream->p_sys);
    auto &audio = sys->pending_audio;
    if (sys->has_video && id != sys->video_proxy_id &&
        (sys->transcoding_state & TRANSCODING_VIDEO) &&
        !(sys->transcoding_state & TRANSCODING_UHD) &&
        sys->first_video_keyframe_pts == -1)
    {
        audio.push(id, block);
        return VLC_SUCCESS;
    }
    int ret = ProxySendNow(p_stream, id, block);
    if (audio.head && sys->first_video_keyframe_pts != -1)
    {
        // Use the same timestamp gate as live audio for leading packets.
        while (audio.head && ret == VLC_SUCCESS)
        {
            block_t *first = audio.head;
            audio.head = first->p_next;
            first->p_next = nullptr;
            ret = ProxySendNow(p_stream, audio.id, first);
        }
        audio.clear();
    }
    return ret;
}

static void ProxyFlush(sout_stream_t *p_stream, void *id)
{
    static_cast<sout_stream_sys_t *>(p_stream->p_sys)->pending_audio.clear();
    sout_StreamFlush(p_stream->p_next, id);
}

static const struct sout_stream_operations proxy_ops = [] {
    struct sout_stream_operations ops{};
    ops.add = ProxyAdd;
    ops.del = ProxyDel;
    ops.send = ProxySend;
    ops.flush = ProxyFlush;
    return ops;
}();

static int ProxyOpen(vlc_object_t *p_this)
{
    sout_stream_t *p_stream = reinterpret_cast<sout_stream_t*>(p_this);
    sout_stream_sys_t *p_sys = (sout_stream_sys_t *) var_InheritAddress(p_this, SOUT_CFG_PREFIX "sys");
    if (p_sys == NULL)
        return VLC_EGENERIC;

    p_stream->p_sys = (sout_stream_sys_t *) p_sys;
    p_sys->out_streams_added = 0;
    p_stream->ops = &proxy_ops;
    return VLC_SUCCESS;
}

static int httpd_url_cb(httpd_callback_sys_t *data, httpd_client_t *cl,
                        httpd_message_t *answer, const httpd_message_t *query)
{
    sout_access_out_sys_t *p_sys = reinterpret_cast<sout_access_out_sys_t *>(data);
    return p_sys->url_cb(cl, answer, query);
}

sout_access_out_sys_t::sout_access_out_sys_t(httpd_host_t *httpd_host,
                                             intf_sys_t * const intf)
    : m_intf(intf)
    , m_client(NULL)
    , m_header(NULL)
    , m_copy_chain(NULL)
    , m_eof(true)
{
    m_fifo = block_FifoNew();
    if (!m_fifo)
        throw std::runtime_error( "block_FifoNew failed" );
    m_url = httpd_UrlNew(httpd_host, intf->getHttpStreamPath().c_str(), NULL, NULL);
    if (m_url == NULL)
    {
        block_FifoRelease(m_fifo);
        throw std::runtime_error( "httpd_UrlNew failed" );
    }
    httpd_UrlCatch(m_url, HTTPD_MSG_GET, httpd_url_cb,
                   (httpd_callback_sys_t*)this);
    initCopy();
}

sout_access_out_sys_t::~sout_access_out_sys_t()
{
    shutdown();
    block_FifoRelease(m_fifo);
}

void sout_access_out_sys_t::shutdown()
{
    if (!m_url)
        return;
    // Wake a blocked reader before waiting for the HTTP host lock. A reader
    // may still call setPacing(), so detach while the controller is alive.
    clear();
    httpd_UrlDelete(m_url);
    m_url = nullptr;
}

void sout_access_out_sys_t::clearUnlocked()
{
    block_ChainRelease(vlc_fifo_DequeueAllUnlocked(m_fifo));
    if (m_header)
    {
        block_Release(m_header);
        m_header = NULL;
    }
    m_eof = true;
    m_client = nullptr;
    initCopy();
}

void sout_access_out_sys_t::initCopy()
{
    block_ChainRelease(m_copy_chain);
    m_copy_chain = NULL;
    m_copy_last = &m_copy_chain;
    m_copy_size = 0;
}

void sout_access_out_sys_t::putCopy(block_t *p_block)
{
    while (m_copy_size >= HTTPD_BUFFER_COPY_MAX)
    {
        assert(m_copy_chain);
        block_t *copy = m_copy_chain;
        m_copy_chain = copy->p_next;
        m_copy_size -= copy->i_buffer;
        block_Release(copy);
    }
    if (!m_copy_chain)
    {
        assert(m_copy_size == 0);
        m_copy_last = &m_copy_chain;
    }
    block_ChainLastAppend(&m_copy_last, p_block);
    m_copy_size += p_block->i_buffer;
}

void sout_access_out_sys_t::restoreCopy()
{
    if (m_copy_chain)
    {
        fifo_put_back(m_copy_chain);
        m_copy_chain = NULL;
        initCopy();
    }
}

void sout_access_out_sys_t::clear()
{
    vlc_fifo_Lock(m_fifo);
    clearUnlocked();
    vlc_fifo_Unlock(m_fifo);
    vlc_fifo_Signal(m_fifo);
}

void sout_access_out_sys_t::stop()
{
    vlc_fifo_Lock(m_fifo);
    clearUnlocked();
    m_intf->setPacing(false);
    vlc_fifo_Unlock(m_fifo);
    vlc_fifo_Signal(m_fifo);
}

void sout_access_out_sys_t::prepare(sout_stream_t *p_stream, const std::string &mime, bool uhd)
{
    var_SetAddress(p_stream, SOUT_CFG_PREFIX "access-out-sys", this);

    vlc_fifo_Lock(m_fifo);
    clearUnlocked();
    m_intf->setPacing(false);
    m_mime = mime;
    const bool audio = mime.compare(0, 6, "audio/") == 0;
    m_pace_bytes = cast_ahead(audio, uhd);
    m_chunk_bytes = cast_chunk(audio);
    msg_Dbg(p_stream, "Cast HTTP buffer: %zu B ahead, %zu B startup, %zu B chunks",
            m_pace_bytes, 4 * m_chunk_bytes, m_chunk_bytes);
    m_eof = false;
    vlc_fifo_Unlock(m_fifo);
    vlc_fifo_Signal(m_fifo);
}

void sout_access_out_sys_t::fifo_put_back(block_t *p_block)
{
    block_t *p_fifo = vlc_fifo_DequeueAllUnlocked(m_fifo);
    vlc_fifo_QueueUnlocked(m_fifo, p_block);
    vlc_fifo_QueueUnlocked(m_fifo, p_fifo);
}

int sout_access_out_sys_t::url_cb(httpd_client_t *cl, httpd_message_t *answer,
                                  const httpd_message_t *query)
{
    if (!answer || !query || !cl)
        return VLC_SUCCESS;

    vlc_fifo_Lock(m_fifo);

    if (!answer->i_body_offset)
    {
        /* When doing a lot a load requests, we can serve data to a client that
         * will be closed (the close request is already sent). In that case, we
         * should also serve data used by the old client to the new one. */
        restoreCopy();
        m_client = cl;
    }

    // A small initial reserve, then smaller responses for continuous refill.
    size_t i_min_buffer = cast_target(m_chunk_bytes, !answer->i_body_offset);
    while (cast_wait(m_client == cl, vlc_fifo_GetBytes(m_fifo), i_min_buffer, m_eof))
        vlc_fifo_Wait(m_fifo);

    block_t *p_block = NULL;
    if (m_client == cl && vlc_fifo_GetBytes(m_fifo) > 0)
    {
        /* if less data is available, then we must be EOF */
        if (vlc_fifo_GetBytes(m_fifo) < i_min_buffer)
        {
            assert(m_eof);
            i_min_buffer = vlc_fifo_GetBytes(m_fifo);
        }
        block_t *p_first = vlc_fifo_DequeueUnlocked(m_fifo);

        assert(p_first);
        size_t i_total_size = p_first->i_buffer;
        block_t *p_next = NULL, *p_cur = p_first;

        while (i_total_size < i_min_buffer)
        {
            p_next = vlc_fifo_DequeueUnlocked(m_fifo);
            assert(p_next);
            i_total_size += p_next->i_buffer;
            p_cur->p_next = p_next;
            p_cur = p_cur->p_next;
        }
        assert(i_total_size >= i_min_buffer);

        if (p_next != NULL)
        {
            p_block = block_Alloc(i_total_size);
            if (p_block)
                block_ChainExtract(p_first, p_block->p_buffer, p_block->i_buffer);
            block_ChainRelease(p_first);
        }
        else
            p_block = p_first;

        if (vlc_fifo_GetBytes(m_fifo) < m_pace_bytes)
            m_intf->setPacing(false);
    }

    answer->i_proto  = HTTPD_PROTO_HTTP;
    answer->i_version= 0;
    answer->i_type   = HTTPD_MSG_ANSWER;
    answer->i_status = 200;

    if (p_block)
    {
        if (answer->i_body_offset == 0)
        {
            httpd_MsgAdd(answer, "Content-type", "%s", m_mime.c_str());
            httpd_MsgAdd(answer, "Cache-Control", "no-cache");
            httpd_MsgAdd(answer, "Connection", "close");
        }

        const bool send_header = answer->i_body_offset == 0 && m_header != NULL;
        size_t i_answer_size = p_block->i_buffer;
        if (send_header)
            i_answer_size += m_header->i_buffer;

        answer->p_body = (uint8_t *) malloc(i_answer_size);
        if (answer->p_body)
        {
            answer->i_body = i_answer_size;
            answer->i_body_offset += answer->i_body;
            size_t i_block_offset = 0;
            if (send_header)
            {
                memcpy(answer->p_body, m_header->p_buffer, m_header->i_buffer);
                i_block_offset = m_header->i_buffer;
            }
            memcpy(&answer->p_body[i_block_offset], p_block->p_buffer, p_block->i_buffer);
        }

        putCopy(p_block);
    }
    if (!answer->i_body)
        httpd_MsgAdd(answer, "Connection", "close");

    const bool queued = vlc_fifo_GetBytes(m_fifo) >= m_pace_bytes / 2;
    vlc_fifo_Unlock(m_fifo);
    if (answer->i_body)
        stats.served(answer->i_body, queued);
    return VLC_SUCCESS;
}

bool sout_access_out_sys_t::waitForClient(vlc_tick_t timeout, bool drained)
{
    const vlc_tick_t deadline = vlc_tick_now() + timeout;
    while (vlc_tick_now() < deadline)
    {
        vlc_fifo_Lock(m_fifo);
        const bool has_client = m_client != NULL && (!drained || vlc_fifo_GetBytes(m_fifo) == 0);
        vlc_fifo_Unlock(m_fifo);

        if (has_client)
            return true;

        vlc_tick_sleep(VLC_TICK_FROM_MS(100));
    }
    return false;
}

ssize_t sout_access_out_sys_t::write(sout_access_out_t *p_access, block_t *p_block)
{
    size_t i_len = p_block->i_buffer;

    vlc_fifo_Lock(m_fifo);

    if (p_block->i_flags & BLOCK_FLAG_HEADER)
    {
        if (m_header)
            block_Release(m_header);
        m_header = p_block;
    }
    else
    {
        /* Drop buffer is the fifo is really full */
        if (vlc_fifo_GetBytes(m_fifo) >= m_pace_bytes)
        {
            /* XXX: Hackisk way to pace between the sout (controlled by the
             * decoder thread) and the demux filter (controlled by the input
             * thread). When the httpd FIFO reaches a specific size, we tell
             * the demux filter to pace and wait a little before queueing this
             * block, but not too long since we don't want to block decoder
             * thread controls. If the pacing fails (should not happen), we
             * drop the first block in order to make room. The demux filter
             * will be unpaced when the data is read from the httpd thread. */

            m_intf->setPacing(true);

            while (vlc_fifo_GetBytes(m_fifo) >= (m_pace_bytes > HTTPD_BUFFER_MAX ? HTTPD_BUFFER_MAX + m_pace_bytes : HTTPD_BUFFER_MAX))
            {
                block_t *p_drop = vlc_fifo_DequeueUnlocked(m_fifo);
                msg_Warn(p_access, "httpd buffer full: dropping %zuB", p_drop->i_buffer);
                block_Release(p_drop);
            }
        }
        vlc_fifo_QueueUnlocked(m_fifo, p_block);
    }

    m_eof = false;

    vlc_fifo_Unlock(m_fifo);
    vlc_fifo_Signal(m_fifo);

    return i_len;
}

void sout_access_out_sys_t::close()
{
    vlc_fifo_Lock(m_fifo);
    m_eof = true;
    m_intf->setPacing(false);
    vlc_fifo_Unlock(m_fifo);
    vlc_fifo_Signal(m_fifo);
}

ssize_t AccessWrite(sout_access_out_t *p_access, block_t *p_block)
{
    sout_access_out_sys_t *p_sys = reinterpret_cast<sout_access_out_sys_t *>( p_access->p_sys );
    return p_sys->write(p_access, p_block);
}

static int AccessControl(sout_access_out_t *p_access, int i_query, va_list args)
{
    (void) p_access;

    switch (i_query)
    {
        case ACCESS_OUT_CONTROLS_PACE:
            *va_arg(args, bool *) = true;
            break;
        default:
            return VLC_EGENERIC;
    }
    return VLC_SUCCESS;
}

static int AccessOpen(vlc_object_t *p_this)
{
    sout_access_out_t *p_access = (sout_access_out_t*)p_this;

    sout_access_out_sys_t *p_sys = (sout_access_out_sys_t *)
        var_InheritAddress(p_access, SOUT_CFG_PREFIX "access-out-sys");
    if (p_sys == NULL)
        return VLC_EGENERIC;

    p_access->pf_write       = AccessWrite;
    p_access->pf_control     = AccessControl;
    p_access->p_sys          = p_sys;

    return VLC_SUCCESS;
}

static void AccessClose(vlc_object_t *p_this)
{
    sout_access_out_t *p_access = (sout_access_out_t*)p_this;
    sout_access_out_sys_t *p_sys = reinterpret_cast<sout_access_out_sys_t *>( p_access->p_sys );

    p_sys->close();
}

/*****************************************************************************
 * Sout callbacks
 *****************************************************************************/
static void *Add(sout_stream_t *p_stream, const es_format_t *p_fmt, const char *es_id)
{
    sout_stream_sys_t *p_sys = reinterpret_cast<sout_stream_sys_t *>( p_stream->p_sys );
    vlc_mutex_locker locker(&p_sys->lock);

    if (!p_sys->b_supports_video)
    {
        if (p_fmt->i_cat != AUDIO_ES)
            return NULL;
    }

    sout_stream_id_sys_t *p_sys_id = (sout_stream_id_sys_t *)malloc( sizeof(sout_stream_id_sys_t) );
    if (p_sys_id != NULL)
    {
        es_format_Copy( &p_sys_id->fmt, p_fmt );
        p_sys_id->es_id = es_id;
        p_sys_id->p_sub_id = NULL;
        p_sys_id->flushed = false;

        p_sys->streams.push_back( p_sys_id );
        // Subtitles are blended before encoding. A change to the overlay
        // does not require a new HTTP stream or receiver session.
        if (p_fmt->i_cat == SPU_ES && p_sys->p_out && p_sys->has_video &&
            !p_sys->spu_streams_count && !p_sys->cc_flushing &&
            (p_sys->transcoding_state & TRANSCODING_VIDEO))
        {
            p_sys_id->p_sub_id = reinterpret_cast<sout_stream_id_sys_t *>(
                sout_StreamIdAdd(p_sys->p_out, p_fmt, es_id));
            if (p_sys_id->p_sub_id)
            {
                p_sys->out_streams.push_back(p_sys_id);
                ++p_sys->spu_streams_count;
                return p_sys_id;
            }
        }
        p_sys->es_changed = true;
    }
    return p_sys_id;
}


static void DelInternal(sout_stream_t *p_stream, void *_id, bool reset_config)
{
    sout_stream_sys_t *p_sys = reinterpret_cast<sout_stream_sys_t *>( p_stream->p_sys );
    sout_stream_id_sys_t *id = reinterpret_cast<sout_stream_id_sys_t *>( _id );

    for (std::vector<sout_stream_id_sys_t*>::iterator it = p_sys->streams.begin();
         it != p_sys->streams.end(); )
    {
        sout_stream_id_sys_t *p_sys_id = *it;
        if ( p_sys_id == id )
        {
            if ( p_sys_id->p_sub_id != NULL )
            {
                sout_StreamIdDel( p_sys->p_out, p_sys_id->p_sub_id );
                for (std::vector<sout_stream_id_sys_t*>::iterator out_it = p_sys->out_streams.begin();
                     out_it != p_sys->out_streams.end(); )
                {
                    if (*out_it == id)
                    {
                        p_sys->out_streams.erase(out_it);
                        if (p_sys_id->fmt.i_cat != SPU_ES)
                        {
                            p_sys->es_changed = reset_config;
                            p_sys->out_force_reload = reset_config;
                        }
                        if( p_sys_id->fmt.i_cat == VIDEO_ES )
                            p_sys->has_video = false;
                        else if( p_sys_id->fmt.i_cat == SPU_ES )
                            p_sys->spu_streams_count--;
                        break;
                    }
                    out_it++;
                }
            }

            es_format_Clean( &p_sys_id->fmt );
            free( p_sys_id );
            p_sys->streams.erase( it );
            break;
        }
        it++;
    }

    // A disc may expose many unselected subtitles after the last A/V
    // stream is gone. Tear down the output once, without waiting per track.
    if ( p_sys->out_streams.empty() && (p_sys->p_out || p_sys->cc_has_input) )
    {
        if (p_sys->cc_has_input && p_sys->p_intf->needsStartupHandoff() &&
            p_sys->access_out_live.waitForClient(CHROMECAST_HANDOFF_ATTACH_TIMEOUT))
        {
            p_sys->access_out_live.waitForClient(CHROMECAST_HANDOFF_ATTACH_TIMEOUT, true);
            p_sys->p_intf->preservePlaybackOnTeardown();
        }
        p_sys->stopSoutChain(p_stream);
        p_sys->p_intf->requestPlayerStop();
        p_sys->access_out_live.clear();
        p_sys->cc_has_input = false;
        p_sys->transcoding_state = TRANSCODING_NONE;
    }
}

static void Del(sout_stream_t *p_stream, void *_id)
{
    sout_stream_sys_t *p_sys = reinterpret_cast<sout_stream_sys_t *>( p_stream->p_sys );
    sout_stream_id_sys_t *id = reinterpret_cast<sout_stream_id_sys_t *>( _id );

    vlc_mutex_locker locker(&p_sys->lock);
    DelInternal(p_stream, id, true);
}

/**
 * Transcode steps:
 * 0: Accept HEVC/VP9 & all supported audio formats
 * 1: Transcode to h264 & accept all supported audio formats if the video codec
 *    was HEVC/VP9
 * 2: Transcode to H264 & MP3
 *
 * Additionally:
 * - Allow (E)AC3 passthrough depending on the audio-passthrough
 *   config value, except for the final step, where we just give up and transcode
 *   everything.
 * - Disallow multichannel AAC
 *
 * Supported formats: https://developers.google.com/cast/docs/media
 */

bool sout_stream_sys_t::canDecodeVideo( const es_format_t *es ) const
{
    if( transcoding_state & TRANSCODING_VIDEO )
        return false;

    const std::string suffix = "(Chromecast)";
    const std::string name = p_intf->getDeviceName();
    const bool original_chromecast = name.size() >= suffix.size() &&
        std::equal(suffix.rbegin(), suffix.rend(), name.rbegin());

    switch( es->i_codec )
    {
        case VLC_CODEC_HEVC:
            // Original Chromecasts do not support HEVC.
            return !original_chromecast && es->i_profile <= 2
                && es->video.i_width <= 3840 && es->video.i_height <= 2160;
        case VLC_CODEC_H264:
            return castAvcCompatible(es->i_profile, es->video.i_width, es->video.i_height);
        case VLC_CODEC_VP8:
            if (es_format_HasVpxAlpha(es)) // contains alpha extradata
                return false;
            return true;
        case VLC_CODEC_VP9:
            if (original_chromecast || es->i_profile == 1 || es->i_profile == 3)
                return false;
            if (es_format_HasVpxAlpha(es)) // contains alpha extradata
                return false;
            return true;
        default:
            return false;
    }
}

bool sout_stream_sys_t::canDecodeAudio( sout_stream_t *p_stream,
                                        vlc_fourcc_t i_codec,
                                        const audio_format_t* p_fmt ) const
{
    if( (transcoding_state & TRANSCODING_AUDIO) || p_fmt->i_rate > 48000 )
        return false;
    if (!b_supports_video && i_codec != VLC_CODEC_MP3)
        return false;
    switch( i_codec )
    {
        case VLC_CODEC_A52:
        case VLC_CODEC_EAC3:
            return var_InheritBool( p_stream, SOUT_CFG_PREFIX "audio-passthrough" );
        case VLC_FOURCC('h', 'a', 'a', 'c'):
        case VLC_FOURCC('l', 'a', 'a', 'c'):
        case VLC_FOURCC('s', 'a', 'a', 'c'):
        case VLC_CODEC_MP4A:
        case VLC_CODEC_VORBIS:
        case VLC_CODEC_OPUS:
        case VLC_CODEC_MP3:
            return p_fmt->i_channels <= 2;
        default:
            return false;
    }
}

void sout_stream_sys_t::stopSoutChain(sout_stream_t *p_stream)
{
    (void) p_stream;

    if ( unlikely( p_out != NULL ) )
    {
        // Drain delayed video while the mux still has access to its audio
        // FIFO. Removing audio first discards the encoder lookahead interval.
        if (cc_eof && (transcoding_state & TRANSCODING_VIDEO) &&
            !(transcoding_state & TRANSCODING_UHD))
        {
            auto video = std::find_if(out_streams.begin(), out_streams.end(),
                                      [](const auto *id) { return id->fmt.i_cat == VIDEO_ES; });
            if (video != out_streams.end())
                std::iter_swap(out_streams.begin(), video);
        }
        for ( size_t i = 0; i < out_streams.size(); i++ )
        {
            if ( out_streams[i]->p_sub_id != NULL )
            {
                sout_StreamIdDel( p_out, out_streams[i]->p_sub_id );
                out_streams[i]->p_sub_id = NULL;
            }
        }
        out_streams.clear();
        sout_StreamChainDelete( p_out, NULL );
        p_out = NULL;
    }
}

bool sout_stream_sys_t::startSoutChain(sout_stream_t *p_stream,
                                       const std::vector<sout_stream_id_sys_t*> &new_streams,
                                       const std::string &sout, int new_transcoding_state)
{
    stopSoutChain( p_stream );

    msg_Dbg( p_stream, "Creating chain %s", sout.c_str() );
    cc_has_input = false;
    first_video_keyframe_pts = -1;
    video_proxy_id = NULL;
    has_video = false;
    out_streams = new_streams;
    spu_streams_count = 0;
    transcoding_state = new_transcoding_state;

    const es_format_t *sourceVideo = nullptr, *sourceAudio = nullptr;
    for (const auto *stream : new_streams) {
        if (stream->fmt.i_cat == VIDEO_ES)
            sourceVideo = &stream->fmt;
        else if (stream->fmt.i_cat == AUDIO_ES)
            sourceAudio = &stream->fmt;
    }
    access_out_live.stats.begin(sourceVideo, sourceAudio, new_transcoding_state);
    access_out_live.prepare( p_stream, mime, (new_transcoding_state & TRANSCODING_UHD) != 0 );

    p_out = sout_StreamChainNew(VLC_OBJECT(p_stream), sout.c_str(), NULL);
    if (p_out == NULL) {
        msg_Dbg(p_stream, "could not create sout chain:%s", sout.c_str());
        out_streams.clear();
        access_out_live.clear();
        return false;
    }

    bool has_audio = false;
    /* check the streams we can actually add */
    for (std::vector<sout_stream_id_sys_t*>::iterator it = out_streams.begin();
         it != out_streams.end(); )
    {
        sout_stream_id_sys_t *p_sys_id = *it;
        p_sys_id->p_sub_id = reinterpret_cast<sout_stream_id_sys_t *>(
            sout_StreamIdAdd(p_out, &p_sys_id->fmt, p_sys_id->es_id) );
        if ( p_sys_id->p_sub_id == NULL )
        {
            msg_Err( p_stream, "can't handle %4.4s stream", (char *)&p_sys_id->fmt.i_codec );
            es_format_Clean( &p_sys_id->fmt );
            it = out_streams.erase( it );
        }
        else
        {
            if( p_sys_id->fmt.i_cat == VIDEO_ES )
                has_video = true;
            else if( p_sys_id->fmt.i_cat == AUDIO_ES )
                has_audio = true;
            else if( p_sys_id->fmt.i_cat == SPU_ES )
                spu_streams_count++;
            ++it;
        }
    }

    if (out_streams.empty())
    {
        stopSoutChain( p_stream );
        access_out_live.clear();
        return false;
    }

    next_conversion = castNextConversion(transcoding_state, has_video, has_audio);
    p_intf->setRetryOnFail(next_conversion != transcoding_state);

    return true;
}

std::string
sout_stream_sys_t::GetAcodecOption( sout_stream_t *p_stream, vlc_fourcc_t *p_codec_audio,
                                    const audio_format_t *p_aud, int i_quality, bool stereo )
{
    std::stringstream ssout;

    bool b_audio_mp3;

    /* If we were already transcoding: force mp3 because maybe the CC may
     * have failed because of vorbis. */
    if( stereo || (transcoding_state & TRANSCODING_AUDIO) )
        b_audio_mp3 = true;
    else
    {
        switch ( i_quality )
        {
            case CONVERSION_QUALITY_HIGH:
            case CONVERSION_QUALITY_MEDIUM:
                b_audio_mp3 = false;
                break;
            default:
                b_audio_mp3 = true;
                break;
        }
    }

    if ( !b_audio_mp3
      && p_aud->i_channels > 2 && module_exists( "vorbis" ) )
        *p_codec_audio = VLC_CODEC_VORBIS;
    else
        *p_codec_audio = VLC_CODEC_MP3;

    msg_Dbg( p_stream, "Converting audio to %.4s", (const char*)p_codec_audio );

    ssout << "acodec=";
    char fourcc[5];
    vlc_fourcc_to_char( *p_codec_audio, fourcc );
    fourcc[4] = '\0';
    ssout << fourcc << ',';

    /* XXX: higher vorbis qualities can cause glitches on some CC
     * devices (Chromecast 1 & 2) */
    if( *p_codec_audio == VLC_CODEC_VORBIS )
        ssout << "aenc=vorbis{quality=4},";
    else if( *p_codec_audio == VLC_CODEC_MP3 )
    {
        ssout << "ab=" << var_GetInteger(p_stream, "cast-audio-kbps") << ",samplerate=" << castMp3Rate(p_aud->i_rate) << ',';
        if( stereo || p_aud->i_channels > 2 )
            ssout << "channels=2,";
    }
    return ssout.str();
}

bool sout_stream_sys_t::UpdateOutput( sout_stream_t *p_stream )
{
    assert( p_stream->p_sys == this );

    if ( !es_changed )
        return true;

    es_changed = false;

    bool canRemux = true;
    vlc_fourcc_t i_codec_video = 0, i_codec_audio = 0;
    const es_format_t *p_original_audio = NULL;
    const es_format_t *p_original_video = NULL;
    bool b_out_streams_changed = false;
    std::vector<sout_stream_id_sys_t*> new_streams;

    for (std::vector<sout_stream_id_sys_t*>::iterator it = streams.begin(); it != streams.end(); ++it)
    {
        const es_format_t *p_es = &(*it)->fmt;
        if (p_es->i_cat == AUDIO_ES && p_original_audio == NULL)
        {
            const auto codec = castMp3Compatible(p_es->i_codec == VLC_CODEC_MP3,
                p_es->i_codec == VLC_CODEC_MPGA, p_es->i_profile) ? VLC_CODEC_MP3 : p_es->i_codec;
            if ( !canDecodeAudio( p_stream, codec, &p_es->audio ) )
            {
                msg_Dbg( p_stream, "can't remux audio track %d codec %4.4s", p_es->i_id, (const char*)&p_es->i_codec );
                canRemux = false;
            }
            else if (i_codec_audio == 0)
                i_codec_audio = codec;
            p_original_audio = p_es;
            new_streams.push_back(*it);
        }
        else if (b_supports_video)
        {
            if (p_es->i_cat == VIDEO_ES && p_original_video == NULL)
            {
                if (!canDecodeVideo( p_es ))
                {
                    msg_Dbg( p_stream, "can't remux video track %d codec %4.4s",
                             p_es->i_id, (const char*)&p_es->i_codec );
                    canRemux = false;
                }
                else if (i_codec_video == 0)
                    i_codec_video = p_es->i_codec;
                p_original_video = p_es;
                new_streams.push_back(*it);
            }
            else
                continue;
        }
        else
            continue;

        bool b_found = out_force_reload;
        for (std::vector<sout_stream_id_sys_t*>::iterator out_it = out_streams.begin();
             out_it != out_streams.end() && !b_found; ++out_it)
        {
            if (*out_it == *it)
                b_found = true;
        }
        if (!b_found)
            b_out_streams_changed = true;
    }

    // A subtitle may arrive before either A/V track. Never create a
    // subtitle-only renderer output. Blend one selected track at a time.
    if (p_original_video)
    {
        for (auto *sub : streams)
        {
            if (sub->fmt.i_cat != SPU_ES)
                continue;
            canRemux = false;
            i_codec_video = 0;
            new_streams.push_back(sub);
            if (!sub->p_sub_id)
                b_out_streams_changed = true;
            break;
        }
    }

    if (new_streams.empty())
    {
        p_intf->requestPlayerStop();
        return true;
    }

    /* Don't restart sout and CC session if streams didn't change */
    if (!out_force_reload && new_streams.size() == out_streams.size() && !b_out_streams_changed)
        return true;

    out_force_reload = false;

    const int requested = var_InheritInteger(p_stream, SOUT_CFG_PREFIX "conversion-quality");
    const bool nativeUhd = p_original_video &&
        p_original_video->video.i_visible_width == 3840 &&
        p_original_video->video.i_visible_height == 2160;
    int i_quality = vlccraft_CastQuality(requested, var_GetBool(p_stream, "cast-device-main10"),
        nativeUhd, var_GetInteger(p_stream, "cast-uhd-kbps"),
        !p_original_video || (transcoding_state & TRANSCODING_UHD_FAILED));
    const bool uhd = i_quality == CONVERSION_QUALITY_UHD;
    if (uhd)
    {
        canRemux = false;
        i_codec_video = 0;
    }

    const bool truehd = p_original_audio && p_original_audio->i_codec == VLC_CODEC_TRUEHD;
    const int audio_pid = p_original_audio ? p_original_audio->i_id : -1;
    const bool disc_video = p_original_video &&
        castDiscVideo(p_original_video->i_codec == VLC_CODEC_HEVC,
                      p_original_video->i_id, p_original_video->video.i_width,
                      truehd, audio_pid);
    // DVD MPEG-2 already requires video conversion. Avoid relying on
    // Dolby passthrough on receivers with limited Cast codec support.
    const bool dvd_video = p_original_video && p_original_video->i_codec == VLC_CODEC_MPGV
                        && p_original_audio && p_original_audio->i_codec == VLC_CODEC_A52;
    if (dvd_video || (uhd && p_original_audio))
    {
        canRemux = false;
        i_codec_audio = 0;
    }
    const bool stereo = !p_original_video || uhd || dvd_video ||
                        (p_original_audio && p_original_audio->audio.i_rate > 48000) ||
                        castStereoAudio(truehd, audio_pid, b_supports_video, disc_video);
    if (disc_video)
    {
        // The audio and video ES can arrive in either order. Decide only
        // after selecting both, so a video-only HEVC source can still remux.
        msg_Dbg(p_stream, "Using %s and stereo MP3 for UHD disc", uhd ? "HEVC" : "H.264");
        canRemux = false;
        i_codec_video = 0;
    }

    std::stringstream ssout;
    int new_transcoding_state = uhd ? TRANSCODING_UHD :
                                (transcoding_state & TRANSCODING_UHD_FAILED);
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
                 return false;
            if ( res == 2 )
                config_PutInt(RENDERER_CFG_PREFIX "show-perf-warning", 0 );
        }

        ssout << "transcode{";
        if ( i_codec_audio == 0 && p_original_audio )
        {
            ssout << GetAcodecOption( p_stream, &i_codec_audio,
                                      &p_original_audio->audio, i_quality, stereo );
            // Multichannel Vorbis still has a stereo MP3 fallback.
            if ( i_codec_audio == VLC_CODEC_MP3 )
                new_transcoding_state |= TRANSCODING_AUDIO;
        }
        if ( i_codec_video == 0 && p_original_video )
        {
            try {
                std::vector<vlc_fourcc_t> codecs { uhd ? VLC_CODEC_HEVC : VLC_CODEC_H264 };
                if (!disc_video && !uhd)
                    codecs.push_back(VLC_CODEC_VP8);
                ssout << vlc_sout_renderer_GetVcodecOption( p_stream, codecs,
                                        &i_codec_video,
                                        &p_original_video->video, i_quality );
                if (uhd && p_original_video->i_codec == VLC_CODEC_MPGV)
                    ssout << "deinterlace,deinterlace-module=deinterlace{mode=yadif},";
                new_transcoding_state |= TRANSCODING_VIDEO;
            } catch(const std::exception& e) {
                msg_Err(p_stream, "Cast video conversion failed: %s", e.what());
                return false;
            }
        }
        if (new_transcoding_state & TRANSCODING_VIDEO)
            ssout << "soverlay,";
        ssout << "}:";
    }

    const bool is_webm = ( i_codec_audio == VLC_CODEC_VORBIS ||
                           i_codec_audio == VLC_CODEC_OPUS ) &&
                         ( !p_original_video || i_codec_video == VLC_CODEC_VP8 ||
                           i_codec_video == VLC_CODEC_VP9 );

    // Audio-only Cast receivers can consume an elementary MP3 stream.
    // Avoid wrapping it in a Matroska container on this compatibility path.
    const bool raw_mp3 = !p_original_video && i_codec_audio == VLC_CODEC_MP3;
    if ( !p_original_video )
    {
        if (raw_mp3)
            mime = "audio/mpeg";
        else if( is_webm )
            mime = "audio/webm";
        else
            mime = "audio/x-matroska";
    }
    else
    {
        if ( is_webm )
            mime = "video/webm";
        else
            mime = "video/x-matroska";
    }

    ssout << "chromecast-proxy:"
          << "std{mux=" << (raw_mp3 ? "raw" : is_webm ? DEFAULT_MUXER_WEBM : DEFAULT_MUXER)
          << ",access=chromecast-http}";

    if ( !startSoutChain( p_stream, new_streams, ssout.str(),
                          new_transcoding_state ) )
        p_intf->requestPlayerStop();
    return true;
}

sout_stream_id_sys_t *sout_stream_sys_t::GetSubId( sout_stream_t *p_stream,
                                                   sout_stream_id_sys_t *id,
                                                   bool update )
{
    size_t i;

    assert( p_stream->p_sys == this );

    if ( update && UpdateOutput( p_stream ) == false )
        return NULL;

    for (i = 0; i < out_streams.size(); ++i)
    {
        if ( id == (sout_stream_id_sys_t*) out_streams[i] )
            return out_streams[i]->p_sub_id;
    }

    return NULL;
}

bool sout_stream_sys_t::isFlushing( sout_stream_t *p_stream )
{
    (void) p_stream;

    /* Make sure that all out_streams are flushed when flushing. This avoids
     * too many sout/cc restart when a stream is sending data while one other
     * is flushing */

    if (!cc_flushing)
        return false;

    for (size_t i = 0; i < out_streams.size(); ++i)
    {
        if ( !out_streams[i]->flushed )
            return true;
    }

    cc_flushing = false;
    for (size_t i = 0; i < out_streams.size(); ++i)
        out_streams[i]->flushed = false;

    return false;
}

static int Send(sout_stream_t *p_stream, void *_id, block_t *p_buffer)
{
    sout_stream_sys_t *p_sys = reinterpret_cast<sout_stream_sys_t *>( p_stream->p_sys );
    sout_stream_id_sys_t *id = reinterpret_cast<sout_stream_id_sys_t *>( _id );
    vlc_mutex_locker locker(&p_sys->lock);

    if( p_sys->isFlushing( p_stream ) || p_sys->cc_eof )
    {
        block_ChainRelease( p_buffer );
        return VLC_SUCCESS;
    }

    sout_stream_id_sys_t *next_id = p_sys->GetSubId( p_stream, id );
    if ( next_id == NULL )
    {
        block_ChainRelease( p_buffer );
        return VLC_EGENERIC;
    }

    int ret = sout_StreamIdSend(p_sys->p_out, next_id, p_buffer);
    if (ret != VLC_SUCCESS)
        DelInternal(p_stream, id, false);

    return ret;
}

static void Flush( sout_stream_t *p_stream, void *_id )
{
    sout_stream_sys_t *p_sys = reinterpret_cast<sout_stream_sys_t *>( p_stream->p_sys );
    sout_stream_id_sys_t *id = reinterpret_cast<sout_stream_id_sys_t *>( _id );
    vlc_mutex_locker locker(&p_sys->lock);

    sout_stream_id_sys_t *next_id = p_sys->GetSubId( p_stream, id, false );
    if ( next_id == NULL )
        return;
    id->flushed = true;

    if( !p_sys->cc_flushing )
    {
        p_sys->cc_flushing = true;

        p_sys->stopSoutChain( p_stream );

        p_sys->access_out_live.stop();

        if (p_sys->cc_has_input)
        {
            p_sys->p_intf->requestPlayerStop();
            p_sys->cc_has_input = false;
        }
        p_sys->out_force_reload = p_sys->es_changed = true;
    }
}

static void on_input_event_cb(void *data, enum cc_input_event event, union cc_input_arg arg )
{
    sout_stream_t *p_stream = reinterpret_cast<sout_stream_t*>(data);
    sout_stream_sys_t *p_sys = reinterpret_cast<sout_stream_sys_t *>( p_stream->p_sys );

    vlc_mutex_locker locker(&p_sys->lock);
    switch (event)
    {
        case CC_INPUT_EVENT_EOF:
            /* In case of EOF: stop the sout chain in order to drain all
             * sout/demuxers/access. If EOF changes to false, reset es_changed
             * in order to reload the sout from next Send calls. */
            p_sys->cc_eof = arg.eof;
            if( p_sys->cc_eof )
                p_sys->stopSoutChain( p_stream );
            else
                p_sys->out_force_reload = p_sys->es_changed = true;
            break;
        case CC_INPUT_EVENT_RETRY:
            p_sys->stopSoutChain( p_stream );
            if( p_sys->next_conversion != p_sys->transcoding_state )
            {
                p_sys->transcoding_state = p_sys->next_conversion;
                msg_Warn(p_stream, "Retrying Cast load with video conversion=%d, "
                         "MP3 conversion=%d",
                         !!(p_sys->transcoding_state & TRANSCODING_VIDEO),
                         !!(p_sys->transcoding_state & TRANSCODING_AUDIO));
                p_sys->out_force_reload = p_sys->es_changed = true;
            }
            break;
    }
}

static const struct sout_stream_operations ops = [] {
    struct sout_stream_operations ops{};
    ops.add = Add;
    ops.del = Del;
    ops.send = Send;
    ops.flush = Flush;
    ops.close = Close;
    return ops;
}();

/*****************************************************************************
 * Open: connect to the Chromecast and initialize the sout
 *****************************************************************************/
static int Open(vlc_object_t *p_this)
{
    vlc_object_t *parent = vlc_object_parent(p_this);
    sout_stream_t *p_stream = reinterpret_cast<sout_stream_t*>(p_this);
    sout_stream_sys_t *p_sys = NULL;
    intf_sys_t *p_intf = NULL;
    char *psz_ip = NULL;
    httpd_host_t *httpd_host = NULL;
    bool b_supports_video = true;
    int i_local_server_port;
    int i_device_port;
    std::stringstream ss;

    config_ChainParse(p_stream, SOUT_CFG_PREFIX, ppsz_sout_options, p_stream->p_cfg);

    psz_ip = var_GetNonEmptyString( p_stream, SOUT_CFG_PREFIX "ip");
    if ( psz_ip == NULL )
    {
        msg_Err( p_this, "missing Chromecast IP address" );
        goto error;
    }

    {
        char *model = var_GetString(p_stream, SOUT_CFG_PREFIX "device-name");
        cast_preflight(p_stream, psz_ip, model);
        free(model);
    }
    i_device_port = var_InheritInteger(p_stream, SOUT_CFG_PREFIX "port");
    i_local_server_port = var_InheritInteger(p_stream, SOUT_CFG_PREFIX "http-port");

    var_Create(p_stream, "http-port", VLC_VAR_INTEGER);
    var_SetInteger(p_stream, "http-port", i_local_server_port);
    var_Create(p_stream, "http-host", VLC_VAR_STRING);
    var_SetString(p_stream, "http-host", "");
    httpd_host = vlc_http_HostNew(VLC_OBJECT(p_stream));
    if (httpd_host == NULL)
        goto error;

    try
    {
        p_intf = new intf_sys_t( p_this, i_local_server_port, psz_ip, i_device_port,
                                 httpd_host );
    }
    catch (const std::runtime_error& err )
    {
        msg_Err( p_this, "cannot load the Chromecast controller (%s)", err.what() );
        goto error;
    }
    catch (const std::bad_alloc& )
    {
        p_intf = NULL;
        goto error;
    }

    b_supports_video = var_GetBool(p_stream, SOUT_CFG_PREFIX "video");

    try
    {
        p_sys = new sout_stream_sys_t( httpd_host, p_intf, b_supports_video,
                                                    i_local_server_port );
    }
    catch ( std::exception& ex )
    {
        msg_Err( p_stream, "Failed to instantiate sout_stream_sys_t: %s", ex.what() );
        p_sys = NULL;
        goto error;
    }

    p_intf->setOnInputEventCb(on_input_event_cb, p_stream);

    /* prevent sout-mux-caching since chromecast-proxy is already doing it */
    var_Create(parent, "sout-mux-caching", VLC_VAR_INTEGER);
    var_SetInteger(parent, "sout-mux-caching", 0);

    var_Create(parent, SOUT_CFG_PREFIX "sys", VLC_VAR_ADDRESS);
    var_SetAddress(parent, SOUT_CFG_PREFIX "sys", p_sys );

    var_Create(p_stream, SOUT_CFG_PREFIX "access-out-sys", VLC_VAR_ADDRESS);

    p_sys->access_out_live.stats.open(p_stream);

    // Set the sout callbacks.
    p_stream->ops = &ops;
    p_stream->p_sys = p_sys;

    free(psz_ip);

    return VLC_SUCCESS;

error:
    delete p_intf;
    if (httpd_host)
        httpd_HostDelete(httpd_host);
    free(psz_ip);
    delete p_sys;
    return VLC_EGENERIC;
}

/*****************************************************************************
 * Close: destroy interface
 *****************************************************************************/
static void Close(sout_stream_t *p_stream)
{
    vlc_object_t *parent = vlc_object_parent(p_stream);
    sout_stream_sys_t *p_sys = reinterpret_cast<sout_stream_sys_t *>( p_stream->p_sys );

    assert(p_sys->out_streams.empty() && p_sys->streams.empty());
    var_Destroy(parent, SOUT_CFG_PREFIX "sys");
    var_Destroy(parent, SOUT_CFG_PREFIX "sout-mux-caching");

    assert(p_sys->streams.empty() && p_sys->out_streams.empty());

    httpd_host_t *httpd_host = p_sys->httpd_host;
    p_sys->access_out_live.shutdown();
    delete p_sys->p_intf;
    delete p_sys;
    /* Delete last since p_intf and p_sys depends on httpd_host */
    httpd_HostDelete(httpd_host);
}
