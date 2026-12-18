// SPDX-License-Identifier: GPL-3.0-or-later
//! Standalone Linux PCM pipe sender using cidermill-airplay's realtime API.
use cidermill_airplay::AirPlayError;
use cidermill_airplay::audio::{
    Action, AudioSendConfig, AudioSendState, RealtimeAction, RealtimeSender, StreamFormat,
    StreamType, TimingMode,
};
use cidermill_airplay::pairing::{TransientStyle, uppercase_uuid};
use cidermill_airplay::rand_core::Rng;
use cidermill_airplay::session::events::EventInbox;
use cidermill_airplay::session::{EventChannel, SetupParams, SetupResponse};
use cidermill_airplay::timing::{TIMING_PACKET_LEN, TimingPacket};
use cidermill_airplay::{Auth, ControlChannel, NtpTimestamp, OsRng};
use std::io::{self, Read, Write};
use std::net::{IpAddr, SocketAddr, UdpSocket};
use std::sync::mpsc::{self, TryRecvError};
use std::thread;
use std::time::{Duration, Instant};

const FORMAT: StreamFormat = StreamFormat::ALAC_44100_16_STEREO;
const SAMPLES: usize = FORMAT.frames_per_packet as usize * 2;
type Packet = [i32; SAMPLES];
type Result<T> = std::result::Result<T, Box<dyn std::error::Error>>;

fn endpoint(args: &[String]) -> Result<SocketAddr> {
    let [host, port] = args else {
        return Err("usage: vlccraft-airplay2 IP PORT".into());
    };
    let ip = host.parse::<IpAddr>()?;
    let port = port.parse::<u16>()?;
    if ip.is_unspecified() || ip.is_multicast() || port == 0 {
        return Err("expected a unicast receiver IP and nonzero port".into());
    }
    Ok(SocketAddr::new(ip, port))
}

// A short read is not EOF. Pad only a final complete stereo frame boundary.
fn read_packet(input: &mut impl Read) -> io::Result<Option<Packet>> {
    let mut bytes = [0u8; SAMPLES * 2];
    let mut count = 0;
    while count < bytes.len() {
        match input.read(&mut bytes[count..]) {
            Ok(0) => break,
            Ok(n) => count += n,
            Err(e) if e.kind() == io::ErrorKind::Interrupted => continue,
            Err(e) => return Err(e),
        }
    }
    if count == 0 {
        return Ok(None);
    }
    if count % 4 != 0 {
        return Err(io::Error::new(
            io::ErrorKind::UnexpectedEof,
            "partial stereo sample",
        ));
    }
    Ok(Some(std::array::from_fn(|i| {
        i16::from_le_bytes([bytes[2 * i], bytes[2 * i + 1]]) as i32
    })))
}

// Keep blocked stdin out of the timing loop. Limit queued audio to ~64 ms.
fn input_thread() -> mpsc::Receiver<io::Result<Packet>> {
    let (tx, rx) = mpsc::sync_channel(8);
    thread::spawn(move || {
        let mut input = io::stdin().lock();
        while let Some(packet) = read_packet(&mut input).transpose() {
            let failed = packet.is_err();
            if tx.send(packet).is_err() || failed {
                break;
            }
        }
    });
    rx
}

const TIMING_PORT: u16 = 8011;
const CONTROL_PORT: u16 = 8012;

fn timing_reply(peer: IpAddr, from: IpAddr, payload: &[u8]) -> Option<[u8; TIMING_PACKET_LEN]> {
    if peer != from || payload.len() != TIMING_PACKET_LEN {
        return None;
    }
    let request = TimingPacket::parse(payload).ok()?;
    if !request.is_request() || request.proto >> 6 != 2 {
        return None;
    }
    Some(TimingPacket::reply_to(&request, NtpTimestamp::now()).encode())
}

