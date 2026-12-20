// SPDX-License-Identifier: GPL-2.0-or-later
//! A deliberately IO-free guest runtime. All guest effects are JSON messages
//! returned to the authenticated parent; there are no WASI imports or secrets.
use wasmtime::error::{bail, Context, Result};
use serde_json::{json, Value};
use std::io::{self, BufRead, Read, Write};
use sha2::{Digest, Sha256};
use wasmtime::{Caller, Config, Engine, Linker, Memory, Module, Store, StoreLimits, StoreLimitsBuilder, TypedFunc};

const MAX_MESSAGE: usize = 1024 * 1024;
const MAX_MODULE: usize = 16 * 1024 * 1024;
// Compiled native code is larger than the Wasm module it comes from.
const MAX_PRECOMPILED: usize = 128 * 1024 * 1024;
const MAX_MEMORY: usize = 64 * 1024 * 1024;
const MAX_OUTGOING: usize = 64;
const OUTPUT_ENVELOPE_BYTES: usize = br#"{"type":"messages","messages":[]}"#.len();
const DISPATCH_FUEL: u64 = 10_000_000;

struct State {
    limits: StoreLimits,
    messages: Vec<Value>,
    bytes: usize,
}

struct Runtime {
    store: Store<State>,
    memory: Memory,
    alloc: TypedFunc<i32, i32>,
    dealloc: TypedFunc<(i32, i32), ()>,
    dispatch: TypedFunc<(i32, i32), ()>,
}

// One engine configuration for compiling, precompiling and loading. Wasmtime
// refuses precompiled code from a different version or configuration.
fn engine() -> Result<Engine> {
    let mut config = Config::new();
    config.consume_fuel(true);
    config.max_wasm_stack(512 * 1024);
    config.wasm_multi_memory(false);
    // A small reservation also makes worker virtual-memory use predictable.
    config.memory_reservation(MAX_MEMORY as u64);
    Engine::new(&config)
}

impl Runtime {
    fn new(bytes: &[u8]) -> Result<Self> {
        if bytes.len() > MAX_MODULE { bail!("module exceeds size limit"); }
        let engine = engine()?;
        let module = Module::from_binary(&engine, bytes).context("invalid portable Wasm")?;
        Self::with_module(engine, module)
    }

    // The host made this file with --precompile, before any guest code ran,
    // and supplies its SHA-256. A different file is not loaded.
    fn precompiled(bytes: &[u8], expected: &str) -> Result<Self> {
        if bytes.len() > MAX_PRECOMPILED { bail!("precompiled module exceeds size limit"); }
        let digest: String = Sha256::digest(bytes).iter().map(|byte| format!("{byte:02x}")).collect();
        if digest != expected { bail!("precompiled module digest mismatch"); }
        let engine = engine()?;
        // SAFETY: the digest binds these bytes to the host's own precompile
        // output, and Wasmtime checks the version and configuration.
        let module = unsafe { Module::deserialize(&engine, bytes) }.context("incompatible precompiled module")?;
        Self::with_module(engine, module)
    }

