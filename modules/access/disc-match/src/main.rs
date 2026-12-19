// SPDX-License-Identifier: GPL-2.0-or-later
//! Resolve a local Blu-ray edition with libaacs. Never modify the user's database.
//!
//! Windows counterpart of extras/package/arch/bluray-match.py. The player
//! starts it with an anonymous pipe as standard output:
//!
//!     vlccraft-disc-match <disc root> <KEYDB.cfg> <volume label>
//!
//! It prints exactly one database row, rewritten for this disc, and exits
//! with 0 only after libaacs decrypted two real units with that row.

use std::fs::{self, File};
use std::io::{BufRead, BufReader, Read, Write};
use std::path::{Path, PathBuf};
use std::process::ExitCode;

const UNIT: usize = 6144;
const MAX_LINE: usize = 256 * 1024;
const MAX_DB: u64 = 256 << 20;
const MAX_METADATA: usize = 4 << 20;
const MAX_CHOICES: usize = 32;
#[cfg_attr(not(windows), allow(dead_code))]
const TIME_LIMIT_SECONDS: u64 = 25;

fn is_space(byte: u8) -> bool {
    matches!(byte, b' ' | b'\t' | b'\n' | b'\r' | 0x0b | 0x0c)
}

fn trim_start(mut data: &[u8]) -> &[u8] {
    while let [first, rest @ ..] = data {
        if !is_space(*first) {
            break;
        }
        data = rest;
    }
    data
}

fn trim(data: &[u8]) -> &[u8] {
    let mut data = trim_start(data);
    while let [rest @ .., last] = data {
        if !is_space(*last) {
            break;
        }
        data = rest;
    }
    data
}

/// `0x`, forty hexadecimal digits, optional white space and `=`.
fn is_key_row(line: &[u8]) -> bool {
    if line.len() < 43 || line[0] != b'0' || !matches!(line[1], b'x' | b'X') {
        return false;
    }
    if !line[2..42].iter().all(u8::is_ascii_hexdigit) {
        return false;
    }
    trim_start(&line[42..]).first() == Some(&b'=')
}

/// A `| U |` field: the row carries a unit key.
fn has_unit_key(line: &[u8]) -> bool {
    line.iter().enumerate().any(|(start, &byte)| {
        if byte != b'|' {
            return false;
        }
        let rest = trim_start(&line[start + 1..]);
        matches!(rest.first(), Some(b'u' | b'U')) && trim_start(&rest[1..]).first() == Some(&b'|')
    })
}

/// Keep exact IDs authoritative. Never accept a partial title match.
fn records(db: &mut dyn BufRead, disc_id: &[u8; 40], label: &str) -> Vec<Vec<u8>> {
    let printable = label.bytes().all(|byte| (0x20..0x7f).contains(&byte));
    if !(4..=128).contains(&label.len()) || !printable || label.contains(['|', ';']) {
        return Vec::new();
    }
    let prefix = label.to_ascii_lowercase().into_bytes();
    let mut edition_prefix = prefix.clone();
    edition_prefix.extend_from_slice(b" (");

    let mut results = Vec::new();
    let mut size = 0u64;
    let mut raw = Vec::new();
    loop {
        raw.clear();
        let mut limited = (&mut *db).take(MAX_LINE as u64 + 1);
        match limited.read_until(b'\n', &mut raw) {
            Ok(0) => break,
            Ok(_) => {}
            Err(_) => return Vec::new(),
        }
        size += raw.len() as u64;
        if size > MAX_DB || raw.len() > MAX_LINE {
            return Vec::new();
        }
        let line = trim_start(&raw);
        if line.len() < 2 || line[0] != b'0' || !matches!(line[1], b'x' | b'X') {
            continue;
        }
        if line.len() >= 42 && line[2..42].eq_ignore_ascii_case(disc_id) {
            return Vec::new();
        }
        if !is_key_row(line) {
            continue;
        }
        let equals = line.iter().position(|&byte| byte == b'=').unwrap_or(line.len() - 1);
        let value = &line[equals + 1..];
        let title = trim(value.split(|&byte| byte == b'|').next().unwrap_or(value)).to_ascii_lowercase();
        let edition = title.starts_with(&edition_prefix) && title.ends_with(b")");
        if title != prefix && !edition {
            continue;
        }
        if !has_unit_key(line) || line.contains(&0) {
            continue;
        }
        if results.len() >= MAX_CHOICES {
            return Vec::new();
        }
        let mut row = Vec::with_capacity(line.len());
        row.extend_from_slice(b"0x");
        row.extend_from_slice(disc_id);
        row.extend_from_slice(&line[42..]);
        results.push(row);
    }
    results
}

