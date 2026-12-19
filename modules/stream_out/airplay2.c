/* SPDX-License-Identifier: LGPL-2.1-or-later
 * AirPlay 2 renderer for Linux and Windows. Only the optional senders speak
 * AirPlay on the wire. */
#ifdef HAVE_CONFIG_H
# include "config.h"
#endif
#include <vlc_common.h>
#include <vlc_plugin.h>
#include <vlc_block.h>
#include <vlc_sout.h>
#include <vlc_configuration.h>
#include <vlc_spawn.h>
#include "cast_preflight.h"
#include "cast_vaapi.h"
#include <vlc_network.h>
#include <errno.h>
#include <vlc_interrupt.h>
#ifndef _WIN32
# include <arpa/inet.h>
# include <poll.h>
# include <signal.h>
# include <sys/wait.h>
#endif

struct sender {
    char host[INET6_ADDRSTRLEN];
    char port[6];
    int fd, stats;
    pid_t pid;
    struct cast_rate feedback;
    vlc_tick_t last_sample;
    bool ready;
    bool failed;
#ifdef _WIN32
    void *pipe, *reply, *process, *done, *wake; /* Windows handles */
    char line[256];
    size_t pending;
#endif
};

#ifdef _WIN32
# include "airplay2_win32.h"
#endif

#define CAST_STATS "vlccraft-cast-stats"

static void VideoStatus(sout_access_out_t *access, struct sender *sys, const char *state)
{
    char text[180];
    snprintf(text, sizeof(text), "AirPlay 2\n\n\n\n\n\n\n%s\n0\n%u\n%u\n%s",
             sys->host, (unsigned)var_InheritInteger(access, "cast-link-mbps"),
             (unsigned)var_InheritInteger(access, "cast-decoder-mbps"), state);
    var_SetString(vlc_object_instance(access), CAST_STATS, text);
}

/* The media pipe runs before the final encoder. Only the sender knows
 * its negotiated format and the bytes actually written to the receiver. */
static void VideoStats(sout_access_out_t *access, struct sender *sys)
{
    char packet[160], codec[6], mode[16] = "";
#ifdef _WIN32
    ssize_t n = sys->fd >= 0 ? WinStats(sys, packet, sizeof(packet)) : 0;
#else
    ssize_t n = recv(sys->stats, packet, sizeof(packet)-1, MSG_DONTWAIT);
#endif
    if (n <= 0)
        return;
    packet[n] = 0;
    unsigned w, h, audio, target, speed, fps;
    if (sscanf(packet, "%u %u %5s %u %u %u %u %15s", &w, &h, codec, &audio,
               &target, &speed, &fps, mode) < 7 || !w || !h)
        return;
    const vlc_tick_t now = vlc_tick_now();
    const vlc_tick_t interval = now - sys->last_sample;
    sys->last_sample = now;
    unsigned nominal = var_InheritInteger(access, "cast-fps10");
    if (!nominal)
        nominal = 240;
    bool regular = interval >= VLC_TICK_FROM_MS(700) && interval < VLC_TICK_FROM_SEC(3);
    unsigned active = cast_feedback(var_InheritAddress(access, "cast-live-owner"),
                                    &sys->feedback, regular && fps * 100 < nominal * 94,
                                    regular && fps * 100 >= nominal * 98);
    if (active)
        target = active;
    const char *scale = !strcmp(mode, "quality") ? "LiveActionSR Quality" :
                        !strcmp(mode, "balanced") ? "LiveActionSR Balanced" : "";
    char text[512], rate[40] = "";
    if (target) {
        char *basis = var_InheritString(access, "cast-rate-evidence");
        snprintf(rate, sizeof rate, "%u.%02u Mbps%s%s", target/1000, target%1000/10,
                 basis ? " · " : "", basis ? basis : "");
        free(basis);
    }
    snprintf(text, sizeof text,
             "AirPlay 2\n%u×%u · %s · %u.%u fps\n%s\n%s\n%u.%02u Mbps (video)\n%s\n\n%s\n%" PRId64 "\n%u\n%u",
             w, h, !strcmp(codec, "true") ?
             (active && var_InheritBool(access, "cast-hevc-main10") ? "HEVC Main 10" : "HEVC") : "H.264", fps/10, fps%10,
             audio == 2 ? "ALAC · 44.1 kHz · Stereo" :
             audio == 8 ? "AAC-ELD · 44.1 kHz · Stereo" : "",
             scale, speed/1000, speed%1000/10, rate, sys->host, vlc_tick_now(),
             (unsigned)var_InheritInteger(access, "cast-link-mbps"),
             (unsigned)var_InheritInteger(access, "cast-decoder-mbps"));
    var_SetString(vlc_object_instance(access), CAST_STATS, text);
}