    fn with_module(engine: Engine, module: Module) -> Result<Self> {
        for import in module.imports() {
            if import.module() != "hakone" || import.name() != "host_send" {
                bail!("unsupported module import");
            }
        }
        let state = State {
            limits: StoreLimitsBuilder::new().memory_size(MAX_MEMORY)
                .instances(1).memories(1).tables(1).table_elements(16384)
                .trap_on_grow_failure(true).build(),
            messages: Vec::new(), bytes: OUTPUT_ENVELOPE_BYTES,
        };
        let mut store = Store::new(&engine, state);
        store.limiter(|state| &mut state.limits);
        store.set_fuel(DISPATCH_FUEL)?;
        let mut linker = Linker::new(&engine);
        linker.func_wrap("hakone", "host_send", |mut caller: Caller<'_, State>, ptr: i32, len: i32| -> Result<i32> {
            let len = usize::try_from(len).context("invalid message length")?;
            let separator = usize::from(!caller.data().messages.is_empty());
            if len > MAX_MESSAGE || caller.data().messages.len() >= MAX_OUTGOING {
                bail!("outgoing message quota exceeded");
            }
            let memory = caller.get_export("memory").and_then(|e| e.into_memory())
                .context("guest memory is unavailable")?;
            let start = ptr as u32 as usize;
            let end = start.checked_add(len).context("invalid message range")?;
            let data = memory.data(&caller).get(start..end).context("message outside guest memory")?;
            let message: Value = serde_json::from_slice(data).context("invalid outgoing JSON")?;
            if !message.is_object() { bail!("outgoing message must be an object"); }
            // JSON number normalization can increase the final encoded size.
            let encoded = serde_json::to_vec(&message)?.len();
            if caller.data().bytes.checked_add(encoded).and_then(|n| n.checked_add(separator)).is_none_or(|n| n > MAX_MESSAGE) {
                bail!("outgoing message quota exceeded");
            }
            caller.data_mut().messages.push(message);
            caller.data_mut().bytes += encoded + separator;
            Ok(0)
        })?;
        let instance = linker.instantiate(&mut store, &module).context("cannot instantiate guest")?;
        // Start functions may not emit host calls before an invocation exists.
        if !store.data().messages.is_empty() { bail!("module emitted messages during instantiation"); }
        let memory = instance.get_memory(&mut store, "memory").context("missing guest memory")?;
        let alloc = instance.get_typed_func::<i32, i32>(&mut store, "hakone_alloc")?;
        let dealloc = instance.get_typed_func::<(i32, i32), ()>(&mut store, "hakone_dealloc")?;
        let dispatch = instance.get_typed_func::<(i32, i32), ()>(&mut store, "hakone_dispatch")?;
        Ok(Self { store, memory, alloc, dealloc, dispatch })
    }

    fn dispatch(&mut self, message: &Value) -> Result<Vec<Value>> {
        if !message.is_object() { bail!("dispatch input must be an object"); }
        let bytes = serde_json::to_vec(message)?;
        if bytes.len() > MAX_MESSAGE { bail!("incoming message quota exceeded"); }
        self.store.set_fuel(DISPATCH_FUEL)?;
        self.store.data_mut().messages.clear();
        self.store.data_mut().bytes = OUTPUT_ENVELOPE_BYTES;
        let len = i32::try_from(bytes.len())?;
        let ptr = self.alloc.call(&mut self.store, len).context("guest allocation failed")?;
        self.memory.write(&mut self.store, ptr as u32 as usize, &bytes)
            .context("guest allocation outside memory")?;
        self.dispatch.call(&mut self.store, (ptr, len)).context("guest dispatch failed")?;
        self.dealloc.call(&mut self.store, (ptr, len)).context("guest deallocation failed")?;
        Ok(std::mem::take(&mut self.store.data_mut().messages))
    }
}