/// True for a unit that is already plain transport stream data.
fn transport(data: &[u8]) -> bool {
    data.len() == UNIT && (4..UNIT).step_by(192).all(|i| data[i] == 0x47 && data[i + 3] & 0x30 != 0)
}

/// A plain file or folder that is not reached through a link.
fn plain(path: &Path, folder: bool) -> bool {
    match fs::symlink_metadata(path) {
        Ok(meta) => !meta.file_type().is_symlink() && if folder { meta.is_dir() } else { meta.is_file() },
        Err(_) => false,
    }
}

fn clip_name(name: &str) -> bool {
    let bytes = name.as_bytes();
    bytes.len() == 10 && bytes[..5].iter().all(u8::is_ascii_digit) && bytes[5..].eq_ignore_ascii_case(b".m2ts")
}

/// Require two distinct protected units from a real movie clip.
fn samples(root: &Path) -> Vec<Vec<u8>> {
    let movie = root.join("BDMV");
    let directory = movie.join("STREAM");
    if !plain(&movie, true) || !plain(&directory, true) {
        return Vec::new();
    }
    let Ok(entries) = fs::read_dir(&directory) else {
        return Vec::new();
    };
    let mut largest: Option<(u64, PathBuf)> = None;
    for entry in entries.flatten() {
        let path = entry.path();
        if !entry.file_name().to_str().is_some_and(clip_name) || !plain(&path, false) {
            continue;
        }
        let Ok(meta) = fs::metadata(&path) else {
            continue;
        };
        if largest.as_ref().is_none_or(|(size, _)| meta.len() > *size) {
            largest = Some((meta.len(), path));
        }
    }
    let Some((_, clip)) = largest else {
        return Vec::new();
    };
    let Ok(mut source) = File::open(clip) else {
        return Vec::new();
    };
    let mut units: Vec<Vec<u8>> = Vec::new();
    for _ in 0..32 {
        let mut data = vec![0u8; UNIT];
        if source.read_exact(&mut data).is_err() {
            break;
        }
        if !transport(&data) && !units.contains(&data) {
            units.push(data);
            if units.len() == 2 {
                return units;
            }
        }
    }
    Vec::new()
}

/// SHA-1 is the existing on-disc identifier convention, not an integrity check.
fn sha1_hex(data: &[u8]) -> [u8; 40] {
    let mut state: [u32; 5] = [0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0];
    let mut message = data.to_vec();
    message.push(0x80);
    while message.len() % 64 != 56 {
        message.push(0);
    }
    message.extend_from_slice(&((data.len() as u64) * 8).to_be_bytes());
    for block in message.chunks_exact(64) {
        let mut w = [0u32; 80];
        for (i, word) in block.chunks_exact(4).enumerate() {
            w[i] = u32::from_be_bytes([word[0], word[1], word[2], word[3]]);
        }
        for i in 16..80 {
            w[i] = (w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16]).rotate_left(1);
        }
        let [mut a, mut b, mut c, mut d, mut e] = state;
        for (i, word) in w.iter().enumerate() {
            let (f, k) = match i / 20 {
                0 => ((b & c) | (!b & d), 0x5A827999),
                1 => (b ^ c ^ d, 0x6ED9EBA1),
                2 => ((b & c) | (b & d) | (c & d), 0x8F1BBCDC),
                _ => (b ^ c ^ d, 0xCA62C1D6u32),
            };
            let next = a.rotate_left(5).wrapping_add(f).wrapping_add(e).wrapping_add(k).wrapping_add(*word);
            e = d;
            d = c;
            c = b.rotate_left(30);
            b = a;
            a = next;
        }
        for (value, add) in state.iter_mut().zip([a, b, c, d, e]) {
            *value = value.wrapping_add(add);
        }
    }
    let mut hex = [0u8; 40];
    for (i, byte) in state.iter().flat_map(|word| word.to_be_bytes()).enumerate() {
        hex[2 * i] = b"0123456789abcdef"[(byte >> 4) as usize];
        hex[2 * i + 1] = b"0123456789abcdef"[(byte & 15) as usize];
    }
    hex
}