#ifndef _WIN32
static void Stop(struct sender *sys)
{
    if (sys->fd < 0)
        return;

    close(sys->fd);
    sys->fd = -1;
    // Let the sender drain its final packets. Never leave the player waiting
    // indefinitely for a receiver which disappeared during setup.
    const unsigned grace = sys->ready ? 160 : 5;
    sys->ready = false;
    for (unsigned i = 0; i < grace + 10; ++i) {
        int status;
        pid_t rc = waitpid(sys->pid, &status, WNOHANG);
        if (rc == sys->pid || (rc < 0 && errno == ECHILD))
            return;
        if (i == grace)
            kill(sys->pid, SIGTERM);
        vlc_tick_sleep(VLC_TICK_FROM_MS(20));
    }
    kill(sys->pid, SIGKILL);
    vlc_waitpid(sys->pid);
}
#endif

static void *AddPCM(sout_stream_t *out, const es_format_t *fmt, const char *id)
{
    (void)id;
    struct sender *sys = out->p_sys;
    if (sys->fd >= 0 || fmt->i_cat != AUDIO_ES || fmt->i_codec != VLC_CODEC_S16L ||
        fmt->audio.i_channels != 2 || fmt->audio.i_rate != 44100)
        return NULL;
#ifdef _WIN32
    const bool limited = var_InheritInteger(out, "cast-video-kbps") == 0;
    const char *args[] = { "vlccraft-airplay2.exe", sys->host, sys->port,
                           limited ? "--alac" : NULL, NULL };
    /* Bound buffered PCM so the final queued samples fit the shutdown grace. */
    if (WinStart(VLC_OBJECT(out), sys, args[0], args, 16384)) {
        msg_Err(out, "Cannot start the AirPlay 2 audio sender");
        Stop(sys);
        return NULL;
    }
    /* Setup includes pairing, encrypted SETUP, an optional event connection
     * and RECORD. Do not accept audio before the session exists. */
    char ack[6];
    ssize_t n = WinReadAll(sys, ack, sizeof(ack), 8000);
    const bool timed_out = n < 0;
#else
    int sockets[2];
    if (vlc_socketpair(AF_UNIX, SOCK_STREAM, 0, sockets, false))
        return NULL;
    char *helper = config_GetSysPath(VLC_PKG_LIB_DIR, "vlccraft-airplay2");
    const bool limited = var_InheritInteger(out, "cast-video-kbps") == 0;
    const char *args[] = { helper, sys->host, sys->port, limited ? "--alac" : NULL, NULL };
    const int fds[] = { sockets[1], sockets[1], STDERR_FILENO, -1 };
    const struct timeval timeout = { .tv_sec = 4 };
    // Setup includes pairing, encrypted SETUP, an optional event connection
    // and RECORD. Bound the whole handshake separately from PCM writes.
    const struct timeval handshake = { .tv_sec = 8 };
    // Bound buffered PCM so the final queued samples fit the shutdown grace.
    const int capacity = 16384;
    bool ok = helper && !setsockopt(sockets[0], SOL_SOCKET, SO_SNDBUF,
                                    &capacity, sizeof(capacity)) &&
              !setsockopt(sockets[0], SOL_SOCKET, SO_SNDTIMEO,
                                    &timeout, sizeof(timeout)) &&
              !setsockopt(sockets[0], SOL_SOCKET, SO_RCVTIMEO,
                          &handshake, sizeof(handshake)) &&
              !vlc_spawn(&sys->pid, helper, fds, args);
    free(helper);
    close(sockets[1]);
    if (!ok) {
        msg_Err(out, "Cannot start the AirPlay 2 audio sender");
        close(sockets[0]);
        return NULL;
    }
    sys->fd = sockets[0];
    // Do not accept audio before the receiver has established a session.
    char ack[6];
    ssize_t n = recv(sys->fd, ack, sizeof(ack), MSG_WAITALL);
    const bool timed_out = n < 0 && errno == EAGAIN;
#endif
    if (n != sizeof(ack) || memcmp(ack, "READY\n", sizeof(ack))) {
        if (timed_out)
            msg_Err(out, "AirPlay 2 setup timed out. Check receiver availability and network filtering.");
        else if (n != sizeof(ack))
            msg_Err(out, "AirPlay 2 sender exited before setup completed");
        else if (!memcmp(ack, "CONN!\n", sizeof(ack)))
            msg_Err(out, "AirPlay 2 control port unavailable. Check the selected receiver and network.");
        else if (!memcmp(ack, "AUTH!\n", sizeof(ack)))
            msg_Err(out, "AirPlay 2 authentication failed. PIN-only receivers are unsupported.");
        else if (!memcmp(ack, "BIND!\n", sizeof(ack)))
            msg_Err(out, "AirPlay 2 requires free local UDP ports 8011 and 8012");
        else if (!memcmp(ack, "SETUP\n", sizeof(ack)))
            msg_Err(out, "AirPlay 2 media setup failed. Check receiver and timing port availability.");
        else if (!memcmp(ack, "AUDIO\n", sizeof(ack)))
            msg_Err(out, "AirPlay 2 audio setup failed. Check UDP 8011 and 8012 from the selected receiver.");
        else
            msg_Err(out, "AirPlay 2 receiver did not confirm the audio session");
        Stop(sys);
        return NULL;
    }
    char stats[160];
    snprintf(stats, sizeof stats, "AirPlay 2\n\nPCM · 16-bit · 44.1 kHz · Stereo\n\n\n\n\n%s", sys->host);
    var_Create(vlc_object_instance(out), CAST_STATS, VLC_VAR_STRING);
    var_SetString(vlc_object_instance(out), CAST_STATS, stats);
    sys->ready = true;
    msg_Dbg(out, "AirPlay 2 audio session ready");
    return sys;
}

