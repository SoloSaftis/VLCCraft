/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef VLCCRAFT_CAST_PREFLIGHT_H
#define VLCCRAFT_CAST_PREFLIGHT_H
#include <vlc_configuration.h>
#include "cast_rate.h"
#ifdef __linux__
#include <vlc_spawn.h>
#include <vlc_interrupt.h>
#include <vlc_network.h>
#include <poll.h>
#include <signal.h>
#include <unistd.h>
#endif

/* Once per output, before opening the receiver or encoder. Do not repeat on seek. */
static inline void cast_preflight(sout_stream_t *out, const char *host, const char *model)
{
    unsigned video = 50000, audio = 320, uhd = 50000, port = 0, decoder = 0;
    bool main10 = false;
    char evidence[32] = "fallback";
#ifdef __linux__
    char *path = config_GetSysPath(VLC_PKG_LIB_DIR, "cast-preflight");
    int pair[2];
    if (host && path && !vlc_socketpair(AF_UNIX, SOCK_STREAM, 0, pair, false)) {
        const char *argv[] = { path, host, model ? model : "", NULL };
        const int fds[] = { pair[1], pair[1], STDERR_FILENO, -1 };
        pid_t pid;
        int err = vlc_spawn(&pid, path, fds, argv);
        close(pair[1]);
        if (!err) {
            struct pollfd pfd = { pair[0], POLLIN, 0 };
            if (vlc_poll_i11e(&pfd, 1, 2700) > 0) {
                char buf[100], label[32];
                unsigned v, a, u, l, d, ten = 0;
                ssize_t n = recv(pair[0], buf, sizeof(buf)-1, MSG_DONTWAIT);
                if (n > 0) {
                    buf[n] = 0;
                    if (sscanf(buf, "%u %u %31s %u %u %u %u", &v, &a, label, &u, &l, &d, &ten) >= 6 &&
                        u <= v && l <= 100000 && d <= 500 &&
                        v <= 500000 && (a == 128 || a == 192 || a == 320)) {
                        video = v;
                        uhd = u;
                        port = l;
                        decoder = d;
                        main10 = ten == 1;
                        audio = a;
                        strcpy(evidence, label);
                    }
                }
            } else
                kill(pid, SIGKILL);
            vlc_waitpid(pid);
        }
        close(pair[0]);
    }
    free(path);
#else
    (void)host;
    (void)model;
#endif
    var_Create(out, "cast-device-main10", VLC_VAR_BOOL);
    var_SetBool(out, "cast-device-main10", main10);
    var_Create(out, "cast-live-owner", VLC_VAR_ADDRESS);
    var_SetAddress(out, "cast-live-owner", out);
    var_Create(out, "cast-request-kbps", VLC_VAR_INTEGER);
    var_Create(out, "cast-applied-kbps", VLC_VAR_INTEGER);
    var_Create(out, "cast-fps10", VLC_VAR_INTEGER);
    var_Create(out, "cast-link-mbps", VLC_VAR_INTEGER);
    var_SetInteger(out, "cast-link-mbps", port);
    var_Create(out, "cast-decoder-mbps", VLC_VAR_INTEGER);
    var_SetInteger(out, "cast-decoder-mbps", decoder);
    var_Create(out, "cast-uhd-kbps", VLC_VAR_INTEGER);
    var_SetInteger(out, "cast-uhd-kbps", uhd);
    var_Create(out, "cast-video-kbps", VLC_VAR_INTEGER);
    var_SetInteger(out, "cast-video-kbps", video);
    var_Create(out, "cast-audio-kbps", VLC_VAR_INTEGER);
    var_SetInteger(out, "cast-audio-kbps", audio);
    var_Create(out, "cast-rate-evidence", VLC_VAR_STRING);
    var_SetString(out, "cast-rate-evidence", evidence);
    msg_Dbg(out, "Cast preflight (%s): 4K target %u kbps, audio %u kbps", evidence, uhd, audio);
}

static inline unsigned cast_feedback(sout_stream_t *out, struct cast_rate *state,
                                     bool slow, bool healthy)
{
    if (!out)
        return 0;
    unsigned active = var_GetInteger(out, "cast-applied-kbps");
    if (active && active == var_GetInteger(out, "cast-request-kbps")) {
        unsigned ceiling = var_GetInteger(out, "cast-uhd-kbps");
        unsigned next = cast_rate_sample(state, active, ceiling, slow, healthy);
        if (next != active)
            var_SetInteger(out, "cast-request-kbps", next);
    }
    return active;
}
#endif