// Guest imports remain the primary security boundary. Linux additionally denies
// new file/network/process access after the module has been loaded and compiled.
// Only the inherited parent pipes are used after this point.
#[cfg(target_os = "linux")]
fn restrict_process() -> Result<()> {
    #[cfg(target_arch = "x86_64")]
    const ARCH: u32 = 0xc000003e;
    #[cfg(target_arch = "aarch64")]
    const ARCH: u32 = 0xc00000b7;
    #[cfg(not(any(target_arch = "x86_64", target_arch = "aarch64")))]
    { bail!("worker OS sandbox is not implemented for this Linux architecture"); }
    #[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
    {
        fn instruction(code: u16, jt: u8, jf: u8, k: u32) -> libc::sock_filter {
            libc::sock_filter { code, jt, jf, k }
        }
        let mut filter = vec![
            instruction(0x20, 0, 0, 4), // seccomp_data.arch
            instruction(0x15, 1, 0, ARCH),
            instruction(0x06, 0, 0, 0x80000000), // kill wrong architecture
            instruction(0x20, 0, 0, 0), // seccomp_data.nr
        ];
        // Reject socket creation, executable launches and path-based filesystem
        // changes/opens; no guest can obtain an additional IO descriptor.
        let denied = [libc::SYS_socket, libc::SYS_socketpair, libc::SYS_connect,
            libc::SYS_bind, libc::SYS_listen, libc::SYS_accept, libc::SYS_accept4,
            libc::SYS_openat, libc::SYS_execve, libc::SYS_execveat,
            libc::SYS_ptrace, libc::SYS_mount, libc::SYS_unlinkat,
            libc::SYS_renameat, libc::SYS_renameat2, libc::SYS_mkdirat,
            libc::SYS_linkat, libc::SYS_symlinkat, libc::SYS_mknodat];
        for syscall in denied {
            filter.push(instruction(0x15, 0, 1, syscall as u32));
            filter.push(instruction(0x06, 0, 0, 0x00050000 | libc::EPERM as u32));
        }
        #[cfg(target_arch = "x86_64")]
        for syscall in [libc::SYS_open, libc::SYS_creat, libc::SYS_unlink,
            libc::SYS_rename, libc::SYS_mkdir, libc::SYS_link, libc::SYS_symlink] {
            filter.push(instruction(0x15, 0, 1, syscall as u32));
            filter.push(instruction(0x06, 0, 0, 0x00050000 | libc::EPERM as u32));
        }
        filter.push(instruction(0x06, 0, 0, 0x7fff0000)); // allow remaining VM/pipe calls
        let program = libc::sock_fprog { len: filter.len().try_into()?, filter: filter.as_mut_ptr() };
        // SAFETY: the BPF array lives across prctl, which copies it into kernel memory.
        unsafe {
            if libc::prctl(libc::PR_SET_DUMPABLE, 0, 0, 0, 0) != 0
                || libc::prctl(libc::PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0
                || libc::prctl(libc::PR_SET_SECCOMP, 2, &program) != 0 {
                return Err(io::Error::last_os_error()).context("cannot restrict worker");
            }
        }
        Ok(())
    }
}

#[cfg(not(target_os = "linux"))]
fn restrict_process() -> Result<()> {
    // The Wasm import boundary is still enforced. Native host-specific process
    // restrictions are negotiated separately by the parent capability profile.
    Ok(())
}

fn write_message(out: &mut impl Write, message: &Value) -> Result<()> {
    serde_json::to_writer(&mut *out, message)?;
    out.write_all(b"\n")?;
    out.flush()?;
    Ok(())
}

fn read_limited(path: &std::ffi::OsStr, limit: usize) -> Result<Vec<u8>> {
    let file = std::fs::File::open(path).context("cannot read module")?;
    let mut bytes = Vec::new();
    file.take((limit + 1) as u64).read_to_end(&mut bytes)?;
    Ok(bytes)
}

// --precompile <module.wasm> <output>: compile once and write native code. No
// guest code runs. The host checks and keeps the output.
fn precompile(input: &std::ffi::OsStr, output: &std::ffi::OsStr) -> Result<()> {
    let bytes = read_limited(input, MAX_MODULE)?;
    if bytes.len() > MAX_MODULE { bail!("module exceeds size limit"); }
    let engine = engine()?;
    // The same checks as a normal start, so a refused module is not cached.
    let module = Module::from_binary(&engine, &bytes).context("invalid portable Wasm")?;
    drop(Runtime::with_module(engine.clone(), module)?);
    let compiled = engine.precompile_module(&bytes)?;
    std::fs::write(output, compiled).context("cannot write precompiled module")?;
    Ok(())
}

fn run() -> Result<()> {
    let args: Vec<_> = std::env::args_os().collect();
    if args.len() == 4 && args[1] == "--precompile" {
        return precompile(&args[2], &args[3]);
    }
    // --precompiled <file> <sha256> <module.wasm>: load the precompiled file if
    // it matches, else compile the module.
    let precompiled = args.len() == 5 && args[1] == "--precompiled";
    let path = if precompiled { &args[4] } else { args.get(1).context("expected a portable module path")? };
    let cached = if precompiled {
        let expected = args[3].to_str().unwrap_or_default();
        read_limited(&args[2], MAX_PRECOMPILED).ok().and_then(|bytes| Runtime::precompiled(&bytes, expected).ok())
    } else {
        None
    };
    let precompiled_used = cached.is_some();
    let mut runtime = match cached {
        Some(runtime) => runtime,
        None => Runtime::new(&read_limited(path, MAX_MODULE)?)?,
    };
    // Initialize standard streams before applying the OS restrictions.
    let input = io::stdin();
    let output = io::stdout();
    let mut reader = input.lock();
    let mut out = output.lock();
    restrict_process()?;
    // A plain start keeps the original ready message. In precompiled mode the
    // host learns whether the cache was used.
    let ready = if precompiled {
        json!({"type":"ready", "protocol":"wasm-message-v1", "precompiled": precompiled_used})
    } else {
        json!({"type":"ready", "protocol":"wasm-message-v1"})
    };
    write_message(&mut out, &ready)?;
    loop {
        let mut line = Vec::new();
        let count = reader.by_ref().take((MAX_MESSAGE + 2) as u64).read_until(b'\n', &mut line)?;
        if count == 0 { break; }
        if line.len() > MAX_MESSAGE + 1 || !line.ends_with(b"\n") {
            bail!("invalid IPC frame length");
        }
        let message: Value = serde_json::from_slice(&line).context("invalid IPC JSON")?;
        let messages = runtime.dispatch(&message)?;
        write_message(&mut out, &json!({"type":"messages", "messages":messages}))?;
    }
    Ok(())
}

fn main() {
    if run().is_err() {
        // Never forward guest strings, source URLs, paths, or response bodies to logs.
        let _ = writeln!(io::stderr(), "Add-on worker stopped: invalid module, protocol or execution limit.");
        std::process::exit(1);
    }
}
