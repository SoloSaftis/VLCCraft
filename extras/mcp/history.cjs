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

function history(limit) {
    if (process.platform !== 'win32' || !process.env.LOCALAPPDATA)
        throw Error('Cross-session diagnostics require a Windows player build');
    const file = path.join(process.env.LOCALAPPDATA,'VLCCraft-playback-v1.bin');
    const size = 8 + 128 * 128;
    if (!fs.existsSync(file)) return [];
    if (!fs.lstatSync(file).isFile()) throw Error('Invalid diagnostic file');
    const fd = fs.openSync(file, 'r');
    try {
        if (fs.fstatSync(fd).size !== size) throw Error('Unknown diagnostic format');
        const a = Buffer.alloc(size), b = Buffer.alloc(size);
        for (const buf of [a,b])
            if (fs.readSync(fd,buf,0,size,0) !== size) throw Error('Short diagnostics read');
        const results = [];
        for (let pos=8; pos<size; pos+=128) {
            const seq = a.readBigUInt64LE(pos);
            if (!seq || seq % 2n || seq !== b.readBigUInt64LE(pos)) continue;
            const row = Object.fromEntries(fields.map((key,i) =>
                [key, Number(a.readBigUInt64LE(pos + i*8))]));
            row.state = states[row.state] ?? 'unknown';
            row.closed = Boolean(row.closed);
            row.ageMs = Date.now()-row.updatedMs;
            delete row.sequence;
            results.push(row);
        }
        return results.sort((a,b) => b.session-a.session).slice(0,limit).map(row=>reconcile(row));
    } finally { fs.closeSync(fd); }
}
module.exports = {history, reconcile};
