#!/bin/bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# Exercise the installed renderer lifecycle without a disc or a network peer.
set -euo pipefail
prefix=$(realpath "${1:?Pass the installed prefix}")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export VLC_LIB_PATH="$work" LD_LIBRARY_PATH="$prefix/lib:$prefix/lib/vlc"
export XDG_CONFIG_HOME="$work/config" XDG_CACHE_HOME="$work/cache" XDG_DATA_HOME="$work/data"
cd "$work"
ln -s "$prefix/lib/vlc/plugins" plugins
printf '#!/bin/sh\necho "8000 320 test 6400 0 0 0"\n' >cast-preflight
cat >vlccraft-airplay-video <<'SENDER'
#!/bin/sh
case "$1" in 127.0.0.1|127.0.0.2) ;; *) exit 5;; esac
echo "start $1" >>events
touch "started$1"
python3 -c 'import os,time
while os.read(0,32768): time.sleep(0.018)'
echo "end $1" >>events
SENDER
chmod 700 vlccraft-airplay-video cast-preflight
ffmpeg -nostdin -loglevel error -f lavfi -i testsrc2=size=640x360:rate=24 \
  -f lavfi -i sine=frequency=300:sample_rate=48000 -t 35 -c:v libx264 \
  -preset ultrafast -g 12 -threads 3 -c:a aac clip.mp4
cat >switch.c <<'C'
#include <vlc/vlc.h>
#include <unistd.h>
#include <stdio.h>
extern libvlc_renderer_item_t *vlc_renderer_item_new(const char *, const char *,
    const char *, const char *, const char *, const char *, int);

static int started(const char *path)
{
    for (int i = 0; i < 100; ++i) {
        if (!access(path, F_OK))
            return 1;
        usleep(50000);
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *opts[] = {"--aout=dummy", "--vout=dummy", "--no-media-library", "--no-sout-all"};
    libvlc_instance_t *vlc = libvlc_new(4, opts);
    if (!vlc || argc != 2) return 2;
    libvlc_media_player_t *p = libvlc_media_player_new(vlc, NULL, NULL);
    libvlc_media_t *media = libvlc_media_new_path(argv[1]);
    libvlc_renderer_item_t *a = vlc_renderer_item_new("airplay-video", "First",
        "airplayvideo://127.0.0.1:7000", NULL, NULL, NULL, 3);
    libvlc_renderer_item_t *b = vlc_renderer_item_new("airplay-video", "Second",
        "airplayvideo://127.0.0.2:7000", NULL, NULL, NULL, 3);
    if (!p || !media || !a || !b) return 3;
    libvlc_media_player_set_media(p, media);
    libvlc_media_player_set_renderer(p, a);
    libvlc_media_player_play(p);
    if (!started("started127.0.0.1")) return 4;
    libvlc_media_player_set_renderer(p, a);
    usleep(100000);
    libvlc_media_player_set_renderer(p, b);
    if (!started("started127.0.0.2")) return 5;
    usleep(150000);
    libvlc_media_player_set_renderer(p, NULL);
    usleep(400000);
    libvlc_time_t t = libvlc_media_player_get_time(p);
    usleep(550000);
    int failed = !libvlc_media_player_is_playing(p) || t < 0 ||
                 libvlc_media_player_get_time(p) <= t || access("events", F_OK);
    libvlc_media_player_stop_async(p);
    libvlc_media_player_release(p);
    libvlc_media_release(media);
    libvlc_renderer_item_release(b);
    libvlc_renderer_item_release(a);
    libvlc_release(vlc);
    return failed;
}
C
cc -I"$prefix/include" switch.c -L"$prefix/lib" -lvlc -lvlccore -o switch
timeout -k 2 20 ./switch "$PWD/clip.mp4" >log 2>&1 || { tail -30 log; exit 1; }
if grep -Ei 'hardware accelerator failed|Failed to end picture' log; then exit 1; fi
diff -u - events <<'EXPECTED'
start 127.0.0.1
end 127.0.0.1
start 127.0.0.2
end 127.0.0.2
EXPECTED
echo 'Renderer switch and local playback passed'
