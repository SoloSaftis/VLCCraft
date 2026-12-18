// SPDX-License-Identifier: LGPL-2.1-or-later
// Headless companion for test-cast-playback.py. Uses its generated 640x360 fixture.
#include <vlc/vlc.h>
#include <stdio.h>
#include <unistd.h>

// Synthetic renderers use the core constructor, as in extras/airplay2/test-switch.sh.
extern libvlc_renderer_item_t *vlc_renderer_item_new(const char *, const char *,
    const char *, const char *, const char *, const char *, int);

static void *lock_frame(void *opaque, void **planes)
{
    (void) opaque;
    static _Alignas(32) unsigned char frame[640 * 360 * 4];
    *planes = frame;
    return NULL;
}

static void display(void *opaque, void *picture)
{
    (void) opaque;
    (void) picture;
}

static void sample(libvlc_media_player_t *player, const char *phase, int count)
{
    for (int i = 0; i < count; i++) {
        usleep(250000);
        printf("%s %.4f\n", phase, libvlc_media_player_get_time(player) / 1e6);
    }
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    const char *args[] = { "--aout=dummy", "--vout=dummy", "--no-media-library",
        "--no-sout-all", "-vv", "--gnutls-dir-trust=ca", "--ignore-config" };
    libvlc_instance_t *vlc = libvlc_new(sizeof(args) / sizeof(args[0]), args);
    if (!vlc)
        return 3;
    libvlc_media_player_t *player = libvlc_media_player_new(vlc, NULL, NULL);
    libvlc_media_t *media = libvlc_media_new_path(argv[1]);
    libvlc_renderer_item_t *cast = vlc_renderer_item_new("chromecast", "Loopback",
        "chromecast://127.0.0.1:8443", "http-port=8810", "cc_demux", NULL, 3);
    if (!player || !media || !cast)
        return 4;

    // Never open a real window when the session returns to local playback.
    libvlc_video_set_callbacks(player, lock_frame, NULL, display, NULL);
    libvlc_video_set_format(player, "RV32", 640, 360, 640 * 4);
    libvlc_media_player_set_media(player, media);
    libvlc_media_player_set_renderer(player, cast);
    if (libvlc_media_player_play(player))
        return 5;

    sample(player, "start", 31);
    libvlc_media_player_set_pause(player, 1);
    sample(player, "pause", 8);
    libvlc_media_player_set_pause(player, 0);
    sample(player, "resume", 7);
    if (libvlc_media_player_set_time(player, 14500000, true))
        return 6;
    sample(player, "forward", 10);
    if (libvlc_media_player_set_time(player, 2500000, true))
        return 7;
    sample(player, "back", 9);
    if (libvlc_media_player_set_abloop_time(player, 2000000, 5500000))
        return 8;
    sample(player, "loop", 36);
    if (libvlc_media_player_reset_abloop(player))
        return 9;
    sample(player, "clear", 17);
    libvlc_media_player_set_renderer(player, NULL);
    sample(player, "local", 9);

    libvlc_media_player_stop_async(player);
    libvlc_media_player_release(player);
    libvlc_media_release(media);
    libvlc_renderer_item_release(cast);
    libvlc_release(vlc);
    return 0;
}