static void DelPCM(sout_stream_t *out, void *id)
{
    var_Destroy(vlc_object_instance(out), CAST_STATS);
    Stop(id);
}

static int SendPCM(sout_stream_t *out, void *id, block_t *frame)
{
    struct sender *sys = id;
    size_t done = 0;
    while (sys->fd >= 0 && done < frame->i_buffer) {
#ifdef _WIN32
        /* A stalled sender must not hold the player for more than four seconds. */
        ssize_t n = WinWrite(sys, frame->p_buffer + done, frame->i_buffer - done, 4000, false);
#else
        ssize_t n = send(sys->fd, frame->p_buffer + done, frame->i_buffer - done, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR)
            continue;
#endif
        if (n <= 0) {
            msg_Err(out, "AirPlay 2 audio sender disconnected or stalled");
            Stop(sys);
            break;
        }
        done += n;
    }
    block_Release(frame);
    return sys->fd >= 0 ? VLC_SUCCESS : VLC_EGENERIC;
}

static int OpenPCM(vlc_object_t *obj)
{
    sout_stream_t *out = (sout_stream_t *)obj;
    struct sender *sys = var_InheritAddress(out, "airplay2-sender");
    if (!sys)
        return VLC_EGENERIC;
    static const struct sout_stream_operations ops = {
        .add = AddPCM, .del = DelPCM, .send = SendPCM,
    };
    out->ops = &ops;
    out->p_sys = sys;
    return VLC_SUCCESS;
}

static void *Add(sout_stream_t *out, const es_format_t *fmt, const char *id)
{
    if (fmt->i_cat != AUDIO_ES)
        return NULL;
    return sout_StreamIdAdd(out->p_sys, fmt, id);
}

static void Del(sout_stream_t *out, void *id)
{
    sout_StreamIdDel(out->p_sys, id);
}

static int Send(sout_stream_t *out, void *id, block_t *frame)
{
    return sout_StreamIdSend(out->p_sys, id, frame);
}

static void Flush(sout_stream_t *out, void *id)
{
    sout_StreamFlush(out->p_sys, id);
}

static void Close(sout_stream_t *out)
{
    sout_StreamChainDelete(out->p_sys, NULL);
    Stop(var_GetAddress(out, "airplay2-sender"));
}