/// `E:` alone means "the current folder on E:". Use the drive's root.
fn disc_root(argument: &str) -> PathBuf {
    let bytes = argument.as_bytes();
    if bytes.len() == 2 && bytes[0].is_ascii_alphabetic() && bytes[1] == b':' {
        return PathBuf::from(format!("{argument}\\"));
    }
    PathBuf::from(argument)
}

fn find_edition(root: &Path, database: &Path, label: &str) -> Option<Vec<u8>> {
    let folder = root.join("AACS");
    let metadata = folder.join("Unit_Key_RO.inf");
    if !plain(&folder, true) || !plain(&metadata, false) || !fs::metadata(database).ok()?.is_file() {
        return None;
    }
    let mut data = Vec::new();
    File::open(&metadata).ok()?.take(MAX_METADATA as u64 + 1).read_to_end(&mut data).ok()?;
    if data.is_empty() || data.len() > MAX_METADATA {
        return None;
    }
    let disc_id = sha1_hex(&data);
    let choices = records(&mut BufReader::new(File::open(database).ok()?), &disc_id, label);
    if choices.is_empty() {
        return None;
    }
    let units = samples(root);
    if units.is_empty() {
        return None;
    }
    let library = aacs::Library::load()?;
    choices.into_iter().find(|row| library.verifies(root, row, &units))
}

#[cfg(windows)]
mod aacs {
    //! libaacs takes its key database as a file name only. Each candidate row
    //! goes into a new file in the user's own temporary folder. This process
    //! keeps the file open without write or delete sharing, so no other
    //! process can replace it while libaacs reads it.

    use super::{transport, UNIT};
    use std::collections::hash_map::RandomState;
    use std::ffi::{c_char, c_int, c_void, CString};
    use std::hash::{BuildHasher, Hasher};
    use std::os::windows::ffi::OsStrExt;
    use std::path::Path;
    use std::sync::Mutex;

    type Handle = *mut c_void;
    const INVALID_HANDLE: Handle = -1isize as Handle;
    const GENERIC_WRITE: u32 = 0x4000_0000;
    const FILE_SHARE_READ: u32 = 1;
    const CREATE_NEW: u32 = 1;
    const FILE_ATTRIBUTE_TEMPORARY: u32 = 0x100;
    const FILE_ATTRIBUTE_NOT_CONTENT_INDEXED: u32 = 0x2000;
    const LOAD_LIBRARY_SEARCH_APPLICATION_DIR: u32 = 0x200;
    const LOAD_LIBRARY_SEARCH_SYSTEM32: u32 = 0x800;
    const FILE_TYPE_PIPE: u32 = 3;
    const STD_OUTPUT_HANDLE: u32 = -11i32 as u32;

    #[link(name = "kernel32")]
    extern "system" {
        fn LoadLibraryExW(name: *const u16, file: Handle, flags: u32) -> Handle;
        fn GetProcAddress(module: Handle, name: *const c_char) -> *mut c_void;
        fn CreateFileW(name: *const u16, access: u32, share: u32, security: *mut c_void,
                       disposition: u32, flags: u32, template: Handle) -> Handle;
        fn WriteFile(file: Handle, data: *const u8, size: u32, written: *mut u32, overlapped: *mut c_void) -> i32;
        fn CloseHandle(handle: Handle) -> i32;
        fn DeleteFileW(name: *const u16) -> i32;
        fn GetStdHandle(which: u32) -> Handle;
        fn GetFileType(file: Handle) -> u32;
        fn GetCurrentProcess() -> Handle;
        fn TerminateProcess(process: Handle, code: u32) -> i32;
    }