fn serve_timing(
    socket: UdpSocket,
    peer: IpAddr,
    stop: mpsc::Receiver<()>,
    first: mpsc::Sender<()>,
) {
    // Extra byte catches overlong datagrams even when the kernel truncates.
    let mut buf = [0; TIMING_PACKET_LEN + 1];
    let mut replied = false;
    while matches!(stop.try_recv(), Err(TryRecvError::Empty)) {
        match socket.recv_from(&mut buf) {
            Ok((n, remote)) => {
                let Some(bytes) = timing_reply(peer, remote.ip(), &buf[..n]) else {
                    continue;
                };
                if socket.send_to(&bytes, remote).is_ok() && !replied {
                    eprintln!("AirPlay timing request answered on UDP {TIMING_PORT}");
                    replied = true;
                    let _ = first.send(());
                }
            }
            Err(err)
                if matches!(
                    err.kind(),
                    io::ErrorKind::WouldBlock
                        | io::ErrorKind::TimedOut
                        | io::ErrorKind::Interrupted
                ) => {}
            Err(err) => {
                eprintln!("AirPlay timing socket failed: {err}");
                break;
            }
        }
    }
}

fn session_params(name: &str, port: u16) -> SetupParams {
    let mut id = [0; 6];
    let mut uuid = [0; 16];
    OsRng.fill_bytes(&mut id);
    OsRng.fill_bytes(&mut uuid);
    id[0] = (id[0] | 2) & !1;
    uuid[6] = (uuid[6] & 15) | 64;
    uuid[8] = (uuid[8] & 63) | 128;
    let device = id.map(|v| format!("{v:02X}")).join(":");
    let mut params = SetupParams::new(device, uppercase_uuid(&uuid), name.into());
    params.timing_port = Some(port);
    params
}

fn optional_event_error(error: &AirPlayError) -> bool {
    matches!(error, AirPlayError::Connect {source, ..} if matches!(source.kind(),
        io::ErrorKind::TimedOut | io::ErrorKind::ConnectionRefused))
}

fn stream(target: SocketAddr, stage: &mut &'static str) -> Result<()> {
    *stage = "CONN!";
    let mut channel = ControlChannel::builder(target.ip().to_string())
        .port(target.port())
        .timeout(Duration::from_secs(3))
        .connect()
        .map_err(|e| format!("AirPlay control connection failed: {e}"))?;
    *stage = "AUTH!";
    channel
        .authenticate(Auth::Transient(TransientStyle::Ios26), &mut OsRng)
        .map_err(|e| {
            format!("AirPlay transient authentication failed (PIN-only receivers unsupported): {e}")
        })?;
    let local = channel.connection().local_ip();
    *stage = "BIND!";
    let timing = UdpSocket::bind((local, TIMING_PORT))
        .map_err(|e| format!("AirPlay UDP {TIMING_PORT} timing bind failed: {e}"))?;
    timing.set_read_timeout(Some(Duration::from_millis(100)))?;
    let control = UdpSocket::bind((local, CONTROL_PORT))
        .map_err(|e| format!("AirPlay UDP {CONTROL_PORT} control bind failed: {e}"))?;
    control.set_nonblocking(true)?;
    thread::scope(|scope| {
        let (_guard, stop) = mpsc::channel();
        let (first, timed) = mpsc::channel();
        scope.spawn(move || serve_timing(timing, target.ip(), stop, first));
        setup_session(&mut channel, target, stage, control, timed)
    })
}

fn event_loop(mut events: EventChannel, stop: mpsc::Receiver<()>) -> cidermill_airplay::Result<()> {
    let mut inbox = EventInbox::new();
    while matches!(
        stop.recv_timeout(Duration::from_millis(10)),
        Err(mpsc::RecvTimeoutError::Timeout)
    ) {
        let bytes = events.poll()?;
        if bytes.is_empty() {
            continue;
        }
        let pushed = inbox.push(&bytes);
        if pushed.desynced().is_some() {
            return Err(AirPlayError::Protocol("invalid event frame".into()));
        }
        let replies = pushed.reply_bytes();
        if !replies.is_empty() {
            events.respond(&replies)?;
            eprintln!("AirPlay event notification acknowledged");
        }
    }
    Ok(())
}

