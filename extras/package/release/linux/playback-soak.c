// SPDX-License-Identifier: GPL-2.0-or-later
// Usage: stress seconds /absolute/path/to/fixture [...]
// Set VLCCRAFT_SOAK_SEED to a nonzero 32-bit integer for mixed controls.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
#include <vlc/vlc.h>
static double now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}
static int wait_state(libvlc_media_player_t *mp, libvlc_state_t wanted)
{
    for (int i = 0; i < 150; i++)
    {
        if (libvlc_media_player_get_state(mp) == wanted)
            return 1;
        usleep(40000);
    }
    return 0;
}
/* Reproduce each sequence from the seed printed before the first command.
 * Do not depend on the implementation of libc rand() or on timing. */
static uint32_t next_command(uint32_t *seed)
{
    *seed ^= *seed << 13;
    *seed ^= *seed >> 17;
    *seed ^= *seed << 5;
    return *seed;
}

static int exercise_controls(libvlc_media_player_t *mp, uint32_t *seed)
{
    bool paused = false;
    for (int i = 0; i < 10; i++)
    {
        uint32_t command = next_command(seed);
        switch (command % 5)
        {
            case 0:
                paused = !paused;
                libvlc_media_player_set_pause(mp, paused);
                if (!wait_state(mp, paused ? libvlc_Paused : libvlc_Playing))
                    return 0;
                break;
            case 1:
                if (libvlc_media_player_set_time(mp, 100000 + command % 1500000, false))
                    return 0;
                break;
            case 2:
                // Rapid scrubbing in both directions before the decoder catches up.
                for (int n = 0; n < 3; ++n)
                    if (libvlc_media_player_set_position(mp,
                            (next_command(seed) % 45 + 1) / 100.0, false))
                        return 0;
                break;
            case 3:
                if (libvlc_media_player_set_rate(mp, (command & 1) ? 1.25f : 0.75f))
                    return 0;
                break;
            case 4:
                if (libvlc_media_player_set_abloop_time(mp, 250000, 1500000))
                    return 0;
                usleep(40000);
                libvlc_media_player_reset_abloop(mp);
                break;
        }
        usleep(20000 + command % 40000);
    }
    if (libvlc_media_player_set_rate(mp, 1.f))
        return 0;
    if (paused)
        libvlc_media_player_set_pause(mp, 0);
    if (!wait_state(mp, libvlc_Playing) || libvlc_media_player_set_time(mp, 400000, false))
        return 0;
    // The clock must advance again after all commands, with no loop remaining.
    usleep(550000);
    const libvlc_time_t first = libvlc_media_player_get_time(mp);
    usleep(1750000);
    const libvlc_time_t last = libvlc_media_player_get_time(mp);
    return first >= 0 && last > 1700000 && last > first + 500000 &&
           libvlc_media_player_get_state(mp) == libvlc_Playing;
}

int main(int argc, char **argv)
{
    if (argc < 3 || atoi(argv[1]) < 1)
        return 2;
    const char *opts[] = {"--aout=dummy", "--vout=dummy", "--no-media-library", "--stats",
                          "--ignore-config"};
    libvlc_instance_t *vlc = libvlc_new(5, opts);
    if (!vlc)
        return 2;
    libvlc_media_player_t *mp = libvlc_media_player_new(vlc, NULL, NULL);
    if (!mp)
        return 2;
    double begin = now();
    int failures = 0, n = 0;
    const char *input = getenv("VLCCRAFT_SOAK_SEED");
    uint32_t seed = 0;
    if (input)
    {
        char *end;
        unsigned long value = strtoul(input, &end, 10);
        if (*end || value == 0 || value > UINT32_MAX)
            return 2;
        seed = (uint32_t)value;
    }
    do
    {
        const char *path = argv[2 + n % (argc - 2)];
        libvlc_media_t *m = libvlc_media_new_path(path);
        if (!m)
            return 2;
        libvlc_media_player_set_media(mp, m);
        int ok = !libvlc_media_player_play(mp) && wait_state(mp, libvlc_Playing);
        if (seed)
        {
            printf("START %d seed=%u %s\n", n + 1, seed, strrchr(path, '/') ? strrchr(path, '/') + 1 : path);
            fflush(stdout);
            usleep(350000);
            ok = ok && exercise_controls(mp, &seed);
            libvlc_media_player_stop_async(mp);
            ok &= wait_state(mp, libvlc_Stopped);
            libvlc_media_release(m);
            printf("%.2f %d %s\n", now() - begin, ++n, ok ? "PASS" : "FAIL");
            fflush(stdout);
            if (!ok)
            {
                failures++;
                break;
            }
            continue;
        }
        usleep(900000);
        long first = libvlc_media_player_get_time(mp);
        libvlc_media_player_set_pause(mp, 1);
        ok &= wait_state(mp, libvlc_Paused);
        usleep(150000);
        long paused = libvlc_media_player_get_time(mp);
        usleep(300000);
        ok &= labs(libvlc_media_player_get_time(mp) - paused) < 100000;
        libvlc_media_player_set_pause(mp, 0);
        ok &= wait_state(mp, libvlc_Playing);
        ok &= !libvlc_media_player_set_position(mp, 0.57, false);
        usleep(850000);
        long forward = libvlc_media_player_get_time(mp);
        ok &= forward > first + 1000000;
        ok &= !libvlc_media_player_set_time(mp, 400000, false);
        usleep(650000);
        long back = libvlc_media_player_get_time(mp);
        ok &= back >= 0 && back < forward;
        int returns = 0;
        if (strstr(path, "avc.mp4"))
        {
            ok &= !libvlc_media_player_set_abloop_time(mp, 500000, 1900000);
            long prev = back;
            for (int i = 0; i < 100 && returns < 2; i++)
            {
                usleep(50000);
                long t = libvlc_media_player_get_time(mp);
                if (t >= 0 && t + 500000 < prev)
                    returns++;
                prev = t;
            }
            libvlc_media_player_reset_abloop(mp);
            ok &= returns == 2;
        }
        usleep(1900000);
        long end = libvlc_media_player_get_time(mp);
        libvlc_media_stats_t st = {0};
        int stats = libvlc_media_get_stats(m, &st);
        ok &= end > 2000000 && stats && st.i_decoded_audio > 0 &&
              (strstr(path, ".flac") || st.i_decoded_video > 0);
        libvlc_media_player_stop_async(mp);
        ok &= wait_state(mp, libvlc_Stopped);
        libvlc_media_release(m);
        struct rusage usage;
        getrusage(RUSAGE_SELF, &usage);
        printf("%.2f %d %s %s %ld %ld %ld %ld %d %lu %lu %ld\n", now() - begin, ++n,
               ok ? "PASS" : "FAIL", strrchr(path, '/') ? strrchr(path, '/') + 1 : path, first,
               forward, back, end, returns, st.i_decoded_video, st.i_decoded_audio,
               usage.ru_maxrss);
        fflush(stdout);
        failures += !ok;
        if (failures >= 10)
            break;
    } while (now() - begin < atoi(argv[1]));
    libvlc_media_player_release(mp);
    libvlc_release(vlc);
    return failures != 0;
}
