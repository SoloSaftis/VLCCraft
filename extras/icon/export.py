"""Write every icon file the tree needs from the two drawings engrave.py makes.

usage: python3 -I export.py <detailed-1024.png> <bold-1024.png> <source tree | outdir> [--preview file.png]

With a source tree (a folder that has share/icons) the files go to their
places in it. Otherwise they all go into <outdir>. Only Pillow is used.
The detailed drawing is used from 128 pixels up, the bold one below that.
"""
import base64
import io
import os
import sys

from PIL import Image

ORANGE = (0xFF, 0x88, 0x00)
big = Image.open(sys.argv[1]).convert('RGBA')
small = Image.open(sys.argv[2]).convert('RGBA')
root = sys.argv[3]
in_tree = os.path.isdir(os.path.join(root, 'share', 'icons'))


def place(tree_path, flat_name):
    path = os.path.join(root, tree_path) if in_tree else os.path.join(root, flat_name)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    return path


def at(size):
    """The drawing at one size, with an edge that every renderer draws right.

    Qt 6.12 hands the window icon to a Wayland compositor as if its colours
    were already multiplied by the alpha. A pixel of the orange square that is
    not fully opaque then has more red than alpha, and KWin on an HDR screen
    draws it bright green: green dots around the rounded corners.

    So the square is fully opaque inside, and the few pixels of its rounded
    edge carry colours that are multiplied by their alpha. Read the wrong way
    they are exactly right; read the normal way the edge is a shade darker.
    Faint leftovers of the scaling are removed.
    """
    source = big if size >= 128 else small
    image = source.convert('RGBa').resize((size, size), Image.LANCZOS)      # colours multiplied by alpha
    alpha = image.split()[3].point(lambda value: 0 if value < 40 else 255 if value >= 248 else value)
    straight = image.convert('RGBA').convert('RGB')
    edge = Image.merge('RGB', image.split()[:3])
    mask_opaque = alpha.point(lambda value: 255 if value == 255 else 0)
    mask_edge = alpha.point(lambda value: 255 if 0 < value < 255 else 0)
    result = Image.new('RGB', image.size, (0, 0, 0))
    result.paste(edge, mask=mask_edge)
    result.paste(straight, mask=mask_opaque)
    result.putalpha(alpha)
    return result


def svg(image, path):
    buf = io.BytesIO()
    image.save(buf, 'PNG', optimize=True)
    with open(path, 'w') as f:
        f.write('<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" '
                'width="512" height="512" viewBox="0 0 512 512">'
                '<image width="512" height="512" xlink:href="data:image/png;base64,'
                + base64.b64encode(buf.getvalue()).decode() + '"/></svg>\n')


def xpm(image, name, path):
    """A small XPM writer: transparent pixels become None, the rest at most 60 colours."""
    chars = 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789'
    w, h = image.size
    alpha = image.getchannel('A')
    pal = image.convert('RGB').quantize(60)
    colours = pal.getpalette()
    used = sorted(set(pal.tobytes()))
    key = {c: chars[i] for i, c in enumerate(used)}
    rows = []
    for y in range(h):
        rows.append(''.join(' ' if alpha.getpixel((x, y)) < 128 else key[pal.getpixel((x, y))] for x in range(w)))
    with open(path, 'w') as f:
        f.write('/* XPM */\nstatic const char *const %s[] = {\n' % name)
        f.write('"%d %d %d 1 ",\n' % (w, h, len(used) + 1))
        f.write('"  c None",\n')
        for c in used:
            f.write('"%s c #%02X%02X%02X",\n' % (key[c], *colours[c * 3:c * 3 + 3]))
        f.write(',\n'.join('"%s"' % r for r in rows))
        f.write('\n};\n')


# PNG, as installed under share/icons/hicolor and built into the Qt interface
for s in (16, 32, 48, 128, 256):
    at(s).save(place(f'share/icons/{s}x{s}/vlccraft.png', f'vlccraft-{s}.png'), optimize=True)

# the same icon where the tree keeps it under other names
at(512).save(place('share/vlc512x512.png', 'vlc512x512.png'), optimize=True)                    # packaging
at(512).save(place('share/upnp_server/vlc512x512.png', 'upnp-vlc512x512.png'), optimize=True)   # UPnP server
at(32).save(place('share/upnp_server/vlc.png', 'upnp-vlc.png'), optimize=True)
at(128).save(place('share/lua/http/images/vlc-48.png', 'http-vlc-48.png'), optimize=True)       # web interface
at(16).save(place('share/lua/http/images/vlc16x16.png', 'http-vlc16x16.png'), optimize=True)
web_sizes = (16, 32, 48, 64, 128)
at(128).save(place('share/lua/http/favicon.ico', 'http-favicon.ico'), format='ICO',
             sizes=[(s, s) for s in web_sizes], append_images=[at(s) for s in web_sizes[:-1]])

# SVG: a picture inside an SVG, because the drawing is not made of paths
svg(big, place('share/icons/vlccraft.svg', 'vlccraft.svg'))
svg(small.resize((256, 256), Image.LANCZOS), place('share/icons/vlccraft-small.svg', 'vlccraft-small.svg'))
svg(big.resize((512, 512), Image.LANCZOS), place('modules/gui/qt/pixmaps/misc/vlccraft.svg', 'vlccraft-inapp.svg'))

# XPM, for the skins2 interface on X11
xpm(at(16), 'vlccraft_xpm', place('share/icons/16x16/vlccraft.xpm', 'vlccraft-16.xpm'))
xpm(at(32), 'vlccraft_xpm', place('share/icons/32x32/vlccraft.xpm', 'vlccraft-32.xpm'))

# Windows icon and installer picture
ico_sizes = (16, 20, 24, 32, 40, 48, 64, 96, 128, 256)
at(256).save(place('share/icons/vlccraft.ico', 'vlccraft.ico'), format='ICO',
             sizes=[(s, s) for s in ico_sizes], append_images=[at(s) for s in ico_sizes[:-1]])
banner = Image.new('RGB', (164, 314), ORANGE)
art = at(164)
banner.paste(art, (0, (314 - 164) // 2), art)
banner.save(place('extras/package/win32/NSIS/vlccraft_branding.bmp', 'vlccraft_branding.bmp'))

# macOS icon, in the two places the tree keeps it
icns = place('share/icons/vlccraft.icns', 'vlccraft.icns')
big.save(icns, format='ICNS', append_images=[at(s) for s in (512, 256, 128, 64, 32, 16)])
if in_tree:
    with open(icns, 'rb') as a, open(place('modules/gui/macosx/Resources/App-Icons/vlccraft.icns', ''), 'wb') as b:
        b.write(a.read())

if '--preview' in sys.argv:
    sheet = Image.new('RGBA', (1180, 560), (32, 34, 37, 255))
    sheet.paste(at(512), (24, 24), at(512))
    x = 570
    for s in (256, 128, 64, 48, 32, 24, 16):
        sheet.paste(at(s), (x, 24), at(s))
        x += s + 16
    light = Image.new('RGBA', (300, 230), (242, 242, 242, 255))
    for s, pos in ((128, (30, 50)), (48, (190, 60)), (32, (190, 130))):
        light.paste(at(s), pos, at(s))
    sheet.paste(light, (570, 306))
    sheet.convert('RGB').save(sys.argv[sys.argv.index('--preview') + 1])
print('icons written to', root)