fn session_token(header: Option<&str>) -> Option<&str> {
    let token = header?.split(';').next()?.trim();
    (!token.is_empty()
        && token.len() <= 128
        && token
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || b"-._+".contains(&b)))
    .then_some(token)
}

fn setup_session(
    channel: &mut ControlChannel,
    target: SocketAddr,
    stage: &mut &'static str,
    control: UdpSocket,
    timed: mpsc::Receiver<()>,
) -> Result<()> {
    *stage = "SETUP";
    let params = session_params(channel.connection().client_name(), TIMING_PORT);
    let request = channel.connection().setup_request(&params)?;
    let reply = channel
        .request(request)
        .map_err(|e| format!("AirPlay media SETUP failed: {e}"))?;
    if !reply.is_success() {
        return Err(format!("AirPlay media SETUP refused ({})", reply.status).into());
    }
    let setup = SetupResponse::parse(&reply.body)?;
    let session = session_token(reply.headers.get("Session"));
    eprintln!(
        "AirPlay media setup complete, RTSP Session header present: {}",
        session.is_some()
    );
    // Some receivers advertise an event listener that never accepts TCP.
    // Preserve the authenticated control session, then require successful
    // audio SETUP and RECORD before reporting readiness to VLCCraft.
    let events = if setup.event_port == 0 {
        None
    } else {
        let original = channel.timeout();
        channel.set_timeout(Duration::from_millis(1250));
        let result = channel.open_event_channel(setup.event_port);
        channel.set_timeout(original);
        match result {
            Ok(events) => Some(events),
            Err(e) if optional_event_error(&e) => {
                eprintln!(
                    "AirPlay TCP event port {} unreachable ({e}). Retrying event connection alongside audio setup.",
                    setup.event_port
                );
                None
            }
            Err(e) => {
                let _ = channel.teardown();
                return Err(e.into());
            }
        }
    };
    *stage = "AUDIO";
    let result = thread::scope(|scope| {
        let (_guard, stop) = mpsc::channel();
        if setup.event_port != 0 {
            let keys = channel
                .session_keys()
                .ok_or("missing authenticated session keys")?
                .clone();
            scope.spawn(move || {
                // Some devices open their event listener late. Retry this exact
                // advertised port while audio SETUP/RECORD is in flight.
                let event = match events {
                    Some(e) => Ok(e),
                    None => EventChannel::connect(
                        &target.ip().to_string(),
                        setup.event_port,
                        &keys,
                        Duration::from_millis(1500),
                    ),
                };
                match event {
                    Ok(ev) => {
                        eprintln!("AirPlay event listener connected");
                        if let Err(e) = event_loop(ev, stop) {
                            eprintln!("AirPlay event listener ended: {e}");
                        }
                    }
                    Err(e) => eprintln!("AirPlay event connection retry failed: {e}"),
                }
            });
        }
        if timed.recv_timeout(Duration::from_millis(800)).is_err() {
            eprintln!("AirPlay timing request not yet received on UDP {TIMING_PORT}");
        }
        send_audio(channel, target, stage, control, session)
    });
    if result.is_err() {
        let _ = channel.teardown();
    }
    result
}

