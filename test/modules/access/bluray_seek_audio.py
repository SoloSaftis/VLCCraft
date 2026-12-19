"""Exercise a running player's Blu-ray title via its private --rc-unix socket.

Run with LC_ALL=C on a multi-audio episode, after navigating the Java menu.
Usage: python3 bluray_seek_audio.py SOCKET SECONDS [SECONDS ...]
The first seek tests the current automatic or manual choice. Repeat after
switching tracks to cover other languages and codecs. Playback is moved.
"""
import re
import socket
import sys
import time


def command(*lines):
    with socket.socket(socket.AF_UNIX) as client:
        client.settimeout(0.5)
        client.connect(sys.argv[1])
        client.sendall(('\n'.join(lines) + '\n').encode())
        reply = bytearray()
        try:
            while chunk := client.recv(4096):
                reply.extend(chunk)
        except socket.timeout:
            pass
    return reply.decode(errors='replace')


def selected(reply):
    tracks = re.findall(r'^\| (\d+ - .+?) \*\s*$', reply, re.M)
    if len(tracks) != 1:
        raise RuntimeError(f'Expected one selected track: {reply}')
    return tracks[0]


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    original = selected(command('atrack'))
    for seconds in map(int, sys.argv[2:]):
        command(f'seek {seconds}')
        deadline = time.monotonic() + 20
        first = None
        while time.monotonic() < deadline:
            reply = command('get_time', 'atrack')
            match = re.search(r'^(\d+)$', reply, re.M)
            if not match or not seconds - 3 <= int(match[1]) <= seconds + 20:
                continue
            current = selected(reply)
            if current != original:
                sys.exit(f'Seek to {seconds}s changed {original} to {current}')
            if first is None:
                first = int(match[1])
            elif int(match[1]) >= first + 2:
                print(f'PASS {seconds}s, retained {current}', flush=True)
                break
        else:
            sys.exit(f'Playback did not advance near {seconds}s')


if __name__ == '__main__':
    main()
