#!/bin/sh
# Generate a synthetic PAL DVD for the native and redesigned Subtitle menus.
# Requires ffmpeg/ffprobe, dvdauthor/spumux, mkisofs, Python Pillow and fontconfig.
# No optical drive, user media or modifications to player settings are needed.
#
# Run this script, then launch the printed command. Both highlighted buttons
# deliberately return to the same feature. Test the following in one session:
# 1. Press Enter. White English cues should appear every two seconds.
# 2. Right-click > Subtitle > Sub Track > French. Expect yellow French by
#    the next cue, without waiting ten seconds for the disc cache to drain.
# 3. Press Backspace, Down and Enter. The highlight must move. French should
#    survive this return, despite the DVD pre-command selecting English.
# 4. While a cue is visible, pause and choose Disable. The cue should clear
#    immediately. Resume, repeat step 3 and verify subtitles remain off.
# 5. Use the redesigned picker to re-enable English, switch, then turn off.
set -eu
out="$PWD/dvdnav-subtitles.iso"
if [ -e "$out" ] || [ -L "$out" ]; then
    echo "$out already exists" >&2
    exit 1
fi
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"
export VIDEO_FORMAT=PAL

python3 - "$(fc-match -f '%{file}' 'sans:bold')" <<'PY'
import sys
from PIL import Image, ImageDraw, ImageFont

font = ImageFont.truetype(sys.argv[1], 34)
for name, color in [('menu', None), ('focus', 'orange'), ('select', 'white')]:
    im = Image.new('RGB', (720, 576), 'black' if color else '#131a26')
    draw = ImageDraw.Draw(im)
    for top, text in [(230, 'Play'), (350, 'Play again')]:
        if color:
            draw.rectangle((190, top, 531, top + 82), outline=color, width=6)
        else:
            draw.text((360, top + 41), text, font=font, fill='white', anchor='mm')
    im.quantize(colors=3).save(name + '.png')

for i, (color, label) in enumerate([('white', 'English'), ('yellow', 'Français')]):
    im = Image.new('RGB', (400, 60), 'black')
    ImageDraw.Draw(im).text((200, 30), label, font=font, fill=color, anchor='mm')
    im.quantize(colors=3).save(f's{i}.png')
    with open(f's{i}.xml', 'w') as f:
        print('<subpictures><stream>', file=f)
        for t in range(0, 58, 2):
            print(f'<spu start="00:00:{t:02}.00" end="00:00:{t+1:02}.92" '
                  f'image="s{i}.png" transparent="000000" xoffset="160" yoffset="418"/>', file=f)
        print('</stream></subpictures>', file=f)
PY

cat >menu.xml <<'XML'
<subpictures><stream><spu start="00:00:00.00" highlight="focus.png" select="select.png" transparent="000000" force="yes">
<button name="one" x0="190" y0="230" x1="531" y1="312" down="two" up="two"/>
<button name="two" x0="190" y0="350" x1="531" y1="432" down="one" up="one"/>
</spu></stream></subpictures>
XML
ffmpeg -loglevel error -loop 1 -i menu.png -f lavfi -i anullsrc=r=48000:cl=stereo -t 3 -target pal-dvd -aspect 4:3 raw.mpg
spumux menu.xml <raw.mpg >menu.mpg
ffmpeg -loglevel error -f lavfi -i color=navy:s=720x576:r=25 -f lavfi -i anullsrc=r=48000:cl=stereo -t 58 -target pal-dvd -aspect 4:3 title.mpg
spumux -s 0 s0.xml <title.mpg >pid1.mpg
spumux -s 1 s1.xml <pid1.mpg >dual.mpg
cat >dvd.xml <<'XML'
<dvdauthor dest="disc"><vmgm><menus><pgc entry="title"><pre>jump titleset 1 menu;</pre></pgc></menus></vmgm>
<titleset>
<menus><video format="pal" aspect="4:3"/><pgc entry="root"><vob file="menu.mpg" pause="inf"/><button name="one">jump title 1;</button><button name="two">jump title 1;</button></pgc></menus>
<titles><video format="pal" aspect="4:3"/><subpicture lang="en"/><subpicture lang="fr"/>
<pgc><pre>subtitle=64;</pre><vob file="dual.mpg" chapters="0,15,30,45"/><post>call menu;</post></pgc>
</titles></titleset></dvdauthor>
XML
dvdauthor -x dvd.xml
streams=$(ffprobe -v error -analyzeduration 15000000 -select_streams s -show_entries stream=codec_name -of csv=p=0 disc/VIDEO_TS/VTS_01_1.VOB)
test "$(printf '%s\n' "$streams" | grep -c '^dvd_subtitle')" = 2
mkisofs -quiet -dvd-video -V VLCCRAFT_TEST -o test.iso disc
mv test.iso "$out"
printf 'vlccraft --no-one-instance --disc-caching=10000 "dvd://%s"\n' "$out"