fn send_audio(
    channel: &mut ControlChannel,
    target: SocketAddr,
    stage: &mut &'static str,
    control: UdpSocket,
    session: Option<&str>,
) -> Result<()> {
    let local = channel.connection().local_ip();
    let data = UdpSocket::bind((local, 0))?;

    let format = if std::env::var("VLCCRAFT_AIRPLAY2_PCM")
        .map_or_else(|_| std::env::args().nth(3).as_deref() != Some("--alac"), |v| v != "0")
    {
        eprintln!("AirPlay 2 using encrypted LPCM");
        StreamFormat::PCM_44100_16_STEREO
    } else {
        FORMAT
    };
    let config = AudioSendConfig::generate(
        channel.connection(),
        StreamType::Realtime,
        format,
        control.local_addr()?.port(),
        TimingMode::Ntp,
        &mut OsRng,
    );
    let rtp_info =
        cidermill_airplay::audio::control::rtp_info(config.first_sequence, config.first_timestamp);
    let mut state = AudioSendState::new(config);
    let mut sender: Option<RealtimeSender> = None;
    let pcm = input_thread();
    let clock = Instant::now();
    let mut buffer = [0u8; 2048];
    let mut drain_until = None;
    let mut input_error = None;
    let mut sent = 0u64;
    let mut non_silent = 0u64;
    let mut control_sent = 0u64;
    loop {
        let now = clock.elapsed();
        match state.poll(now) {
            Action::Send { mut request, step } => {
                if let Some(token) = session {
                    request.headers.set("Session", token);
                }
                // Name the initial sequence/timestamp on RECORD as well as
                // FLUSH for receivers expecting the RTP start point up front.
                if step == cidermill_airplay::audio::Step::Record {
                    request.headers.set("Range", "npt=0-");
                    request.headers.set("RTP-Info", &rtp_info);
                    channel.set_timeout(Duration::from_secs(5));
                    channel
                        .get_ref()
                        .set_read_timeout(Some(channel.timeout()))?;
                }
                let final_close = step == cidermill_airplay::audio::Step::TeardownSession
                    && drain_until.is_some();
                if final_close {
                    channel.set_timeout(Duration::from_millis(250));
                    channel
                        .get_ref()
                        .set_read_timeout(Some(channel.timeout()))?;
                }
                let response = match channel.session_request(request) {
                    Ok(response) => response,
                    Err(AirPlayError::Io(e))
                        if final_close
                            && matches!(
                                e.kind(),
                                io::ErrorKind::UnexpectedEof
                                    | io::ErrorKind::TimedOut
                                    | io::ErrorKind::WouldBlock
                            ) =>
                    {
                        // Input and playout drained. Some receivers never
                        // acknowledge the best-effort session-only teardown.
                        eprintln!(
                            "AirPlay session close not acknowledged after stream teardown: {e}"
                        );
                        return match input_error {
                            Some(e) => Err(Box::new(e)),
                            None => Ok(()),
                        };
                    }
                    Err(e) => {
                        return Err(format!("AirPlay audio {step:?} request failed: {e}").into());
                    }
                };
                channel.set_timeout(Duration::from_secs(3));
                if step == cidermill_airplay::audio::Step::Record {
                    channel
                        .get_ref()
                        .set_read_timeout(Some(channel.timeout()))?;
                }
                if matches!(
                    step,
                    cidermill_airplay::audio::Step::TeardownStream
                        | cidermill_airplay::audio::Step::TeardownSession
                ) && !response.is_success()
                {
                    eprintln!(
                        "AirPlay best-effort {step:?} returned status {}",
                        response.status
                    );
                }
                state.on_response(&response)?
            }
            Action::ConnectData { data_port, .. } => {
                data.connect((target.ip(), data_port))?;
                state.data_connected();
            }
            Action::StartStreaming { .. } => {
                sender = Some(RealtimeSender::from_state(&state, target.ip(), now)?);
                eprintln!(
                    "AirPlay RTP sender ready with {} frames of timing latency",
                    sender.as_ref().unwrap().latency_frames()
                );
                *stage = "READY";
                writeln!(io::stdout().lock(), "READY")?;
            }
            Action::Finished => {
                return match input_error {
                    Some(e) => Err(Box::new(e)),
                    None => Ok(()),
                };
            }
            Action::Failed {
                step,
                reason,
                status,
                ..
            } => {
                return Err(format!("AirPlay audio {step:?} failed ({status:?}): {reason}").into());
            }
            Action::Wait => {
                let Some(tx) = sender.as_mut() else {
                    thread::sleep(Duration::from_millis(2));
                    continue;
                };
                if drain_until.is_some_and(|end| now >= end) {
                    eprintln!(
                        "AirPlay UDP submitted {sent} audio packets, {non_silent} non-silent, {control_sent} control packets"
                    );
                    sender = None;
                    state.stop();
                    continue;
                }
                match control.recv_from(&mut buffer) {
                    Ok((n, from)) if from.ip() == target.ip() => {
                        tx.receive_control(&buffer[..n], from);
                    }
                    Err(e) if e.kind() != io::ErrorKind::WouldBlock => return Err(e.into()),
                    _ => {}
                }
                match tx.next_action(now, NtpTimestamp::now()) {
                    RealtimeAction::Send(out) => {
                        // Only answer this selected receiver's timing and resend requests.
                        if out.to.ip() == target.ip() {
                            control.send_to(out.data, out.to)?;
                            control_sent += 1;
                        }
                    }
                    RealtimeAction::Audio => {
                        // Keep the media clock running during a pause. At EOF let
                        // the receiver play the requested latency plus its safety buffer.
                        let samples = match pcm.try_recv() {
                            Ok(Ok(samples)) => samples,
                            Err(TryRecvError::Empty) => [0; SAMPLES],
                            end => {
                                if let Ok(Err(error)) = end {
                                    input_error = Some(error);
                                }
                                drain_until.get_or_insert(now + Duration::from_millis(1900));
                                [0; SAMPLES]
                            }
                        };
                        tx.skip_to_backlog(tx.next_packet_due(), now);
                        let packet = tx.packet(&samples)?;
                        if data.send(packet)? != packet.len() {
                            return Err("AirPlay partial audio datagram".into());
                        }
                        sent += 1;
                        if samples.iter().any(|&sample| sample != 0) {
                            non_silent += 1;
                            if non_silent == 1 {
                                eprintln!(
                                    "AirPlay first non-silent RTP datagram submitted ({} bytes)",
                                    packet.len()
                                );
                            }
                        }
                    }
                    RealtimeAction::Wait(until) => {
                        thread::sleep(until.saturating_sub(now).min(Duration::from_millis(5)))
                    }
                }
            }
            _ => return Err("unsupported AirPlay session state".into()),
        }
    }
}

