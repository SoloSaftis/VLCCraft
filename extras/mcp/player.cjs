// SPDX-License-Identifier: GPL-2.0-or-later
const {spawn} = require('node:child_process');
const fs = require('node:fs');
const path = require('node:path');
const {pathToFileURL} = require('node:url');

function local(value) {
    if (!path.isAbsolute(value) || /^[\\/]{2}/.test(value) ||
        /[\x00-\x1f]/.test(value) || value.slice(2).includes(':'))
        throw Error('Expected an absolute local path');
    return value;
}

function mediaURL(file, roots) {
    local(file);
    // Reject out-of-root paths before touching the filesystem, then resolve links.
    const under = (root, name) => {
        const rel = path.relative(root, name);
        return !!rel && !path.isAbsolute(rel) && rel.split(path.sep)[0] !== '..';
    };
    const root = roots.find(r => under(r, file));
    if (!root) throw Error('Media outside VLCCRAFT_MEDIA_ROOTS');
    const resolved = local(fs.realpathSync.native(file));
    if (!under(local(fs.realpathSync.native(root)), resolved) ||
        !/\.(mp4|m4v|mkv|webm|avi|mov|mpeg|mpg|m2ts|ts|ogv|wav|flac|ogg|opus|mp3|m4a|aac|ac3|dts|wma|wmv)$/i.test(resolved) ||
        !fs.statSync(resolved).isFile())
        throw Error('Expected a supported media file inside a permitted folder');
    return pathToFileURL(resolved).href;
}

class Player {
    constructor(executable) {
        this.exe = local(executable);
        this.busy = false;
    }

    async open() {
        if (this.child) return;
        const args = ['--ignore-config','--no-one-instance','--no-media-library',
            '--no-metadata-network-access','--no-qt-privacy-ask','--no-video-title-show',
            '--extraintf=rc','--rc-stdio','--audio','--hw-dec','--bluray-menu','--disc-caching=3000'];
        const cwd = path.dirname(this.exe);
        if (process.platform === 'win32') {
            args.push('--qt-titlebar','--no-qt-video-autoresize','--vout=direct3d11','--d3d11-hdr-mode=auto');
            if (fs.existsSync(path.join(cwd,'bdj-runtime')))
                args.push('--bluray-java-home=' + path.join(cwd,'bdj-runtime'));
        }
        if (process.platform === 'linux') args.push('--vout=pl,any');
        const env = {};
        for (const key of ['SystemRoot','WINDIR','PATH','TEMP','TMP','USERPROFILE','APPDATA','LOCALAPPDATA',
            'VLCCRAFT_NO_DIAGNOSTICS','HOME','DISPLAY','WAYLAND_DISPLAY','XDG_RUNTIME_DIR','XDG_CONFIG_HOME',
            'XDG_DATA_HOME','XDG_CACHE_HOME','PIPEWIRE_RUNTIME_DIR','PULSE_SERVER','DBUS_SESSION_BUS_ADDRESS','LANG','XAUTHORITY'])
            if (process.env[key]) env[key] = process.env[key];
        // SW_HIDE hides Qt's main window but leaves its video tool window visible.
        const child = this.child = spawn(this.exe,args,{cwd,env,stdio:['pipe','pipe','ignore']});
        const fail = () => {
            if (this.child !== child) return;
            this.child = null;
            this.pending?.reject(Error('VLCCraft disconnected. Check the executable and RC plugin version.'));
        };
        child.on('error',fail);
        child.on('exit',fail);
        child.stdin.on('error',fail);
        child.stdout.on('error',fail);
        child.stdout.on('data', chunk => {
            if (this.child !== child) return;
            const p = this.pending;
            if (!p || chunk.length + p.size > 65600) return this.close();
            chunk.copy(p.buffer,p.size);
            p.size += chunk.length;
            const data = p.buffer.subarray(0,p.size);
            const end = data.indexOf(10);
            if (end < 0 && p.size <= 32) return;
            const match = /^VLC1 (-?\d+) (\d+)$/.exec(data.toString('utf8',0,end));
            if (!match || +match[2] > 65536 || data.length > end+1+(+match[2])) return this.close();
            if (data.length === end+1+(+match[2])) {
                const text = data.toString('utf8',end+1);
                if (+match[1]) p.reject(Error(text || 'Player rejected command or media is unavailable'));
                else p.resolve(text || 'Accepted');
            }
        });
        await this.exchange();
    }

    exchange(line) {
        return new Promise((resolve,reject) => {
            const timer = setTimeout(() => this.close(),15000);
            const finish = fn => value => {
                clearTimeout(timer);
                this.pending = null;
                fn(value);
            };
            this.pending = {resolve:finish(resolve), reject:finish(reject),buffer:Buffer.alloc(65600),size:0};
            if (line) this.child.stdin.write(line + '\n');
        });
    }

    async run(words, signal) {
        if (this.busy) throw Error('Player busy. Retry after the current command.');
        if (words.some(w => /[\x00-\x1f]/.test(w)) || Buffer.byteLength(words.join('\t')) > 8191)
            throw Error('Invalid or oversized command');
        this.busy = true;
        try {
            signal?.throwIfAborted();
            if (words[0] === 'quit' && !this.child) return 'Already closed';
            await this.open();
            signal?.throwIfAborted();
            const answer = await this.exchange(words.join('\t'));
            if (words[0] === 'quit') await this.shutdown();
            return answer;
        } finally { this.busy = false; }
    }

    async shutdown() {
        const code = await this.close();
        if (code !== undefined && code !== 0)
            throw Error('VLCCraft did not exit cleanly (exit ' + code + ')');
    }

    close() {
        const child = this.child;
        this.child = null;
        this.pending?.reject(Error('Player timeout or invalid response. Session closed.'));
        if (!child) return;
        // The RC reply acknowledges quit before the native input is destroyed.
        // Keep the transport alive until diagnostics and disc cleanup finish.
        return new Promise(resolve => {
            const timer = setTimeout(() => {
                child.kill();
                resolve('timeout');
            }, 20000);
            child.once('exit', code => {
                clearTimeout(timer);
                resolve(code);
            });
            child.stdin.end();
        });
    }
}
module.exports = {Player, mediaURL, local};
