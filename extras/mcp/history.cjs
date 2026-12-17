// SPDX-License-Identifier: GPL-2.0-or-later
const fs = require('node:fs');
const path = require('node:path');
const fields = ['sequence','session','pid','startedMs','updatedMs','state','error',
    'decoded','displayed','late','dropped','audioPlayed','audioLost','corrupt','discontinuities','closed'];
const states = ['stopped','starting','playing','paused','stopping'];

// A process may exit before the input destructor publishes its final row.
// Never rewrite the ring or infer a clean stop from an old timestamp.
function reconcile(row, probe = process.kill) {
    if (row.closed || !Number.isInteger(row.pid) || row.pid <= 0 || row.pid > 0x7fffffff)
        return row;
    try {
        probe(row.pid, 0);
    } catch (err) {
        if (err.code === 'ESRCH')
            return {...row, closed:true, state:'interrupted', lastState:row.state};
    }
    return row;
}

// See src/linux/playback_monitor.h. Zero means unavailable except where the
// native API uses it as an ordinary value (delay, buffering, counters).
function linuxDetails(buf, pos) {
    const word = i => Number(buf.readBigInt64LE(pos + i*8));
    const code = (i, names) => names[word(i)-1] ?? null;
    const dimensions = i => word(i) && word(i+1) ? [word(i),word(i+1)] : null;
    const hdr = ['SDR','HDR10','HDR10+','HDR PQ','Dolby Vision','HLG','HDR'];
    return {
        decoderSurface:code(16,['system memory','VA-API','VDPAU','DXVA2','D3D11VA',
            'Android','NVDEC','CVPX','MMAL','GStreamer']),
        renderer:code(17,['pl','gl','gles2','xcb_x11','xcb_xv','wayland_shm',
            'dummy','kms','yuv','vmem','libplacebo','opengl']),
        videoDriftUs:word(18)||null, frameIntervalUs:word(19)||null,
        hdrSource:code(20,hdr), hdrSurface:code(21,hdr),
        scaleState:code(22,['standard','starting','active','fallback']),
        upscaler:code(23,['LiveActionSR','LiveActionSR Quality','LiveActionSR Balanced','LiveActionSR Performance','AMD VideoSR']),
        source:dimensions(24), output:dimensions(26), intermediate:dimensions(28),
        audioDriftUs:word(30)||null, audioBackend:code(31,['PipeWire','ALSA']),
        audioFormat:code(32,['F32','F64','S32','S16','U8','AC3','EAC3','DTS','TRUEHD','DTSHD']),
        channels:word(33)||null, sampleRate:word(34)||null, audioDelayUs:word(35),
        bufferPercent:word(36)/10, positionUs:word(37),
        systemGpu:[38,39].flatMap(i=>gpuSample(buf.readBigUInt64LE(pos+i*8)))
    };
}

// Device-wide load at the last statistics update. This includes other apps.
function gpuSample(value) {
    const card=Number(value & 255n)-1;
    if (card<0) return [];
    const busy=Number((value>>8n) & 255n)-1;
    const bytes=shift=>{
        const units=Number((value>>shift) & 0xffffffn)-1;
        return units<0 ? null : units*65536;
    };
    return [{card:'card'+card,busyPercent:busy<0 ? null : busy,
        vramUsedBytes:bytes(16n),vramTotalBytes:bytes(40n)}];
}

function checkPrivate(stat) {
    if (stat.uid !== process.geteuid() || (stat.mode & 0o077))
        throw Error('Diagnostics require a private runtime directory and file');
}

function openHistory() {
    if (process.platform === 'win32' && process.env.LOCALAPPDATA) {
        const file = path.join(process.env.LOCALAPPDATA,'VLCCraft-playback-v1.bin');
        if (!fs.lstatSync(file).isFile()) throw Error('Invalid diagnostic file');
        return fs.openSync(file,'r');
    }
    const dir=process.env.XDG_RUNTIME_DIR;
    if (process.platform !== 'linux' || !dir || !path.isAbsolute(dir))
        throw Error('Diagnostics require Windows LOCALAPPDATA or Linux XDG_RUNTIME_DIR');
    const {O_RDONLY,O_DIRECTORY,O_NOFOLLOW,O_NONBLOCK}=fs.constants;
    const root = fs.openSync(dir,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);
    try {
        checkPrivate(fs.fstatSync(root));
        return fs.openSync('/proc/self/fd/'+root+'/VLCCraft-playback-v2.bin',O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    } finally { fs.closeSync(root); }
}

function history(limit=128) {
    if (process.env.VLCCRAFT_NO_DIAGNOSTICS) return [];
    const linux = process.platform === 'linux';
    const stride = linux ? 40*8 : 16*8;
    const size = 8 + 128 * stride;
    let fd;
    try { fd=openHistory(); } catch (err) {
        if (err.code === 'ENOENT') return [];
        throw err;
    }
    try {
        const stat=fs.fstatSync(fd);
        if (linux) checkPrivate(stat);
        if (!stat.isFile() || stat.nlink!==1 || stat.size!==size)
            throw Error('Unknown diagnostic format');
        const a = Buffer.alloc(size), b = Buffer.alloc(size);
        for (const buf of [a,b])
            if (fs.readSync(fd,buf,0,size,0) !== size) throw Error('Short diagnostics read');
        const results = [];
        for (let pos=8; pos<size; pos+=stride) {
            const seq = a.readBigUInt64LE(pos);
            if (!seq || seq % 2n || seq !== b.readBigUInt64LE(pos) ||
                !a.subarray(pos,pos+stride).equals(b.subarray(pos,pos+stride))) continue;
            const row = Object.fromEntries(fields.map((key,i) =>
                [key, Number(a.readBigUInt64LE(pos + i*8))]));
            row.state = states[row.state] ?? 'unknown';
            row.closed = Boolean(row.closed);
            row.ageMs = Date.now()-row.updatedMs;
            delete row.sequence;
            if (linux) Object.assign(row,linuxDetails(a,pos));
            results.push(row);
        }
        const latest=results.sort((a,b) => b.session-a.session).slice(0,limit).map(row=>reconcile(row));
        return latest;
    } finally { fs.closeSync(fd); }
}

function watchRow(row,prev) {
    const delta = {};
    const same = prev?.pid===row.pid && prev.startedMs===row.startedMs;
    if (same) for (const key of ['decoded','displayed','late','dropped','audioPlayed','audioLost','corrupt','discontinuities'])
        delta[key] = row[key]-prev[key];
    const elapsedMs = same ? row.updatedMs-prev.updatedMs : null;
    return {...row,newSession:!same,updated:elapsedMs!==0,delta,elapsedMs,
        displayedFps:elapsedMs>0 && delta.displayed>=0 ? delta.displayed*1000/elapsedMs : null,
        possibleStall:elapsedMs===0 && row.ageMs>=5000 && row.state==='playing' && !row.closed};
}
module.exports = {history, reconcile, watchRow};