fn main() -> Result<()> {
    let mut args = std::env::args().skip(1).collect::<Vec<_>>();
    if args.len() == 3 && args[2] == "--alac" {
        args.pop();
    }
    let target = endpoint(&args)?;
    let mut stage = "CONN!";
    let result = stream(target, &mut stage);
    // One fixed six-byte response, compatible with the original READY protocol.
    // Never forward receiver-supplied text into the player's control socket.
    if result.is_err() && stage != "READY" {
        let _ = writeln!(io::stdout().lock(), "{stage}");
    }
    result
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn validates_rtsp_session() {
        assert_eq!(session_token(Some("2040;timeout=60")), Some("2040"));
        assert_eq!(session_token(Some("AB3-aZ1_+")), Some("AB3-aZ1_+"));
        for bad in [None, Some(""), Some("one two"), Some("one\r\nheader: two")] {
            assert_eq!(session_token(bad), None);
        }
    }

    #[test]
    fn fragmented_event_is_acknowledged_once() {
        let mut inbox = EventInbox::new();
        let head = b"POST /command RTSP/1.0\r\nCSeq: 4\r\nContent-Length: 0\r\n";
        assert!(inbox.push(head).reply_bytes().is_empty());
        let answer = inbox.push(b"\r\n").reply_bytes();
        let reply = std::str::from_utf8(&answer).unwrap();
        assert!(reply.contains("200 OK"));
        assert!(reply.contains("CSeq: 4"));
        assert!(inbox.push(b"").reply_bytes().is_empty());
    }

    #[test]
    fn timing_only_answers_valid_peer_requests() {
        let peer = "192.0.2.1".parse().unwrap();
        let other = "192.0.2.2".parse().unwrap();
        let packet = TimingPacket::request(NtpTimestamp::now()).encode();
        let reply = timing_reply(peer, peer, &packet).unwrap();
        assert!(timing_reply(peer, other, &packet).is_none());
        assert!(timing_reply(peer, peer, &reply).is_none());
        assert!(timing_reply(peer, peer, &packet[..20]).is_none());
        let mut extra = packet.to_vec();
        extra.push(0);
        assert!(timing_reply(peer, peer, &extra).is_none());
    }

    #[test]
    fn only_missing_event_listener_is_optional() {
        for (kind, optional) in [
            (io::ErrorKind::TimedOut, true),
            (io::ErrorKind::ConnectionRefused, true),
            (io::ErrorKind::PermissionDenied, false),
        ] {
            let err = AirPlayError::Connect {
                addr: "test".into(),
                source: kind.into(),
            };
            assert_eq!(optional_event_error(&err), optional);
        }
        assert!(!optional_event_error(&AirPlayError::Decrypt));
        assert!(!optional_event_error(&AirPlayError::Protocol(
            "invalid".into()
        )));
    }

    #[test]
    fn generated_session_identifiers() {
        let one = session_params("test", 7001);
        let two = session_params("test", 7001);
        assert_eq!(one.timing_port, Some(7001));
        assert_eq!(one.device_id.len(), 17);
        assert_eq!(one.session_uuid.len(), 36);
        assert_ne!(one.device_id, two.device_id);
        assert_ne!(one.session_uuid, two.session_uuid);
    }

    #[test]
    fn validates_endpoint_without_io() {
        let args = |ip: &str, port: &str| [ip.to_owned(), port.to_owned()];
        assert_eq!(endpoint(&args("192.0.2.1", "7000")).unwrap().port(), 7000);
        for pair in [
            args("foo", "80"),
            args("224.0.0.251", "7000"),
            args("192.0.2.1", "0"),
        ] {
            assert!(endpoint(&pair).is_err());
        }
    }
    #[test]
    fn fragmented_stereo_and_alac() {
        use cidermill_airplay::audio::AlacConfig;
        let mut input = [0, 128, 255]
            .as_slice()
            .chain([127, 255, 255, 0, 0].as_slice());
        let pcm = read_packet(&mut input).unwrap().unwrap();
        assert_eq!(&pcm[..5], &[-32768, 32767, -1, 0, 0]);
        assert!(read_packet(&mut input).unwrap().is_none());
        assert!(
            !AlacConfig::for_format(&FORMAT)
                .unwrap()
                .encode_verbatim(&pcm)
                .unwrap()
                .is_empty()
        );
    }
    #[test]
    fn encrypted_lpcm_has_correct_endianness_and_stereo_order() {
        use cidermill_airplay::RtpTimestamp;
        use cidermill_airplay::audio::{AudioPacketizer, StreamSetup, rtp::open_packet};
        let format = StreamFormat::PCM_44100_16_STEREO;
        assert_eq!(format.frames_per_packet, FORMAT.frames_per_packet);
        let key = [0x5c; 32];
        let setup = StreamSetup::new(StreamType::Realtime, format, CONTROL_PORT, key, 7);
        let mut codec = AudioPacketizer::for_stream(&setup, 7, 5, RtpTimestamp::new(9)).unwrap();
        let mut stereo = [0, 128, 255, 127, 255, 255, 0, 1].as_slice();
        let samples = read_packet(&mut stereo).unwrap().unwrap();
        let wire = codec.packet(&samples).unwrap();
        let decoded = open_packet(&key, &wire).unwrap();
        assert_eq!(decoded.payload.len(), SAMPLES * 2);
        assert_eq!(&decoded.payload[..8], &[128, 0, 127, 255, 255, 255, 1, 0]);
        assert!(decoded.payload[8..].iter().all(|b| *b == 0));
    }

    #[test]
    fn multiple_packets_and_partial_frame() {
        let mut input = [1u8; SAMPLES * 4 + 3].as_slice();
        for _ in 0..2 {
            assert_eq!(read_packet(&mut input).unwrap().unwrap(), [257; SAMPLES]);
        }
        assert!(read_packet(&mut input).is_err());
    }
}
