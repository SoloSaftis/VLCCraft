#!/usr/bin/env python3
"""A local stand-in for a DLNA renderer (a UPnP MediaRenderer such as a TV).

It answers the UPnP control actions a real renderer answers, then fetches the
stream the player offers, the way a TV does: a HEAD request first, then a
GET that reads as fast as the player serves. Nothing leaves this computer.

  dlna-test-renderer.py PORT OUTDIR [--kind tv|audio|minimal]

  tv       a TV listing named DLNA formats (H.264 in MPEG-TS and MP4, MPEG-2)
  audio    an audio-only receiver (MP3, AAC, LPCM)
  minimal  only what every DLNA certified device must play (MPEG-2 PS, LPCM)

OUTDIR gets stream-N.bin (each stream fetched, numbered), events.txt (what
happened, with times) and summary.json (for check-dlna-stream.sh).
"""
import argparse
import html
import http.server
import json
import re
import threading
import time
import urllib.request
from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument('port', type=int)
parser.add_argument('outdir', type=Path)
parser.add_argument('--kind', choices=('tv', 'audio', 'minimal'), default='tv')
parser.add_argument('--announce', metavar='ADDRESS',
                    help='answer SSDP searches, so players discover the renderer; '
                         'ADDRESS is this computer\'s address on the network')
args = parser.parse_args()
out = args.outdir
out.mkdir(parents=True, exist_ok=True)
start = time.monotonic()
lock = threading.Lock()
summary = {'kind': args.kind, 'actions': [], 'fetches': [], 'title': None,
           'protocol_info': None, 'stream': None}
events = open(out / 'events.txt', 'a', buffering=1)


def log(text):
    events.write(f'{time.monotonic() - start:7.2f} {text}\n')


def save():
    with lock:
        (out / 'summary.json').write_text(json.dumps(summary, indent=1))


def pn(mime, name):
    flags = 'DLNA.ORG_OP=01;DLNA.ORG_CI=0;DLNA.ORG_FLAGS=01500000000000000000000000000000'
    return f'http-get:*:{mime}:DLNA.ORG_PN={name};{flags}'


SINKS = {
    # Listed in no useful order, as real TVs do: a small-picture MP4 profile
    # first, the HD transport stream profile later.
    'tv': [pn('video/mp4', 'AVC_MP4_BL_CIF30_AAC_940'),
           pn('video/vnd.dlna.mpeg-tts', 'AVC_TS_HD_50_AC3_T'),
           pn('video/mpeg', 'AVC_TS_HD_50_AC3_ISO'),
           pn('video/mpeg', 'AVC_TS_EU_ISO'),
           pn('video/mp4', 'AVC_MP4_MP_SD'),
           pn('video/mpeg', 'AVC_TS_MP_HD_AAC_ISO'),
           pn('video/mpeg', 'MPEG_TS_SD_EU_AC3_ISO'),
           pn('video/mpeg', 'MPEG_PS_PAL'),
           pn('audio/mpeg', 'MP3'),
           pn('audio/mp4', 'AAC_ISO_320'),
           pn('audio/L16;rate=48000;channels=2', 'LPCM')],
    'audio': [pn('audio/mpeg', 'MP3'),
              pn('audio/mp4', 'AAC_ISO_320'),
              pn('audio/L16;rate=44100;channels=2', 'LPCM'),
              pn('audio/L16;rate=48000;channels=2', 'LPCM')],
    'minimal': [pn('video/mpeg', 'MPEG_PS_PAL'),
                pn('audio/L16;rate=48000;channels=2', 'LPCM')],
}
SERVICES = [('ConnectionManager', 'cm'), ('AVTransport', 'avt'), ('RenderingControl', 'rc')]
NAME = {'tv': '[TV] Test Television 55', 'audio': 'Test Receiver', 'minimal': 'Test Basic Renderer'}[args.kind]
DESCRIPTION = f"""<?xml version="1.0"?>
<root xmlns="urn:schemas-upnp-org:device-1-0">
 <specVersion><major>1</major><minor>0</minor></specVersion>
 <device>
  <deviceType>urn:schemas-upnp-org:device:MediaRenderer:1</deviceType>
  <friendlyName>{html.escape(NAME)}</friendlyName>
  <manufacturer>Local check</manufacturer>
  <modelName>DLNA test renderer</modelName>
  <UDN>uuid:00000000-0000-0000-0000-00000000000{'tam'.index(args.kind[0]) + 1}</UDN>
  <serviceList>""" + ''.join(f"""
   <service>
    <serviceType>urn:schemas-upnp-org:service:{name}:1</serviceType>
    <serviceId>urn:upnp-org:serviceId:{name}</serviceId>
    <SCPDURL>/{path}.xml</SCPDURL><controlURL>/{path}</controlURL><eventSubURL>/{path}/event</eventSubURL>
   </service>""" for name, path in SERVICES) + """
  </serviceList>
 </device>
</root>"""


def reply(action, service, body=''):
    return (f'<?xml version="1.0"?><s:Envelope xmlns:s="http://schemas.xmlsoap.org/soap/envelope/" '
            f's:encodingStyle="http://schemas.xmlsoap.org/soap/encoding/"><s:Body>'
            f'<u:{action}Response xmlns:u="{service}">{body}</u:{action}Response></s:Body></s:Envelope>')