    type Open = unsafe extern "C" fn(*const c_char, *const c_char, *mut c_int) -> *mut c_void;
    type Close = unsafe extern "C" fn(*mut c_void);
    type Decrypt = unsafe extern "C" fn(*mut c_void, *mut u8) -> c_int;

    /// The candidate file that is open now, for the time limit to remove.
    static OPEN_FILE: Mutex<Option<(usize, Vec<u16>)>> = Mutex::new(None);

    fn wide(path: &Path) -> Vec<u16> {
        path.as_os_str().encode_wide().chain(Some(0)).collect()
    }

    fn remove_open_file() {
        let entry = OPEN_FILE.lock().map(|mut open| open.take()).unwrap_or(None);
        if let Some((handle, name)) = entry {
            // SAFETY: the handle and the name come from CandidateFile::create and are used once.
            unsafe {
                CloseHandle(handle as Handle);
                DeleteFileW(name.as_ptr());
            }
        }
    }

    /// Only the parent player's anonymous pipe is a valid place for the result.
    pub fn output_is_private() -> bool {
        // SAFETY: both calls only read the process's own standard handle.
        unsafe { GetFileType(GetStdHandle(STD_OUTPUT_HANDLE)) == FILE_TYPE_PIPE }
    }

    /// End the whole process after the limit, even inside a libaacs call.
    pub fn start_time_limit(seconds: u64) {
        std::thread::spawn(move || {
            std::thread::sleep(std::time::Duration::from_secs(seconds));
            remove_open_file();
            // SAFETY: ends this process only.
            unsafe { TerminateProcess(GetCurrentProcess(), 1) };
        });
    }

    struct CandidateFile {
        path: CString,
    }

    impl CandidateFile {
        fn create(row: &[u8]) -> Option<Self> {
            let seed = || RandomState::new().build_hasher().finish();
            let name = format!("vlccraft-disc-{:016x}{:016x}.cfg", seed(), seed());
            let path = std::env::temp_dir().join(name);
            let text = CString::new(path.to_str()?).ok()?;
            let name = wide(&path);
            // SAFETY: plain Win32 calls with pointers that outlive them. CREATE_NEW
            // never follows or reuses an existing file.
            unsafe {
                let handle = CreateFileW(name.as_ptr(), GENERIC_WRITE, FILE_SHARE_READ, std::ptr::null_mut(),
                                         CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_ATTRIBUTE_NOT_CONTENT_INDEXED,
                                         std::ptr::null_mut());
                if handle == INVALID_HANDLE {
                    return None;
                }
                *OPEN_FILE.lock().ok()? = Some((handle as usize, name));
                let mut written = 0u32;
                let stored = WriteFile(handle, row.as_ptr(), row.len() as u32, &mut written, std::ptr::null_mut()) != 0
                    && written as usize == row.len();
                let file = CandidateFile { path: text };
                stored.then_some(file)
            }
        }
    }

    impl Drop for CandidateFile {
        fn drop(&mut self) {
            remove_open_file();
        }
    }

    pub struct Library {
        open: Open,
        close: Close,
        decrypt: Decrypt,
    }

    impl Library {
        /// Load the libaacs.dll that the player itself would use: beside the
        /// program or in the Windows system folder, never from the current folder.
        pub fn load() -> Option<Self> {
            let name: Vec<u16> = "libaacs.dll".encode_utf16().chain(Some(0)).collect();
            // SAFETY: the three functions are part of libaacs's public interface
            // and have these signatures since libaacs 0.9.
            unsafe {
                let module = LoadLibraryExW(name.as_ptr(), std::ptr::null_mut(),
                                            LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
                if module.is_null() {
                    return None;
                }
                let symbol = |name: &'static [u8]| {
                    let address = GetProcAddress(module, name.as_ptr().cast());
                    (!address.is_null()).then_some(address)
                };
                Some(Library {
                    open: std::mem::transmute::<*mut c_void, Open>(symbol(b"aacs_open2\0")?),
                    close: std::mem::transmute::<*mut c_void, Close>(symbol(b"aacs_close\0")?),
                    decrypt: std::mem::transmute::<*mut c_void, Decrypt>(symbol(b"aacs_decrypt_unit\0")?),
                })
            }
        }

