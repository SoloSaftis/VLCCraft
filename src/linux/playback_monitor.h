/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef VLC_LINUX_PLAYBACK_MONITOR_H
#define VLC_LINUX_PLAYBACK_MONITOR_H

#include <dirent.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <vlc_aout.h>
#include "../audio_output/aout_internal.h"
#include "../video_output/vout_internal.h"

/* Numeric, session-local history for extras/mcp/history.cjs. Keep word order
 * in sync. Never persist raw variable contents, media ids or device names. */
#define MONITOR_SLOTS 128
#define MONITOR_WORDS 40
#define MONITOR_BYTES ((1 + MONITOR_SLOTS * MONITOR_WORDS) * sizeof(uint64_t))

/* Sysfs queries can block in the kernel. Sample on a low-frequency timer,
 * never on a decoder, player, or render thread. Do not wake suspended GPUs. */
static bool monitorRead(int device, const char *name, char *buf, size_t size)
{
    int fd = openat(device, name, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return false;
    ssize_t n = read(fd, buf, size - 1);
    close(fd);
    if (n <= 0)
        return false;
    buf[n] = 0;
    return true;
}

static uint64_t monitorGpu(int device, unsigned card)
{
    char buf[32];
    if (!monitorRead(device, "vendor", buf, sizeof(buf)) ||
        strtoul(buf, NULL, 0) != 0x1002 ||
        (monitorRead(device, "power/runtime_status", buf, sizeof(buf)) &&
         strcmp(buf, "active\n")))
        return 0;
    /* Card + 1, busy percentage + 1, used and total VRAM in 64 KiB units.
     * Missing fields remain zero. Each snapshot is one atomic word. */
    uint64_t value = card + 1;
    if (monitorRead(device, "gpu_busy_percent", buf, sizeof(buf)))
    {
        uint64_t busy = strtoul(buf, NULL, 10);
        if (busy <= 100)
            value |= (busy + 1) << 8;
    }
    if (monitorRead(device, "mem_info_vram_used", buf, sizeof(buf)))
        value |= ((strtoull(buf, NULL, 10) / 65536 + 1) & 0xffffff) << 16;
    if (monitorRead(device, "mem_info_vram_total", buf, sizeof(buf)))
        value |= ((strtoull(buf, NULL, 10) / 65536 + 1) & 0xffffff) << 40;
    return value;
}

static void monitorSampleGpu(void *opaque)
{
    struct vlc_player_input *input = opaque;
    DIR *dir = opendir("/sys/class/drm");
    if (!dir)
        return;

    size_t count = 0;
    struct dirent *ent;
    while (count < ARRAY_SIZE(input->monitor_gpu) && (ent = readdir(dir)))
    {
        unsigned card;
        char suffix;
        if (sscanf(ent->d_name, "card%3u%c", &card, &suffix) != 1 || card > 254)
            continue;
        char path[32];
        snprintf(path, sizeof(path), "card%u/device", card);
        int dev = openat(dirfd(dir), path, O_DIRECTORY | O_RDONLY | O_CLOEXEC);
        if (dev < 0)
            continue;
        uint64_t sample = monitorGpu(dev, card);
        close(dev);
        if (sample)
        {
            atomic_store_explicit(&input->monitor_gpu[count], sample, memory_order_relaxed);
            count++;
        }
    }
    closedir(dir);
    while (count < ARRAY_SIZE(input->monitor_gpu))
    {
        atomic_store_explicit(&input->monitor_gpu[count], 0, memory_order_relaxed);
        count++;
    }
}

static void monitorOpen(struct vlc_player_input *input)
{
    input->monitor = NULL;
    const char *dir = getenv("XDG_RUNTIME_DIR");
    if (!dir || *dir != '/' || getenv("VLCCRAFT_NO_DIAGNOSTICS") ||
        !var_InheritBool(input->player, "single-instance-default"))
        return;

    int root = open(dir, O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC | O_RDONLY);
    if (root < 0)
        return;
    struct stat st;
    int fd = -1;
    if (!fstat(root, &st) && st.st_uid == geteuid() && !(st.st_mode & 077))
        fd = openat(root, "VLCCraft-playback-v2.bin", O_CREAT | O_CLOEXEC |
                    O_RDWR | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY, 0600);
    close(root);
    if (fd < 0)
        return;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != geteuid() ||
        (st.st_mode & 077) || st.st_nlink != 1 ||
        (st.st_size != MONITOR_BYTES &&
         (st.st_size != 0 || posix_fallocate(fd, 0, MONITOR_BYTES))))
        goto fail;

    uint64_t *ring = mmap(NULL, MONITOR_BYTES, PROT_READ | PROT_WRITE,
                          MAP_SHARED, fd, 0);
    if (ring == MAP_FAILED)
        goto fail;
    /* Reserve one byte in the chosen slot for this open file description.
     * Concurrent players never displace a live writer, even on wraparound.
     * Exit/crash releases the lock. No locks on the statistics path. */
    for (unsigned i = 0; i < MONITOR_SLOTS; ++i)
    {
        uint64_t id = __atomic_add_fetch(ring, 1, __ATOMIC_RELAXED);
        struct flock lock = {
            .l_type = F_WRLCK, .l_whence = SEEK_SET,
            .l_start = 8 + (id % MONITOR_SLOTS) * MONITOR_WORDS * 8, .l_len = 1,
        };
        if (fcntl(fd, F_OFD_SETLK, &lock) == 0)
        {
            input->monitor = ring + 1 + (id % MONITOR_SLOTS) * MONITOR_WORDS;
            input->monitor_id = id;
            input->monitor_fd = fd;
            input->monitor_timer = NULL;
            for (size_t n = 0; n < ARRAY_SIZE(input->monitor_gpu); ++n)
                atomic_init(&input->monitor_gpu[n], 0);
            return;
        }
        if (errno != EAGAIN && errno != EACCES)
            break;
    }
    munmap(ring, MONITOR_BYTES);
fail:
    close(fd);
}