static int Open(vlc_object_t *obj)
{
    sout_stream_t *out = (sout_stream_t *)obj;
    /* Every entry of this plugin also answers to the plugin name. Serve
     * only the chain that was asked for, whatever the probing order. */
    if (out->psz_name && strcmp(out->psz_name, "airplay2"))
        return VLC_EGENERIC;
    static const char *const options[] = { "ip", "port", "device-name", NULL };
    config_ChainParse(out, "sout-airplay2-", options, out->p_cfg);
    char *ip = var_GetString(out, "sout-airplay2-ip");
    int64_t port = var_GetInteger(out, "sout-airplay2-port");
    unsigned char addr[16];
    if (!ip || port < 1 || port > 65535 ||
        (inet_pton(AF_INET, ip, addr) != 1 && inet_pton(AF_INET6, ip, addr) != 1)) {
        free(ip);
        return VLC_EGENERIC;
    }
    char *model = var_GetString(out, "sout-airplay2-device-name");
    cast_preflight(out, ip, model);
    free(model);
    struct sender *sys = vlc_obj_malloc(obj, sizeof(*sys));
    if (!sys) {
        free(ip);
        return VLC_ENOMEM;
    }
    sys->fd = -1;
    sys->ready = false;
    snprintf(sys->host, sizeof(sys->host), "%s", ip);
    snprintf(sys->port, sizeof(sys->port), "%u", (unsigned)port);
    free(ip);
    var_Create(out, "airplay2-sender", VLC_VAR_ADDRESS);
    var_SetAddress(out, "airplay2-sender", sys);
    out->p_sys = sout_StreamChainNew(obj,
        "transcode{acodec=s16l,channels=2,samplerate=44100}:airplay2pcm", NULL);
    if (!out->p_sys)
        return VLC_EGENERIC;
    static const struct sout_stream_operations ops = {
        .add = Add, .del = Del, .send = Send, .flush = Flush, .close = Close,
    };
    out->ops = &ops;
    return VLC_SUCCESS;
}

/* Feed the selected tracks as one synchronized stream. Start on first
 * write so a slow optical drive cannot time out an idle receiver. */
#ifdef _WIN32
static int StartVideo(sout_access_out_t *access, struct sender *sys)
{
    /* Same sender and arguments as the Linux launcher. The input is always
     * the selected movie, never the screen. Native 4K arrives as HEVC that
     * the player already encoded, with lossless PCM. */
    const bool native = var_InheritBool(access, "cast-native-hevc");
    char kbps[16];
    snprintf(kbps, sizeof(kbps), "%u",
             __MAX(1000u, (unsigned)var_InheritInteger(access, "cast-uhd-kbps")));
    const char *standard[] = { "vlccraft-doubletake.exe", "-target", sys->host, "-port", sys->port,
        "-video-source", "-", "-video-codec", "h264", "-s", "1920x1080@30",
        "-port-range", "8011-8013", NULL };
    const char *direct[] = { "vlccraft-doubletake.exe", "-target", sys->host, "-port", sys->port,
        "-video-source", "-", "-video-codec", "hevc", "-s", "3840x2160@24", "-bitrate", kbps,
        "-port-range", "8011-8013", NULL };
    const char **args = native ? direct : standard;
    WinVideoEnvironment();
    SetEnvironmentVariableW(L"VLCCRAFT_AIRPLAY_VAAPI_TEST", native ? L"1" : NULL);
    if (WinStart(VLC_OBJECT(access), sys, AIRPLAY_VIDEO_SENDER, args, 1 << 20)) {
        Stop(sys);
        return VLC_EGENERIC;
    }
    msg_Dbg(access, "Started AirPlay media sender");
    return VLC_SUCCESS;
}
#else
static int StartVideo(sout_access_out_t *access, struct sender *sys)
{
    char *helper = config_GetSysPath(VLC_PKG_LIB_DIR, "vlccraft-airplay-video");
    int pair[2];
    if (!helper || vlc_socketpair(AF_UNIX, SOCK_STREAM, 0, pair, false)) {
        free(helper);
        return VLC_EGENERIC;
    }
    char kbps[16];
    snprintf(kbps, sizeof(kbps), "%lld", (long long)var_InheritInteger(access, "cast-uhd-kbps"));
    const char *args[] = { helper, sys->host, sys->port, kbps,
        var_InheritBool(access, "cast-native-hevc") ? "native" : NULL, NULL };
    int status[2] = {-1, -1};
    if (vlc_socketpair(AF_UNIX, SOCK_DGRAM, 0, status, false)) {
        close(pair[0]);
        close(pair[1]);
        free(helper);
        return VLC_EGENERIC;
    }
    const int fds[] = { pair[1], STDERR_FILENO, STDERR_FILENO, status[1], -1 };
    bool ok = !vlc_spawn(&sys->pid, helper, fds, args);
    free(helper);
    close(pair[1]);
    close(status[1]);
    if (!ok) {
        close(status[0]);
        close(pair[0]);
        return VLC_EGENERIC;
    }
    sys->stats = status[0];
    sys->fd = pair[0];
    msg_Dbg(access, "Started AirPlay media sender");
    return VLC_SUCCESS;
}
#endif