        /// A candidate counts only after real decryption succeeds.
        pub fn verifies(&self, root: &Path, row: &[u8], units: &[Vec<u8>]) -> bool {
            if row.len() > u32::MAX as usize {
                return false;
            }
            let Some(root) = root.to_str().and_then(|text| CString::new(text).ok()) else {
                return false;
            };
            let Some(file) = CandidateFile::create(row) else {
                return false;
            };
            // SAFETY: libaacs receives valid NUL-terminated strings and buffers of
            // one aligned unit, and the handle is closed exactly once.
            unsafe {
                let mut error: c_int = 0;
                let handle = (self.open)(root.as_ptr(), file.path.as_ptr(), &mut error);
                if handle.is_null() {
                    return false;
                }
                let mut verified = error == 0;
                for unit in units {
                    if !verified {
                        break;
                    }
                    let mut buffer = unit.clone();
                    verified = buffer.len() == UNIT && (self.decrypt)(handle, buffer.as_mut_ptr()) == 1
                        && transport(&buffer);
                }
                (self.close)(handle);
                verified
            }
        }
    }
}

#[cfg(not(windows))]
mod aacs {
    //! Linux packages run extras/package/arch/bluray-match.py instead. This
    //! build only exists so that the matching rules can be tested anywhere.

    use std::path::Path;

    pub struct Library;

    impl Library {
        pub fn load() -> Option<Self> {
            None
        }

        pub fn verifies(&self, _root: &Path, _row: &[u8], _units: &[Vec<u8>]) -> bool {
            false
        }
    }

    pub fn output_is_private() -> bool {
        false
    }

    pub fn start_time_limit(_seconds: u64) {}
}

