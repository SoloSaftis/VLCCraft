// SPDX-License-Identifier: GPL-2.0-or-later
//! Peak reduction for VLC's interleaved native-endian float output.
const TICKS: u64 = 1_000_000;

fn collect(
    data: &[u8],
    channels: u32,
    rate: u32,
    start: u64,
    duration: u64,
    peaks: &mut [f32],
) -> bool {
    if channels == 0 || rate == 0 || start >= duration || peaks.is_empty() {
        return false;
    }
    let Some(stride) = (channels as usize).checked_mul(4) else {
        return false;
    };
    let frames = (data.len() / stride).min(u32::MAX as usize);
    let mut frame = 0;
    while frame < frames {
        let tick = start + frame as u64 * TICKS / u64::from(rate);
        if tick >= duration {
            break;
        }
        let bins = peaks.len() as u128;
        let bin = tick as u128 * bins / duration as u128;
        // The first tick in the next bin, then the first frame at that tick.
        // Invert the two floor divisions once per bin instead of once per sample.
        let next = ((bin + 1) * duration as u128).div_ceil(bins);
        let end = ((next - start as u128) * rate as u128)
            .div_ceil(TICKS as u128)
            .min(frames as u128) as usize;
        let peak = &mut peaks[bin as usize];
        // Positive IEEE-754 bit patterns sort by magnitude. Reduce integers so
        // LLVM can vectorize the maximum without changing NaN semantics.
        let mut maximum = 0u32;
        for bytes in data[frame * stride..end * stride].chunks_exact(4) {
            let bits = u32::from_ne_bytes(bytes.try_into().unwrap()) & 0x7fff_ffff;
            let finite = if bits < f32::INFINITY.to_bits() {
                bits
            } else {
                0
            };
            maximum = maximum.max(finite);
        }
        *peak = peak.max(f32::from_bits(maximum).min(1.0));
        frame = end;
    }
    frame != 0
}

/// # Safety
/// The caller supplies disjoint, valid buffers for the duration of the call.
/// Input may be unaligned; peaks is an exclusively borrowed float array.
#[no_mangle]
pub unsafe extern "C" fn vlccraft_collect_peaks(
    data: *const u8,
    bytes: usize,
    channels: u32,
    rate: u32,
    start: u64,
    duration: u64,
    peaks: *mut f32,
    bins: usize,
) -> bool {
    if data.is_null()
        || peaks.is_null()
        || bytes > isize::MAX as usize
        || bins > 16384
        || duration > i64::MAX as u64
    {
        return false;
    }
    let data = unsafe { std::slice::from_raw_parts(data, bytes) };
    let peaks = unsafe { std::slice::from_raw_parts_mut(peaks, bins) };
    collect(data, channels, rate, start, duration, peaks)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn matches_frame_by_frame_across_bins() {
        let mut data = vec![0xff]; // deliberately unaligned
        for i in 0..8192 {
            let sample = match i % 1031 {
                1 => f32::NAN,
                2 => f32::INFINITY,
                3 => -1.3,
                _ => (i % 97) as f32 / 51.0 - 1.0,
            };
            data.extend_from_slice(&sample.to_ne_bytes());
        }
        data.push(0); // trailing partial sample
        let samples = &data[1..];
        for channels in [1u32, 2, 6] {
            for rate in [8000u32, 44100, 48000, 192000] {
                for (start, duration, bins) in [
                    (0, 1, 1),
                    (9, 90001, 16384),
                    (123, 1_000_000, 2048),
                    (888_880, 900001, 7),
                    (1_000_000, 1_000_000, 64),
                    (0, 3600 * TICKS, 2048),
                ] {
                    let mut reference = vec![0.12f32; bins];
                    let mut actual = reference.clone();
                    for (frame, bytes) in samples.chunks_exact(channels as usize * 4).enumerate() {
                        let time = start + frame as u64 * TICKS / u64::from(rate);
                        if time >= duration {
                            break;
                        }
                        let bin = (time * bins as u64 / duration) as usize;
                        for sample in bytes.chunks_exact(4) {
                            let x = f32::from_ne_bytes(sample.try_into().unwrap());
                            if x.is_finite() {
                                reference[bin] = reference[bin].max(x.abs().min(1.0));
                            }
                        }
                    }
                    assert_eq!(
                        collect(samples, channels, rate, start, duration, &mut actual),
                        start < duration
                    );
                    assert_eq!(actual, reference);
                }
            }
        }
    }

    #[test]
    fn rejects_empty_or_incomplete_frames() {
        let mut peaks = [0.0];
        for (channels, rate) in [(0, 48000), (1, 0), (2, 44100)] {
            assert!(!collect(&[0; 7], channels, rate, 0, TICKS, &mut peaks));
        }
        assert_eq!(peaks, [0.0]);
    }
}
