// SPDX-License-Identifier: GPL-3.0-or-later
//! Standalone Linux PCM pipe sender using cidermill-airplay's realtime API.
use cidermill_airplay::audio::{
    Action, AudioSendConfig, AudioSendState, RealtimeAction, RealtimeSender, StreamFormat,
    StreamType, TimingMode,
};
use cidermill_airplay::pairing::TransientStyle;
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

fn stream(target: SocketAddr) -> Result<()> {
    let mut channel = ControlChannel::builder(target.ip().to_string())
        .port(target.port())
        .timeout(Duration::from_secs(5))
        .connect()?;
    channel.authenticate(Auth::Transient(TransientStyle::Ios26), &mut OsRng)?;
    let _session = channel.start_media_session()?;
    let local = channel.connection().local_ip();
    let data = UdpSocket::bind((local, 0))?;
    let control = UdpSocket::bind((local, 0))?;
    control.set_nonblocking(true)?;
    let config = AudioSendConfig::generate(
        channel.connection(),
        StreamType::Realtime,
        FORMAT,
        control.local_addr()?.port(),
        TimingMode::Ntp,
        &mut OsRng,
    );
    let mut state = AudioSendState::new(config);
    let mut sender: Option<RealtimeSender> = None;
    let pcm = input_thread();
    let clock = Instant::now();
    let mut buffer = [0u8; 2048];
    let mut drain_until = None;
    let mut input_error = None;
    loop {
        let now = clock.elapsed();
        match state.poll(now) {
            Action::Send { request, .. } => {
                state.on_response(&channel.session_request(request)?)?
            }
            Action::ConnectData { data_port, .. } => {
                data.connect((target.ip(), data_port))?;
                state.data_connected();
            }
            Action::StartStreaming { .. } => {
                sender = Some(
                    RealtimeSender::from_state(&state, target.ip(), now)?.with_latency_frames(0),
                );
                writeln!(io::stdout().lock(), "READY")?;
            }
            Action::Finished => {
                return match input_error {
                    Some(e) => Err(Box::new(e)),
                    None => Ok(()),
                };
            }
            Action::Failed { reason, .. } => return Err(reason.into()),
            Action::Wait => {
                let Some(tx) = sender.as_mut() else {
                    thread::sleep(Duration::from_millis(2));
                    continue;
                };
                if drain_until.is_some_and(|end| now >= end) {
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
                        }
                    }
                    RealtimeAction::Audio => {
                        // Keep the media clock running during a pause. At EOF let
                        // the receiver play its quarter-second queue before teardown.
                        let samples = match pcm.try_recv() {
                            Ok(Ok(samples)) => samples,
                            Err(TryRecvError::Empty) => [0; SAMPLES],
                            end => {
                                if let Ok(Err(error)) = end {
                                    input_error = Some(error);
                                }
                                drain_until.get_or_insert(now + Duration::from_millis(300));
                                [0; SAMPLES]
                            }
                        };
                        tx.skip_to_backlog(tx.next_packet_due(), now);
                        data.send(tx.packet(&samples)?)?;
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
    stream(endpoint(&std::env::args().skip(1).collect::<Vec<_>>())?)
}

#[cfg(test)]
mod tests {
    use super::*;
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
    fn multiple_packets_and_partial_frame() {
        let mut input = [1u8; SAMPLES * 4 + 3].as_slice();
        for _ in 0..2 {
            assert_eq!(read_packet(&mut input).unwrap().unwrap(), [257; SAMPLES]);
        }
        assert!(read_packet(&mut input).is_err());
    }
}