fn main() -> ExitCode {
    let arguments: Vec<String> = match std::env::args_os().skip(1).map(|value| value.into_string()).collect() {
        Ok(arguments) => arguments,
        Err(_) => return ExitCode::FAILURE,
    };
    if arguments.len() != 3 || !aacs::output_is_private() {
        return ExitCode::FAILURE;
    }
    aacs::start_time_limit(TIME_LIMIT_SECONDS);
    let root = disc_root(&arguments[0]);
    match find_edition(&root, Path::new(&arguments[1]), &arguments[2]) {
        Some(row) => {
            let mut output = std::io::stdout().lock();
            if output.write_all(&row).is_ok() && output.flush().is_ok() {
                ExitCode::SUCCESS
            } else {
                ExitCode::FAILURE
            }
        }
        None => ExitCode::FAILURE,
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Cursor;

    const DISC: &[u8; 40] = b"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";

    fn row() -> Vec<u8> {
        let mut row = b"0x".to_vec();
        row.extend_from_slice(&[b'b'; 40]);
        row.extend_from_slice(b" = DEMO_DISC (Test title) | U | simulated\n");
        row
    }

    fn lookup(rows: &[u8], label: &str) -> Vec<Vec<u8>> {
        records(&mut Cursor::new(rows), DISC, label)
    }

    #[test]
    fn exact_id_takes_priority() {
        let mut exact = b"0x".to_vec();
        exact.extend_from_slice(DISC);
        exact.extend_from_slice(b" = Other | U | simulated\n");
        assert!(lookup(&[row(), exact.clone()].concat(), "DEMO_DISC").is_empty());
        assert!(lookup(&[exact, row()].concat(), "DEMO_DISC").is_empty());
    }

    #[test]
    fn whole_label_only() {
        let found = lookup(&row(), "demo_disc");
        assert_eq!(found.len(), 1);
        let mut expected = b"0x".to_vec();
        expected.extend_from_slice(DISC);
        expected.extend_from_slice(b" = DEMO_DISC (Test title) | U | simulated\n");
        assert_eq!(found[0], expected);
        for label in ["", "DEMO", "DEMO_DISC_2", "DEMO_DISC\n", "DEMO|DISC", "DEMO;DISC", "D\u{e9}MO_DISC"] {
            assert!(lookup(&row(), label).is_empty(), "{label:?}");
        }
        let bare = String::from_utf8(row()).unwrap().replace(" (Test title)", "");
        assert_eq!(lookup(bare.as_bytes(), "DEMO_DISC").len(), 1);
        let longer = String::from_utf8(row()).unwrap().replace("DEMO_DISC (", "DEMO_DISC2 (");
        assert!(lookup(longer.as_bytes(), "DEMO_DISC").is_empty());
    }

    #[test]
    fn limits() {
        assert_eq!(lookup(&row().repeat(32), "DEMO_DISC").len(), 32);
        assert!(lookup(&row().repeat(33), "DEMO_DISC").is_empty());
        let mut long = row();
        long.extend(std::iter::repeat(b'x').take(MAX_LINE + 1));
        assert!(lookup(&long, "DEMO_DISC").is_empty());
        let disabled = String::from_utf8(row()).unwrap().replace("| U |", "| D |");
        assert!(lookup(disabled.as_bytes(), "DEMO_DISC").is_empty());
        let mut nul = row();
        nul.insert(60, 0);
        assert!(lookup(&nul, "DEMO_DISC").is_empty());
        let short = b"0x1234 = DEMO_DISC | U | simulated\n";
        assert!(lookup(short, "DEMO_DISC").is_empty());
    }

    #[test]
    fn packets() {
        let mut packet = vec![0u8; 4];
        packet.extend_from_slice(&[71, 0, 0, 16]);
        packet.extend_from_slice(&[0u8; 184]);
        assert!(transport(&packet.repeat(32)));
        assert!(!transport(&packet.repeat(31)));
        let mut broken = packet.repeat(31);
        broken.extend_from_slice(&[0u8; 192]);
        assert!(!transport(&broken));
    }

    #[test]
    fn identifier() {
        assert_eq!(&sha1_hex(b"abc"), b"a9993e364706816aba3e25717850c26c9cd0d89d");
        assert_eq!(&sha1_hex(b""), b"da39a3ee5e6b4b0d3255bfef95601890afd80709");
        assert_eq!(&sha1_hex(&[b'a'; 1000]), b"291e9a6c66994949b57ba5e650361e98fc36b1ba");
    }

    #[test]
    fn drive_root() {
        assert_eq!(disc_root("E:"), PathBuf::from("E:\\"));
        assert_eq!(disc_root("E:/"), PathBuf::from("E:/"));
        assert_eq!(disc_root("C:/Discs/Demo"), PathBuf::from("C:/Discs/Demo"));
    }

    #[test]
    fn reject_duplicate_sample_and_links() {
        let base = std::env::temp_dir().join(format!("vlccraft-disc-match-test-{}", std::process::id()));
        let _ = fs::remove_dir_all(&base);
        let stream = base.join("BDMV").join("STREAM");
        fs::create_dir_all(&stream).unwrap();
        let outside = base.join("outside");
        let mut protected = vec![0u8; UNIT];
        protected.extend(std::iter::repeat(b'X').take(UNIT));
        fs::write(&outside, &protected).unwrap();
        #[cfg(unix)]
        let linked = std::os::unix::fs::symlink(&outside, stream.join("00000.m2ts")).is_ok();
        #[cfg(windows)]
        let linked = std::os::windows::fs::symlink_file(&outside, stream.join("00000.m2ts")).is_ok();
        let _ = linked; // Creating links can need a privilege. The rest still applies.
        fs::write(stream.join("00001.m2ts"), vec![0u8; UNIT * 4]).unwrap();
        fs::write(stream.join("notes.m2ts"), protected.repeat(9)).unwrap();
        assert!(samples(&base).is_empty());
        fs::write(stream.join("00002.M2TS"), protected.repeat(3)).unwrap();
        assert_eq!(samples(&base).len(), 2);
        fs::remove_dir_all(&base).unwrap();
    }
}