static unsigned monitorCode(const char *value, const char *const *choices)
{
    if (value)
        for (unsigned i = 0; choices[i]; ++i)
            if (!strcmp(value, choices[i]))
                return i + 1;
    return 0;
}

/* Match UTF-8 separators literally. scanf can stop after the first size
 * when a multibyte arrow follows a whitespace directive in UTF-8 locales. */
static void monitorDimensions(uint64_t *slot, char *text, size_t count)
{
    for (size_t i = 0; i < count; ++i)
    {
        char *end;
        unsigned long value = strtoul(text, &end, 10);
        if (end == text || value > 65535)
            return;
        slot[i] = value;
        const char *delimiter = i % 2 ? " → " : "×";
        if (i + 1 == count || strncmp(end, delimiter, strlen(delimiter)))
            return;
        text = end + strlen(delimiter);
    }
}

static void monitorVideo(uint64_t *slot, vout_thread_t *vout)
{
    if (!var_Type(vout, "vlccraft-decoder-context"))
        return;
    slot[16] = 1 + var_GetInteger(vout, "vlccraft-decoder-context");
    static const char *const renderers[] = {
        "pl", "gl", "gles2", "xcb_x11", "xcb_xv", "wayland_shm", "dummy",
        "kms", "yuv", "vmem", "libplacebo", "opengl", NULL
    };
    char *renderer = var_GetString(vout, "vlccraft-renderer");
    slot[17] = monitorCode(renderer && !strcmp(renderer, "placebo")
                           ? "libplacebo" : renderer, renderers);
    free(renderer);

    vlc_tick_t drift = VLC_TICK_INVALID, interval = VLC_TICK_INVALID;
    vout_GetMonitorTiming(vout, &drift, &interval);
    slot[18] = drift;
    slot[19] = interval;

    if (!var_Type(vout, "vlccraft-hdr-status"))
        return;
    char *status = var_GetString(vout, "vlccraft-hdr-status");
    if (!status)
        return;
    char *fields = status;
    char *hdr = strsep(&fields, "|");
    char *geometry = strsep(&fields, "|");
    char *intermediate = strsep(&fields, "|");
    char *profile = strsep(&fields, "|");
    static const char *const formats[] = {
        "SDR", "HDR10", "HDR10+", "HDR PQ", "Dolby Vision", "HLG", "HDR", NULL
    };
    char *surface = strstr(hdr, " → ");
    if (surface)
    {
        *surface = 0;
        surface += strlen(" → ");
    }
    slot[20] = monitorCode(*hdr ? hdr : "SDR", formats);
    slot[21] = surface ? monitorCode(surface, formats) : slot[20];
    static const char *const modes[] = {
        "standard", "starting", "active", "fallback", NULL
    };
    slot[22] = monitorCode(fields ? fields : geometry, modes);
    static const char *const profiles[] = {
        "LiveActionSR", "LiveActionSR Quality", "LiveActionSR Balanced",
        "LiveActionSR Performance", "AMD VideoSR", NULL
    };
    slot[23] = monitorCode(profile, profiles);
    memset(slot + 24, 0, 6 * sizeof(*slot));
    if (geometry)
        monitorDimensions(slot + 24, geometry, 4);
    if (intermediate)
        monitorDimensions(slot + 28, intermediate, 2);
    free(status);
}