def fetch(uri, generation):
    """Read the stream like a TV: HEAD, then GET until the player ends it."""
    record = {'generation': generation, 'file': f'stream-{generation}.bin', 'head': None, 'status': None, 'headers': {},
              'bytes': 0, 'first_byte': None, 'last_byte': None, 'error': None}
    with lock:
        summary['fetches'].append(record)
    for attempt in range(40):          # the stream may need a moment to start
        try:
            request = urllib.request.Request(uri, method='HEAD')
            with urllib.request.urlopen(request, timeout=10) as answer:
                record['head'] = answer.status
            break
        except Exception as error:     # noqa: BLE001 - report any failure
            record['head'] = f'{type(error).__name__}: {error}'
            time.sleep(0.25)
    try:
        with urllib.request.urlopen(uri, timeout=60) as stream, \
                open(out / record['file'], 'wb') as sink:
            record['status'] = stream.status
            record['headers'] = {k: v for k, v in stream.headers.items()}
            log(f'GET {stream.status} {stream.headers.get("Content-Type")}')
            while chunk := stream.read(16384):
                now = time.monotonic() - start
                if record['first_byte'] is None:
                    record['first_byte'] = now
                record['last_byte'] = now
                record['bytes'] += len(chunk)
                sink.write(chunk)
                if state['generation'] != generation:
                    break              # a newer stream replaced this one
    except Exception as error:         # noqa: BLE001
        record['error'] = f'{type(error).__name__}: {error}'
    log(f'stream ended after {record["bytes"]} bytes')
    save()


state = {'uri': None, 'generation': 0}


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def log_message(self, *_):
        pass

    def send(self, text, kind='text/xml; charset="utf-8"'):
        data = text.encode()
        self.send_response(200)
        self.send_header('Content-Type', kind)
        self.send_header('Content-Length', str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        self.send(DESCRIPTION if self.path == '/desc.xml'
                  else '<scpd xmlns="urn:schemas-upnp-org:service-1-0"/>')

    def do_SUBSCRIBE(self):
        self.send_response(200)
        self.send_header('SID', 'uuid:check')
        self.send_header('TIMEOUT', 'Second-1800')
        self.send_header('Content-Length', '0')
        self.end_headers()

    def do_POST(self):
        body = self.rfile.read(int(self.headers.get('Content-Length', 0))).decode(errors='replace')
        service, _, action = self.headers.get('SOAPACTION', '').strip('"').partition('#')
        log(f'action {action}')
        with lock:
            summary['actions'].append([round(time.monotonic() - start, 2), action])
        if action == 'GetProtocolInfo':
            self.send(reply(action, service, f'<Source></Source><Sink>{",".join(SINKS[args.kind])}</Sink>'))
        elif action == 'PrepareForConnection':
            self.send(reply(action, service, '<ConnectionID>0</ConnectionID>'
                            '<AVTransportID>0</AVTransportID><RcsID>0</RcsID>'))
        elif action == 'SetAVTransportURI':
            uri = re.search(r'<CurrentURI>(.*?)</CurrentURI>', body, re.S)
            meta = re.search(r'<CurrentURIMetaData>(.*?)</CurrentURIMetaData>', body, re.S)
            didl = html.unescape(meta.group(1)) if meta else ''
            title = re.search(r'<dc:title>(.*?)</dc:title>', didl, re.S)
            info = re.search(r'protocolInfo="([^"]*)"', didl)
            with lock:
                state['uri'] = html.unescape(uri.group(1)) if uri else None
                summary['title'] = html.unescape(title.group(1)) if title else None
                summary['protocol_info'] = html.unescape(info.group(1)) if info else None
            log(f'uri {state["uri"]} title {summary["title"]!r}')
            self.send(reply(action, service))
        elif action == 'Play':
            self.send(reply(action, service))
            with lock:
                start_fetch = state['uri'] and state.get('fetching') != state['uri']
                if start_fetch:
                    state['fetching'] = state['uri']
                    state['generation'] += 1
                    generation = state['generation']
            if start_fetch:
                threading.Thread(target=fetch, args=(state['uri'], generation), daemon=True).start()
        else:
            self.send(reply(action, service))
        save()


def announce(address):
    """Answer M-SEARCH requests the way a real renderer does."""
    import socket
    import struct
    udn = re.search(r'<UDN>(.*?)</UDN>', DESCRIPTION).group(1)
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    sock.bind(('', 1900))
    sock.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP,
                    struct.pack('4s4s', socket.inet_aton('239.255.255.250'), socket.inet_aton(address)))
    targets = ('ssdp:all', 'upnp:rootdevice', 'urn:schemas-upnp-org:device:MediaRenderer:1')
    while True:
        data, sender = sock.recvfrom(4096)
        text = data.decode(errors='replace')
        if not text.startswith('M-SEARCH'):
            continue
        st = re.search(r'^ST:\s*(.+?)\s*$', text, re.M | re.I)
        if not st or st.group(1) not in targets:
            continue
        log(f'answered a search from {sender[0]}')
        reply_st = 'urn:schemas-upnp-org:device:MediaRenderer:1' if st.group(1) == 'ssdp:all' else st.group(1)
        answer = ('HTTP/1.1 200 OK\r\nCACHE-CONTROL: max-age=1800\r\nEXT:\r\n'
                  f'LOCATION: http://{address}:{args.port}/desc.xml\r\n'
                  'SERVER: Linux/1 UPnP/1.0 dlna-test-renderer/1\r\n'
                  f'ST: {reply_st}\r\nUSN: {udn}::{reply_st}\r\n\r\n')
        sock.sendto(answer.encode(), sender)


save()
if args.announce:
    threading.Thread(target=announce, args=(args.announce,), daemon=True).start()
http.server.ThreadingHTTPServer((args.announce or '127.0.0.1', args.port), Handler).serve_forever()
