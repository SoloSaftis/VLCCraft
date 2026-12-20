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
