#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Test Google Cast repeat, buffering, seek, pause and A–B loops in a Linux loopback namespace with a synthetic receiver.

Run python3 extras/package/test-cast-playback.py /path/to/installed/prefix
as an ordinary user. Requires unshare with user namespaces, ip, OpenSSL,
ffmpeg with libx264, ffprobe, cc and installed libVLC development files. No LAN, display, physical media or TV.
The high10 and hevc cases additionally require 10-bit libx264 and libx265.
"""
import argparse
import http.client
import io
import json
import os
from pathlib import Path
import socket
import ssl
import struct
import subprocess
import sys
import tempfile
import time
from urllib.parse import urlsplit


# Only the wire types used by modules/stream_out/chromecast/cast_channel.proto.
def varint(value):
    if value < 128:
        return bytes([value])
    return bytes([(value & 127) | 128]) + varint(value >> 7)


def number(stream):
    value = 0
    for shift in range(0, 70, 7):
        byte = stream.read(1)[0]
        value |= (byte & 127) << shift
        if byte < 128:
            return value
    raise ValueError("Invalid varint")


def unpack(payload):
    fields = {}
    stream = io.BytesIO(payload)
    while stream.tell() < len(payload):
        tag = number(stream)
        if tag % 8 == 0:
            value = number(stream)
        elif tag % 8 == 2:
            value = stream.read(number(stream))
        else:
            raise ValueError("Unexpected CastMessage wire type")
        fields[tag >> 3] = value
    return fields


def pack(fields):
    payload = bytearray()
    for field, value in fields.items():
        if isinstance(value, int):
            payload.extend(varint(field << 3) + varint(value))
        else:
            payload.extend(varint((field << 3) | 2) + varint(len(value)) + value)
    return bytes(payload)


def answer(peer, message, body):
    binary = isinstance(body, bytes)
    payload = pack({1: 0, 2: message[3], 3: message[2], 4: message[4],
                    5: int(binary), 7 if binary else 6: body if binary else json.dumps(body).encode()})
    peer.sendall(struct.pack(">I", len(payload)) + payload)


def fetch(url):
    location = urlsplit(url)
    if location.hostname != "127.0.0.1" or location.port != 8810:
        raise ValueError("Expected local sender")
    connection = http.client.HTTPConnection("127.0.0.1", 8810, timeout=5)
    try:
        connection.request("GET", location.path)
        response = connection.getresponse()
        if response.status != 200:
            raise RuntimeError(f"HTTP status {response.status}")
        data = response.read()
    finally:
        connection.close()
    return data


def check_video(data, expected):
    result = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v:0",
                             "-count_frames", "-show_entries", "stream=nb_read_frames",
                             "-of", "csv=p=0", "pipe:0"],
                            input=data, stdout=subprocess.PIPE, check=True, timeout=10)
    frames = int(result.stdout)
    if frames != expected:
        raise RuntimeError(f"Expected {expected} decoded frames, got {frames}")
    return len(data)


def check_conversion(data, case):
    result = subprocess.run(["ffprobe", "-v", "error", "-count_frames", "-show_entries",
                             "stream=codec_type,codec_name,nb_read_frames,start_time", "-of", "json", "pipe:0"],
                            input=data, stdout=subprocess.PIPE, check=True, timeout=10)
    streams = {s["codec_type"]: s for s in json.loads(result.stdout)["streams"]}
    video = streams["video"]
    audio = streams["audio"]
    expected = "hevc" if case == "hevc" else "h264"
    # Allow startup until the second keyframe and a few delayed frames at EOF.
    if (video["codec_name"] != expected or int(video["nb_read_frames"]) < 80
            or int(audio["nb_read_frames"]) < 140
            or abs(float(audio["start_time"]) - float(video["start_time"])) > 0.1):
        raise RuntimeError(f"Incomplete {case} conversion: {streams}")
    print(f"{case}: {video['nb_read_frames']} {expected} and "
          f"{audio['nb_read_frames']} {audio['codec_name']} frames", flush=True)


class Receiver:
    """Only a test double for the playback commands the player actually uses."""

    def __init__(self, peer, case):
        self.peer = peer
        self.case = case
        self.repeat = case != "controls"
        self.session = 0
        self.origin = time.monotonic()
        self.paused = None
        self.buffered = False
        self.events = set()

    def media_status(self, message, state, current, request_id=0):
        self.events.add(state)
        status = {"mediaSessionId": self.session, "playerState": state, "currentTime": current}
        if state == "IDLE":
            status["idleReason"] = "FINISHED"
        answer(self.peer, message, {"type": "MEDIA_STATUS", "requestId": request_id, "status": [status]})

    def handle(self, message):
        if 7 in message:
            # A synthetic DeviceAuthMessage for this private test connection.
            answer(self.peer, message, pack({2: pack({1: b"", 2: b""})}))
            return
        request = json.loads(message[6])
        kind = request["type"]
        request_id = request.get("requestId", 0)
        if kind == "PING":
            answer(self.peer, message, {"type": "PONG"})
        elif kind == "GET_STATUS" and message[4].endswith(b"receiver"):
            app = {"appId": "CC1AD845", "transportId": "test", "sessionId": "1"}
            answer(self.peer, message, {"type": "RECEIVER_STATUS", "requestId": request_id,
                                       "status": {"applications": [app]}})
        elif kind == "LOAD":
            self.session += 1
            self.media_status(message, "BUFFERING", 0, request_id)
            data = fetch(request["media"]["contentId"])
            if self.case in ("high10", "hevc"):
                check_conversion(data, self.case)
            elif self.repeat:
                expected = 48 if self.case == "queue" and self.session == 2 else 72
                size = check_video(data, expected)
                print(f"{self.case} load {self.session}: {size} bytes, {expected} decoded frames", flush=True)
            else:
                Path(f"sample-{self.session}.mkv").write_bytes(data)
            self.origin = time.monotonic()
            self.paused = None
            self.media_status(message, "PLAYING", 0.1)
        elif kind == "STOP":
            self.media_status(message, "IDLE", 0, request_id)
        elif kind == "PAUSE":
            self.paused = time.monotonic() - self.origin
            self.media_status(message, "PAUSED", self.paused, request_id)
        elif kind == "PLAY":
            self.origin = time.monotonic() - self.paused
            self.media_status(message, "PLAYING", self.paused, request_id)
            self.paused = None
        elif kind == "GET_STATUS" and message[4].endswith(b"media"):
            if self.paused is not None:
                self.media_status(message, "PAUSED", self.paused, request_id)
                return
            self.media_status(message, "PLAYING", time.monotonic() - self.origin, request_id)
            if self.repeat:
                self.media_status(message, "IDLE", 3)
            elif not self.buffered:
                # Stall once. The timeline must hold until PLAYING arrives.
                time.sleep(1)
                at = time.monotonic() - self.origin
                self.media_status(message, "BUFFERING", at)
                time.sleep(2)
                self.origin += 2
                self.media_status(message, "PLAYING", at)
                self.buffered = True

    def serve(self):
        stream = self.peer.makefile("rb")
        deadline = time.monotonic() + 50
        while time.monotonic() < deadline:
            try:
                header = stream.read(4)
            except (BrokenPipeError, ConnectionResetError):
                # Switching back to the PC tears down the TLS connection.
                # The player must still finish and pass the local clock test.
                if self.repeat or self.session < 5:
                    raise
                break
            if not header:
                break
            length, = struct.unpack(">I", header)
            message = unpack(stream.read(length))
            self.handle(message)
            if self.repeat and self.session == (1 if self.case in ("high10", "hevc") else 3):
                return
        if self.repeat or not self.buffered or "PAUSED" not in self.events:
            raise RuntimeError(f"Incomplete session: {self.session} loads, events {self.events}")


def check_clock(samples):
    times = {}
    for row in samples.decode().splitlines():
        op, value = row.split()
        times.setdefault(op, []).append(float(value))
    start = times["start"]
    if any(a - b > 0.6 for a, b in zip(start, start[1:])):
        raise RuntimeError(f"Clock jumped backward across buffering: {start}")
    if not any(max(start[i:i+5]) - min(start[i:i+5]) < 0.2 for i in range(4, 17)):
        raise RuntimeError(f"Clock failed to hold during buffering: {start}")
    for phase in ("start", "resume", "local"):
        if times[phase][-1] - times[phase][0] < 0.8:
            raise RuntimeError(f"No progress during {phase}: {times[phase]}")
    paused = times["pause"][3:]
    if max(paused) - min(paused) > 0.3:
        raise RuntimeError(f"Clock moved while paused: {paused}")
    if not 14 <= times["forward"][-1] <= 19 or not 2 <= times["back"][-1] <= 6:
        raise RuntimeError(f"Seek failed: {times['forward']}, {times['back']}")
    loop = times["loop"]
    wraps = sum(a - b > 1 for a, b in zip(loop, loop[1:]))
    if wraps < 2 or times["clear"][-1] <= 5.5:
        raise RuntimeError(f"Loop or clear failed: {loop}, {times['clear']}")
    verified = 0
    for sample in Path(".").glob("sample-*.mkv"):
        # A provisional audio-only request can arrive before video is attached.
        if sample.stat().st_size < 1000000:
            continue
        subprocess.run(["ffmpeg", "-loglevel", "error", "-xerror", "-nostdin", "-threads", "2",
                        "-i", sample, "-map", "0:v:0", "-map", "0:a:0", "-t", "0.5",
                        "-f", "null", "-"], check=True, timeout=10)
        verified += 1
    if verified < 5:
        raise RuntimeError(f"Only {verified} audio/video loads verified")
    print(f"Buffer, pause/resume, seek, {wraps} loops, clear and local return passed, "
          f"{verified} received audio/video payloads decoded")


def test(prefix, case):
    repeat = case != "controls"
    if {name for _, name in socket.if_nameindex()} != {"lo"}:
        raise RuntimeError("Test requires a loopback-only network namespace")
    os.symlink(prefix / "lib/vlc/plugins", "plugins")
    for key in ("DISPLAY", "WAYLAND_DISPLAY", "DBUS_SESSION_BUS_ADDRESS"):
        os.environ.pop(key, None)
    os.environ.update(VLC_LIB_PATH=os.getcwd(), LD_LIBRARY_PATH=f"{prefix}/lib:{prefix}/lib/vlc",
                      XDG_CONFIG_HOME=f"{os.getcwd()}/config", XDG_CACHE_HOME=f"{os.getcwd()}/cache",
                      XDG_DATA_HOME=f"{os.getcwd()}/data")
    Path("cast-preflight").write_text('#!/bin/sh\necho "8000 320 test 6400 0 0 0"\n')
    Path("cast-preflight").chmod(0o700)
    Path("ca").mkdir()
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1",
                    "-subj", "/CN=127.0.0.1", "-addext", "subjectAltName=IP:127.0.0.1",
                    "-keyout", "key", "-out", "ca/test.pem"], stderr=subprocess.PIPE, check=True)
    subprocess.run(["ffmpeg", "-nostdin", "-loglevel", "error", "-f", "lavfi", "-i",
                    "testsrc2=size=640x360:rate=24", "-t", "3", "-c:v", "libx264", "-threads", "2",
                    "-preset", "ultrafast", "-g", "12", "clip.mp4"], check=True)
    if not repeat:
        subprocess.run(["ffmpeg", "-nostdin", "-loglevel", "error", "-stream_loop", "9",
                        "-i", "clip.mp4", "-f", "lavfi", "-i", "sine=frequency=300:sample_rate=48000",
                        "-t", "30", "-c:v", "copy", "-c:a", "aac", "long.mp4"], check=True)
        subprocess.run(["cc", "-I", prefix / "include", Path(__file__).with_name("cast-playback.c"),
                        "-L", prefix / "lib", "-lvlc", "-lvlccore", "-o", "controls"], check=True)
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain("ca/test.pem", "key")
    with socket.socket() as server, open("player.log", "wb") as log:
        server.bind(("127.0.0.1", 8443))
        server.listen()
        server.settimeout(10)
        command = [prefix / "bin/vlccraft", "--ignore-config", f"--gnutls-dir-trust={os.getcwd()}/ca",
                   "-I", "rc", "--rc-fake-tty", "-vv", "--no-one-instance", "--no-media-library",
                   "--repeat", "--sout-keep", "--demux-filter=cc_demux",
                   "--sout=#chromecast{ip=127.0.0.1,port=8443,http-port=8810}", Path("clip.mp4").resolve()]
        if case in ("high10", "hevc"):
            # High10 forces a video conversion after the initial audio-only
            # encoder drains. Open-GOP HEVC exercises reordered Matroska PTS.
            codec = (["-c:v", "libx264", "-c:a", "ac3"] if case == "high10" else
                     ["-c:v", "libx265", "-x265-params", "pools=2:log-level=error:open-gop=1",
                      "-c:a", "eac3"])
            subprocess.run(["ffmpeg", "-nostdin", "-loglevel", "error", "-f", "lavfi", "-i",
                            "testsrc2=size=640x360:rate=24", "-f", "lavfi", "-i",
                            "sine=frequency=300:sample_rate=48000", "-t", "4", "-threads", "2",
                            "-g", "12", *codec, "-pix_fmt", "yuv420p10le", "-preset", "ultrafast",
                            "conversion.mkv"], check=True)
            command[-1:] = ["--no-hw-dec", "--sout-renderer-show-perf-warning=0",
                            Path("conversion.mkv").resolve()]
        if case == "queue":
            # Distinct frame counts prove the queue wrapped to the first item.
            subprocess.run(["ffmpeg", "-nostdin", "-loglevel", "error", "-i", "clip.mp4",
                            "-frames:v", "48", "-c:v", "copy", "second.mp4"], check=True)
            command[command.index("--repeat")] = "--loop"
            command.append(Path("second.mp4").resolve())
        if not repeat:
            command = ["./controls", Path("long.mp4").resolve()]
        player = subprocess.Popen(command, stdin=subprocess.PIPE,
                                  stdout=log if repeat else subprocess.PIPE, stderr=log)
        try:
            client, _ = server.accept()
            client.settimeout(6)
            with context.wrap_socket(client, server_side=True) as peer:
                Receiver(peer, case).serve()
                samples, _ = player.communicate(b"quit\n" if repeat else None, timeout=10)
                if player.returncode:
                    raise RuntimeError(f"VLCCraft exited {player.returncode}")
                if b"could not write frame" in Path("player.log").read_bytes():
                    raise RuntimeError("Cast mux rejected a frame")
                if not repeat:
                    check_clock(samples)
        except BaseException:
            if player.poll() is None:
                player.kill()
                player.wait()
            print(Path("player.log").read_text(errors="replace")[-1500:], file=sys.stderr)
            raise


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("prefix", type=Path)
    parser.add_argument("--case", choices=("all", "repeat", "queue", "controls", "high10", "hevc"), default="all")
    parser.add_argument("--isolated", action="store_true", help=argparse.SUPPRESS)
    args = parser.parse_args()
    if args.isolated:
        test(args.prefix.resolve(), args.case)
    else:
        cases = ("repeat", "queue", "controls", "high10", "hevc") if args.case == "all" else (args.case,)
        for case in cases:
            with tempfile.TemporaryDirectory() as folder:
                subprocess.run(["unshare", "-Urn", "sh", "-ec",
                                'ip link set lo up; exec unshare -U --map-user=1000 --map-group=1000 "$@"',
                                "test", sys.executable, Path(__file__).resolve(), args.prefix.resolve(),
                                "--case", case, "--isolated"], check=True, cwd=folder, timeout=90)