static ssize_t WriteVideo(sout_access_out_t *access, block_t *block)
{
    struct sender *sys = access->p_sys;
    ssize_t total = 0;
    if (sys->failed) {
        block_ChainRelease(block);
        return -1;
    }
    if (sys->fd < 0 && StartVideo(access, sys))
        goto fail;
    VideoStats(access, sys);
    while (block) {
        size_t offset = 0;
        while (offset < block->i_buffer) {
#ifdef _WIN32
            /* Allow time for the first PIN prompt. Input cancellation
             * interrupts the wait even while the TV is pairing. */
            ssize_t n = WinWrite(sys, block->p_buffer + offset,
                                 block->i_buffer - offset, 60000, true);
#else
            ssize_t n = send(sys->fd, block->p_buffer + offset,
                             block->i_buffer - offset, MSG_NOSIGNAL | MSG_DONTWAIT);
            if (n < 0 && errno == EINTR)
                continue;
            if (n < 0 && errno == EAGAIN) {
                /* Allow time for the first PIN prompt. Input cancellation
                 * interrupts the wait even while the TV is pairing. */
                struct pollfd pfd = { .fd = sys->fd, .events = POLLOUT };
                if (vlc_poll_i11e(&pfd, 1, 60000) > 0 && (pfd.revents & POLLOUT))
                    continue;
            }
#endif
            if (n <= 0)
                goto fail;
            offset += n;
            total += n;
        }
        block_t *next = block->p_next;
        block_Release(block);
        block = next;
    }
    return total;
fail:
    block_ChainRelease(block);
    if (!sys->failed)
        msg_Err(access, "AirPlay video sender unavailable or disconnected");
    sys->failed = true; /* Do not prompt again for this output. */
    VideoStatus(access, sys, "disconnected");
    Stop(sys);
    return -1;
}

static void CloseVideoAccess(vlc_object_t *obj)
{
    struct sender *sys = ((sout_access_out_t *)obj)->p_sys;
    var_Destroy(vlc_object_instance(obj), CAST_STATS);
    if (sys->stats >= 0)
        close(sys->stats);
    Stop(sys);
}

static int OpenVideoAccess(vlc_object_t *obj)
{
    sout_access_out_t *access = (sout_access_out_t *)obj;
    const char *path = access->psz_path;
    char host[INET_ADDRSTRLEN], tail;
    unsigned port;
    struct in_addr addr;
    if (!path || sscanf(path, "%15[0-9.]:%5u%c", host, &port, &tail) != 2 ||
        !port || port > 65535 || inet_pton(AF_INET, host, &addr) != 1)
        return VLC_EGENERIC;
    struct sender *sys = vlc_obj_calloc(obj, 1, sizeof(*sys));
    if (!sys)
        return VLC_ENOMEM;
    sys->fd = -1;
    sys->stats = -1;
    var_Create(vlc_object_instance(obj), CAST_STATS, VLC_VAR_STRING);
    strcpy(sys->host, host);
    snprintf(sys->port, sizeof(sys->port), "%u", port);
    access->p_sys = sys;
    access->pf_write = WriteVideo;
    VideoStatus(access, sys, "connecting");
    return VLC_SUCCESS;
}

struct video_output {
    sout_stream_t *stream;
    vlc_tick_t offset, end;
    unsigned tracks;
    bool reset;
};

