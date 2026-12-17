/* SPDX-License-Identifier: LGPL-2.1-or-later
 * Linux audio renderer. Only the optional sender speaks AirPlay on the wire. */
#ifdef HAVE_CONFIG_H
# include "config.h"
#endif
#include <vlc_common.h>
#include <vlc_plugin.h>
#include <vlc_block.h>
#include <vlc_sout.h>
#include <vlc_configuration.h>
#include <vlc_spawn.h>
#include <vlc_network.h>
#include <arpa/inet.h>
#include <errno.h>
#include <signal.h>
#include <sys/wait.h>

struct sender {
    char host[INET6_ADDRSTRLEN];
    char port[6];
    int fd;
    pid_t pid;
    bool ready;
};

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

static void *AddPCM(sout_stream_t *out, const es_format_t *fmt, const char *id)
{
    (void)id;
    struct sender *sys = out->p_sys;
    if (sys->fd >= 0 || fmt->i_cat != AUDIO_ES || fmt->i_codec != VLC_CODEC_S16L ||
        fmt->audio.i_channels != 2 || fmt->audio.i_rate != 44100)
        return NULL;
    int sockets[2];
    if (vlc_socketpair(AF_UNIX, SOCK_STREAM, 0, sockets, false))
        return NULL;
    char *helper = config_GetSysPath(VLC_PKG_LIB_DIR, "vlccraft-airplay2");
    const char *args[] = { helper, sys->host, sys->port, NULL };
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
    if (n != sizeof(ack) || memcmp(ack, "READY\n", sizeof(ack))) {
        if (n < 0 && errno == EAGAIN)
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
    sys->ready = true;
    msg_Dbg(out, "AirPlay 2 audio session ready");
    return sys;
}

static void DelPCM(sout_stream_t *out, void *id)
{
    (void)out;
    Stop(id);
}

static int SendPCM(sout_stream_t *out, void *id, block_t *frame)
{
    struct sender *sys = id;
    size_t done = 0;
    while (sys->fd >= 0 && done < frame->i_buffer) {
        ssize_t n = send(sys->fd, frame->p_buffer + done, frame->i_buffer - done, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR)
            continue;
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
    static const char *const options[] = { "ip", "port", NULL };
    config_ChainParse(out, "sout-airplay2-", options, out->p_cfg);
    char *ip = var_GetString(out, "sout-airplay2-ip");
    int64_t port = var_GetInteger(out, "sout-airplay2-port");
    unsigned char addr[16];
    if (!ip || port < 1 || port > 65535 ||
        (inet_pton(AF_INET, ip, addr) != 1 && inet_pton(AF_INET6, ip, addr) != 1)) {
        free(ip);
        return VLC_EGENERIC;
    }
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

vlc_module_begin()
    set_description(N_("AirPlay 2 audio (experimental)"))
    set_capability("sout output", 0)
    set_subcategory(SUBCAT_SOUT_STREAM)
    add_shortcut("airplay2")
    add_string("sout-airplay2-ip", NULL, NULL, NULL)
        change_private()
    add_integer("sout-airplay2-port", 0, NULL, NULL)
        change_private()
    set_callback(Open)
    add_submodule()
        set_capability("sout output", 0)
        add_shortcut("airplay2pcm")
        set_callback(OpenPCM)
vlc_module_end()