static void monitorAudio(uint64_t *slot, audio_output_t *aout)
{
    slot[30] = atomic_load_explicit(&aout_owner(aout)->monitor_drift,
                                    memory_order_relaxed);
    if (!var_Type(aout, "vlccraft-audio-status"))
        return;
    char *status = var_GetString(aout, "vlccraft-audio-status");
    if (!status)
        return;
    static const char *const backends[] = { "PipeWire", "ALSA", NULL };
    static const char *const codecs[] = {
        "F32", "F64", "S32", "S16", "U8", "AC3", "EAC3", "DTS", "TRUEHD", "DTSHD", NULL
    };
    char *fields = status;
    slot[31] = monitorCode(strsep(&fields, "|"), backends);
    slot[32] = monitorCode(strsep(&fields, "|"), codecs);
    slot[33] = slot[34] = 0;
    unsigned channels, rate;
    if (fields && sscanf(fields, "%3u|%7u", &channels, &rate) == 2)
    {
        slot[33] = channels;
        slot[34] = rate;
    }
    free(status);
}

static void monitorUpdate(struct vlc_player_input *input, bool closed)
{
    uint64_t *slot = input->monitor;
    if (!slot)
        return;
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts))
        return;
    uint64_t now = (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
    const struct input_stats_t *s = &input->stats;
    /* Odd marks an in-progress write, including interrupted writes. */
    uint64_t seq = __atomic_load_n(slot, __ATOMIC_RELAXED) | 1;
    __atomic_exchange_n(slot, seq, __ATOMIC_SEQ_CST);
    if (slot[1] != input->monitor_id)
    {
        memset(slot + 1, 0, (MONITOR_WORDS - 1) * sizeof(*slot));
        slot[3] = now;
    }
    slot[1] = input->monitor_id;
    slot[2] = getpid();
    slot[4] = now;
    slot[5] = closed ? VLC_PLAYER_STATE_STOPPED : input->state;
    slot[6] = input->error;
    slot[7] = s->i_decoded_video;
    slot[8] = s->i_displayed_pictures;
    slot[9] = s->i_late_pictures;
    slot[10] = s->i_lost_pictures;
    slot[11] = s->i_played_abuffers;
    slot[12] = s->i_lost_abuffers;
    slot[13] = s->i_demux_corrupted;
    slot[14] = s->i_demux_discontinuity;
    slot[15] = closed;
    if (!closed && (input->state == VLC_PLAYER_STATE_PLAYING ||
                    input->state == VLC_PLAYER_STATE_PAUSED))
    {
        if (input->video_track_vector.size)
        {
            vout_thread_t *vout = vlc_player_vout_Hold(input->player);
            if (vout)
            {
                monitorVideo(slot, vout);
                vout_Release(vout);
            }
        }
        if (input->audio_track_vector.size)
        {
            audio_output_t *aout = vlc_player_aout_Hold(input->player);
            if (aout)
            {
                monitorAudio(slot, aout);
                aout_Release(aout);
            }
        }
        slot[35] = input->cat_delays[AUDIO_ES];
        slot[36] = input->cache >= 0 && input->cache <= 1 ? input->cache * 1000 : 0;
        slot[37] = input->time;
    }
    for (size_t i = 0; i < ARRAY_SIZE(input->monitor_gpu); ++i)
        slot[38 + i] = atomic_load_explicit(&input->monitor_gpu[i], memory_order_relaxed);
    __atomic_store_n(slot, seq + 1, __ATOMIC_RELEASE);
    if (!closed && input->state == VLC_PLAYER_STATE_PLAYING &&
        input->video_track_vector.size && !input->monitor_timer)
    {
        vlc_timer_t timer;
        if (vlc_timer_create(&timer, monitorSampleGpu, input) == 0)
        {
            input->monitor_timer = timer;
            vlc_timer_schedule_asap(timer, VLC_TICK_FROM_SEC(1));
        }
    }
    else if (input->monitor_timer && (closed || input->state != VLC_PLAYER_STATE_PLAYING))
    {
        vlc_timer_destroy(input->monitor_timer);
        input->monitor_timer = NULL;
    }
}

static void monitorClose(struct vlc_player_input *input)
{
    if (!input->monitor)
        return;
    monitorUpdate(input, true);
    uint64_t *ring = input->monitor - 1 - (input->monitor_id % MONITOR_SLOTS) * MONITOR_WORDS;
    munmap(ring, MONITOR_BYTES);
    close(input->monitor_fd);
}
#endif