static sout_stream_t *VideoChain(sout_stream_t *out, const es_format_t *fmt)
{
    char *ip = var_GetString(out, "sout-airplayvideo-ip");
    if (!ip)
        return NULL;
    unsigned port = var_GetInteger(out, "sout-airplayvideo-port");
    char *chain;
    int len;
    const unsigned kbps = var_GetInteger(out, "cast-video-kbps");
    const unsigned uhd = var_GetInteger(out, "cast-uhd-kbps");
    const char *native = getenv("VLCCRAFT_AIRPLAY_VAAPI_TEST");
    const char *main10 = getenv("VLCCRAFT_AIRPLAY_MAIN10");
    const video_format_t *v = &fmt->video;
    bool forced = native && !strcmp(native, "1");
    bool film = fmt->i_cat == VIDEO_ES && v->i_visible_width == 3840 &&
        v->i_visible_height == 2160 && v->i_frame_rate_base &&
        /* Matroska timestamps can round 24000/1001 to 250000/10427. */
        v->i_frame_rate * 1000ULL >= 23970ULL * v->i_frame_rate_base &&
        v->i_frame_rate * 1000ULL <= 24005ULL * v->i_frame_rate_base;
    bool ten = main10 ? !strcmp(main10, "1") : var_GetBool(out, "cast-device-main10");
    bool direct = forced || (!native && film && ten && uhd >= 1000);
    var_SetBool(out, "cast-hevc-main10", direct && ten);
    if (direct && !forced && !CanEncodeUhdVaapi(out, uhd * 1000, VLC_CODEC_P010)) {
        var_SetBool(out, "cast-hevc-main10", false);
        direct = false;
    }
    var_SetBool(out, "cast-native-hevc", direct);
    /* Register audio before Matroska seals its header. Gather keeps the
     * encoded tracks registered when repeat reopens the same media. */
    if (direct) {
        int64_t cache = var_InheritInteger(out, "sout-mux-caching");
        var_Create(out, "sout-mux-caching", VLC_VAR_INTEGER);
        var_SetInteger(out, "sout-mux-caching", __MAX(2000, cache));
    }
    msg_Dbg(out, "AirPlay input %ux%u %u/%u, native=%d Main10=%d",
            v->i_visible_width, v->i_visible_height, v->i_frame_rate,
            v->i_frame_rate_base, direct, direct && ten);
    if (direct)
        len = asprintf(&chain, "transcode{acodec=s16l,channels=2,samplerate=48000,vcodec=hevc,"
                       "venc=" CAST_HEVC_VENC ",vb=%u}"
                       ":gather:std{access=airplayvideots,mux=avformat{mux=matroska,options={live=1},reset-ts},dst=%s:%u}", __MAX(1000u, (unsigned)var_GetInteger(out, "cast-uhd-kbps")) * 1000, ip, (unsigned)port);
    else
        len = asprintf(&chain, "transcode{vcodec=h264,venc=x264{preset=veryfast,tune=zerolatency},"
                       "vb=%u,acodec=mp4a,aenc=avcodec{strict=-2},ab=192,channels=2,samplerate=48000}"
                       ":gather:std{access=airplayvideots,mux=ts,dst=%s:%u}", __MIN(8000u, kbps ? kbps : 1000), ip, (unsigned)port);
    free(ip);
    if (len < 0)
        return NULL;
    sout_stream_t *stream = sout_StreamChainNew(VLC_OBJECT(out), chain, NULL);
    free(chain);
    return stream;
}

static void *AddVideo(sout_stream_t *out, const es_format_t *fmt, const char *id)
{
    struct video_output *sys = out->p_sys;
    if (fmt->i_cat != AUDIO_ES && fmt->i_cat != VIDEO_ES)
        return NULL;
    if (fmt->i_cat == VIDEO_ES && fmt->video.i_frame_rate_base)
        var_SetInteger(out, "cast-fps10", 10LL * fmt->video.i_frame_rate / fmt->video.i_frame_rate_base);
    if (!sys->stream && !(sys->stream = VideoChain(out, fmt)))
        return NULL;
    void *track = sout_StreamIdAdd(sys->stream, fmt, id);
    if (track)
        sys->tracks++;
    return track;
}

static void DelVideo(sout_stream_t *out, void *id)
{
    struct video_output *sys = out->p_sys;
    sout_StreamIdDel(sys->stream, id);
    /* Repeat replaces all tracks without a seek flush. Rebase the next
     * input once, preserving A/V offsets and the open sender session. */
    if (--sys->tracks == 0 && sys->end != VLC_TICK_INVALID) {
        /* The TS chain drains and reopens its 48 kHz AAC-LC encoder.
         * Reserve one packet each for end padding and encoder priming,
         * shifting both tracks together. PCM and seeks need no guard. */
        if (!var_GetBool(out, "cast-native-hevc"))
            sys->end += vlc_tick_from_samples(2 * 1024, 48000);
        sys->reset = true;
    }
}

