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
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <icmpapi.h>
#include <ctype.h>

/* True when the receiver name has the word as a whole token. */
static inline bool cast_model_has(const char *model, const char *word)
{
    const size_t len = strlen(word);
    for (const char *p = model; *p; ) {
        while (*p && !isalnum((unsigned char)*p))
            p++;
        const char *start = p;
        while (isalnum((unsigned char)*p))
            p++;
        if ((size_t)(p - start) == len && !strncasecmp(start, word, len))
            return true;
    }
    return false;
}

/* The rules of the Linux cast-preflight helper with what Windows offers:
 * the speed of the adapter that routes to the receiver, an echo loss check
 * and the receiver profiles that were verified. Nothing leaves the LAN. */
static inline void cast_preflight_win32(const char *host, const char *model,
                                        unsigned *video, unsigned *audio, unsigned *uhd,
                                        unsigned *port, unsigned *decoder, bool *main10,
                                        char evidence[32])
{
    struct sockaddr_storage addr;
    memset(&addr, 0, sizeof(addr));
    struct sockaddr_in *v4 = (struct sockaddr_in *)&addr;
    struct sockaddr_in6 *v6 = (struct sockaddr_in6 *)&addr;
    bool local = false, loss = false;
    if (inet_pton(AF_INET, host, &v4->sin_addr) == 1) {
        v4->sin_family = AF_INET;
        const unsigned long ip = ntohl(v4->sin_addr.s_addr);
        local = !ip || ip >> 24 == 127 || ip >> 28 == 14;
    } else if (inet_pton(AF_INET6, host, &v6->sin6_addr) == 1) {
        v6->sin6_family = AF_INET6;
        local = IN6_IS_ADDR_UNSPECIFIED(&v6->sin6_addr) || IN6_IS_ADDR_LOOPBACK(&v6->sin6_addr) ||
                IN6_IS_ADDR_MULTICAST(&v6->sin6_addr);
    } else
        return;

    unsigned rate = 100000; /* kb/s, without a measurement */
    strcpy(evidence, "fallback");
    if (local)
        *video = 78000;
    else {
        /* A local port speed is an upper bound, never a receiver measurement. */
        DWORD index;
        MIB_IF_ROW2 row;
        memset(&row, 0, sizeof(row));
        if (GetBestInterfaceEx((struct sockaddr *)&addr, &index) == NO_ERROR) {
            row.InterfaceIndex = index;
            if (GetIfEntry2(&row) == NO_ERROR && row.TransmitLinkSpeed >= 1000 &&
                row.TransmitLinkSpeed < 400000000000ULL && row.TransmitLinkSpeed / 1000 < rate)
                rate = row.TransmitLinkSpeed / 1000;
        }
        /* Echo is only a loss check. ICMP filtering is not a failed cast. */
        HANDLE icmp = addr.ss_family == AF_INET ? IcmpCreateFile() : INVALID_HANDLE_VALUE;
        if (icmp != INVALID_HANDLE_VALUE) {
            unsigned received = 0;
            char data[] = "vlccraft", reply[sizeof(ICMP_ECHO_REPLY) + sizeof(data) + 8];
            for (int i = 0; i < 3; i++)
                if (IcmpSendEcho(icmp, v4->sin_addr.s_addr, data, sizeof(data), NULL,
                                 reply, sizeof(reply), 150) > 0 &&
                    ((ICMP_ECHO_REPLY *)reply)->Status == IP_SUCCESS)
                    received++;
            IcmpCloseHandle(icmp);
            loss = received == 1 || received == 2;
        }
        if (loss) {
            rate /= 2;
            strcpy(evidence, "fallback-loss");
        }
        const bool streamer = model && strcasestr(model, "google tv streamer");
        const unsigned ceiling = streamer ? 500000 : 200000;
        /* Reserve 20% and 2 Mb/s for stereo, control traffic and bursts. */
        unsigned budget = rate * 8 / 10 > 2000 ? rate * 8 / 10 - 2000 : 0;
        *video = __MIN(ceiling, budget);
        *audio = rate >= 1000 ? 320 : rate >= 512 ? 192 : 128;
    }

    unsigned hevc = 0;
    const char *vendor = NULL;
    if (model && cast_model_has(model, "S90D")) {
        /* Verified over AirPlay with a real 4K Main 10 stream. */
        vendor = "Samsung";
        hevc = 80;
        *main10 = true;
    } else if (model && strcasestr(model, "google tv streamer")) {
        vendor = "Google";
        *main10 = true;
    } else if (model && strcasestr(model, "TX-RZ70"))
        vendor = "Onkyo";
    *uhd = hevc ? __MIN(*video, hevc * 800) : *video;
    if (vendor && !strcmp(vendor, "Google"))
        *uhd = __MIN(*uhd, 64000); /* Trial budget, not an advertised limit. */
    *decoder = hevc;
    *port = 0;
    if (vendor)
        strcpy(evidence, vendor);
}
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
#elif defined(_WIN32)
    if (host)
        cast_preflight_win32(host, model ? model : "", &video, &audio, &uhd, &port,
                             &decoder, &main10, evidence);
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