static void FlushVideo(sout_stream_t *out, void *id)
{
    struct video_output *sys = out->p_sys;
    sout_StreamFlush(sys->stream, id);
    sys->reset = sys->end != VLC_TICK_INVALID;
}

static int SendVideo(sout_stream_t *out, void *id, block_t *frame)
{
    struct video_output *sys = out->p_sys;
    // Continue the same mux and AirPlay session across seeks. Apply one
    // translation to both tracks so a jump never becomes a playback delay.
    for (block_t *b = frame; b; b = b->p_next) {
        vlc_tick_t stamp = b->i_dts != VLC_TICK_INVALID ? b->i_dts : b->i_pts;
        if (stamp == VLC_TICK_INVALID)
            continue;
        if (sys->reset) {
            sys->offset = sys->end - stamp;
            sys->reset = false;
            msg_Dbg(out, "Continuing AirPlay session after seek or input change");
        }
        if (b->i_dts != VLC_TICK_INVALID)
            b->i_dts += sys->offset;
        if (b->i_pts != VLC_TICK_INVALID)
            b->i_pts += sys->offset;
        vlc_tick_t end = stamp + sys->offset + __MAX(b->i_length, VLC_TICK_FROM_MS(1));
        if (sys->end == VLC_TICK_INVALID || end > sys->end)
            sys->end = end;
    }
    return sout_StreamIdSend(sys->stream, id, frame);
}

static void CloseVideo(sout_stream_t *out)
{
    struct video_output *sys = out->p_sys;
    if (sys->stream)
        sout_StreamChainDelete(sys->stream, NULL);
}

static int OpenVideo(vlc_object_t *obj)
{
    sout_stream_t *out = (sout_stream_t *)obj;
    if (out->psz_name && strcmp(out->psz_name, "airplayvideo"))
        return VLC_EGENERIC;
    static const char *const options[] = { "ip", "port", "device-name", NULL };
    config_ChainParse(out, "sout-airplayvideo-", options, out->p_cfg);
    char *ip = var_GetString(out, "sout-airplayvideo-ip");
    int64_t port = var_GetInteger(out, "sout-airplayvideo-port");
    struct in_addr addr;
    if (!ip || inet_pton(AF_INET, ip, &addr) != 1 || port < 1 || port > 65535) {
        free(ip);
        return VLC_EGENERIC;
    }
    char *model = var_GetString(out, "sout-airplayvideo-device-name");
    cast_preflight(out, ip, model);
    free(model);
    free(ip);
    var_Create(out, "cast-hevc-main10", VLC_VAR_BOOL);
    var_Create(out, "cast-native-hevc", VLC_VAR_BOOL);
    struct video_output *sys = vlc_obj_calloc(obj, 1, sizeof(*sys));
    if (!sys)
        return VLC_ENOMEM;
    sys->end = VLC_TICK_INVALID;
    out->p_sys = sys;
    static const struct sout_stream_operations ops = {
        .add = AddVideo, .del = DelVideo, .send = SendVideo, .flush = FlushVideo, .close = CloseVideo,
    };
    out->ops = &ops;
    return VLC_SUCCESS;
}

vlc_module_begin()
    set_description(N_("AirPlay 2"))
    set_capability("sout output", 0)
    set_subcategory(SUBCAT_SOUT_STREAM)
    add_shortcut("airplay2")
    add_string("sout-airplay2-device-name", NULL, NULL, NULL)
        change_private()
    add_string("sout-airplay2-ip", NULL, NULL, NULL)
        change_private()
    add_integer("sout-airplay2-port", 0, NULL, NULL)
        change_private()
    set_callback(Open)
    add_submodule()
        set_capability("sout output", 0)
        add_shortcut("airplay2pcm")
        set_callback(OpenPCM)
    add_submodule()
        set_capability("sout output", 0)
        add_shortcut("airplayvideo")
        add_string("sout-airplayvideo-device-name", NULL, NULL, NULL)
            change_private()
        add_string("sout-airplayvideo-ip", NULL, NULL, NULL)
            change_private()
        add_integer("sout-airplayvideo-port", 0, NULL, NULL)
            change_private()
        set_callback(OpenVideo)
    add_submodule()
        set_capability("sout access", 0)
        add_shortcut("airplayvideots")
        set_callbacks(OpenVideoAccess, CloseVideoAccess)
vlc_module_end()
