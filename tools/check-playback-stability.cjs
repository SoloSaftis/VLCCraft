#!/usr/bin/env node
// SPDX-License-Identifier: GPL-2.0-or-later
// Stability and logic checks of playback, driven through the player's
// remote control (--extraintf=rc --rc-stdio: replies are framed as
// "VLC1 <status> <bytes>", command and argument are separated by a tab).
//
// Usage:
//   node tools/check-playback-stability.cjs --player <vlccraft> --clips <folder>
//        --log <file> [--disc <mrl>] [--disc-film <mrl>] [--film-size <text>]
//        [--capture "<command>"] [--window "<command>"]
//        [--buttons "<command>"] [--arg <player option>]...
//        [--minutes <n>] [--modes <list>]
//        files|question|disc|window|controls|buttons|upscale
//
// --clips      folder with the test files named in CLIPS below
// --disc       disc address for the disc scenario, e.g. bluray:///dev/sr0
// --disc-film  address that starts the main film (default: <disc>?play=main)
// --film-size  text the status must contain while the film plays (default 2160)
// --capture    command run for a screen capture; {pid} and {out} are replaced
// --window     command that changes the player window, for the window
//              scenario; {pid}, {action} (size, maximize, minimize, restore),
//              {w} and {h} are replaced. Built in on Windows. On X11 for
//              example a small script around xdotool or wmctrl.
// --buttons    command that reaches the player's buttons through the
//              desktop's accessibility interface, for the buttons scenario;
//              {pid}, {action} and {name} are replaced. Actions: list
//              (print the name of every enabled button, one per line),
//              press (press the button called {name}; print pressed or
//              missing), dismiss (close open pop-up menus). Built in on
//              Windows (UI Automation). On Linux AT-SPI offers the same.
// --arg        extra option for the player, may be given several times
// --minutes    length of the upscale scenario (default 15)
// --files      only these test files in the upscale scenario, comma separated
// --modes      upscaling modes it cycles through, comma separated (default
//              auto,balanced,quality and on Linux also amd)
//
// Exit status 0 when every check passed. Run with the player closed, and
// with an isolated profile if the scenario changes saved settings.
const {spawn, execSync} = require('node:child_process');
const fs = require('node:fs');
const path = require('node:path');

// What each file has to be. Any content will do; the names are fixed.
const CLIPS = {
    'film1080p24.mp4': '1920x1080, 24 fps, H.264 8-bit, at least 30 s',
    'long1080p24.mp4': '1920x1080, 24 fps, H.264 8-bit, at least 90 s',
    'h264_1920x800.mkv': '1920x800 (another shape than 16:9), H.264 8-bit',
    'hevc10_1080p24.mp4': '1920x1080, HEVC Main 10, SDR',
    'hdr10_1080p24.mp4': '1920x1080, HEVC Main 10, HDR10 (PQ, BT.2020)',
    'film720p24.mp4': '1280x720, 24 fps, H.264 8-bit',
    'mpeg2_1080i25.ts': '1920x1080 interlaced, 25 fps, MPEG-2',
    'film1080p60.mp4': '1920x1080, 60 fps, H.264 8-bit, at least 30 s',
};

const opt = {arg: []};
const rest = process.argv.slice(2);
let which;
while (rest.length) {
    const a = rest.shift();
    if (a === '--arg') opt.arg.push(rest.shift());
    else if (a.startsWith('--')) opt[a.slice(2)] = rest.shift();
    else which = a;
}
if (!opt.player || !opt.clips || !opt.log || !['files', 'question', 'disc', 'window', 'controls', 'buttons', 'upscale'].includes(which)) {
    console.error('usage: --player <exe> --clips <folder> --log <file> [--disc <mrl>] [--capture "<cmd>"] [--arg <option>]... files|question|disc|window|controls|buttons|upscale');
    process.exit(2);
}
const missing = Object.keys(CLIPS).filter(n => !fs.existsSync(path.join(opt.clips, n)));
if (missing.length) {
    missing.forEach(n => console.error('missing clip ' + n + ': ' + CLIPS[n]));
    process.exit(2);
}
if (which === 'window' && !opt.window && process.platform !== 'win32') { console.error('the window scenario needs --window on this system'); process.exit(2); }
if (which === 'buttons' && !opt.buttons && process.platform !== 'win32') { console.error('the buttons scenario needs --buttons on this system'); process.exit(2); }
if (which === 'disc' && !opt.disc) { console.error('the disc scenario needs --disc'); process.exit(2); }

const sleep = ms => new Promise(r => setTimeout(r, ms));
const clip = n => path.join(opt.clips, n);
let child, buf = '', fails = 0, checks = 0;
const start = extra => {
    child = spawn(opt.player, ['--no-one-instance', '--extraintf=rc', '--rc-stdio', '--file-logging', '--logfile=' + opt.log, '-vv',
        ...opt.arg, ...(extra || [])], {stdio: ['pipe', 'pipe', 'ignore']});
    child.stdout.on('data', d => buf += d);
};
const alive = () => child.exitCode === null;
const send = async (line, wait) => {
    if (!alive()) return 'PLAYER GONE';
    buf = ''; child.stdin.write(line + '\n'); await sleep(wait);
    return buf.trim().replace(/\r?\n/g, ' / ').replace(/^VLC1 /, '');
};
// "command argument": the first space becomes the tab the protocol wants.
const ask = (cmd, wait = 500) => send(cmd.replace(' ', '\t'), wait);
const add = f => send('add\t' + f, 800);
const check = (name, ok, detail) => {
    checks++; if (!ok) fails++;
    console.log((ok ? 'ok   ' : 'FAIL ') + name + (detail ? '  [' + String(detail).slice(0, 150) + ']' : ''));
};
const time = async () => { const m = /\/ (\d+)/.exec(await ask('get_time')); return m ? +m[1] : -1; };
const status = async () => (await ask('quality')).replace(/^0 \d+ \/ /, '');
const moves = async (wait = 2000) => { const a = await time(); await sleep(wait); return alive() && (await time()) > a; };
const capture = name => {
    if (!opt.capture) return;
    const out = path.join(opt.clips, name + '.png');
    try { execSync(opt.capture.replace('{pid}', child.pid).replace('{out}', out), {stdio: 'ignore'}); console.log('capture ' + out); }
    catch (e) { console.log('capture failed: ' + name); }
};
// Change the player's window from outside, the way a person or the
// desktop would.
const WIN32 = 'Add-Type -Namespace W -Name U -MemberDefinition \'[DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int c); [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr a, int x, int y, int w, int t, uint f);\'; ' +
    '$h = (Get-Process -Id {pid}).MainWindowHandle; if ($h -eq 0) { exit 3 }; switch ("{action}") { "size" { [W.U]::ShowWindow($h, 9) | Out-Null; [W.U]::SetWindowPos($h, 0, 40, 40, {w}, {h}, 0x14) | Out-Null } ' +
    '"maximize" { [W.U]::ShowWindow($h, 3) | Out-Null } "minimize" { [W.U]::ShowWindow($h, 6) | Out-Null } "restore" { [W.U]::ShowWindow($h, 9) | Out-Null } }';
const windowDo = async (action, w = 0, h = 0, wait = 700) => {
    const fill = s => s.replace(/\{pid\}/g, child.pid).replace(/\{action\}/g, action).replace(/\{w\}/g, w).replace(/\{h\}/g, h);
    try {
        if (opt.window) execSync(fill(opt.window), {stdio: 'ignore'});
        else execSync('powershell -NoProfile -Command -', {input: fill(WIN32), stdio: ['pipe', 'ignore', 'ignore']});
    } catch (e) { return false; }
    await sleep(wait); return true;
};
// The player's buttons, through the accessibility interface.
const UIA = 'Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes; ' +
    'Add-Type -Namespace W -Name P -MemberDefinition \'[DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);\'; ' +
    '$A = [Windows.Automation.AutomationElement]; $S = [Windows.Automation.TreeScope]; ' +
    '$tops = $A::RootElement.FindAll($S::Children, (New-Object Windows.Automation.PropertyCondition ($A::ProcessIdProperty), {pid})); ' +
    '$main = (Get-Process -Id {pid}).MainWindowHandle; ' +
    'function Buttons { foreach ($t in $tops) { $t.FindAll($S::Descendants, [Windows.Automation.Condition]::TrueCondition) | Where-Object { $_.Current.ControlType -eq [Windows.Automation.ControlType]::Button -and $_.Current.IsEnabled -and $_.Current.Name } } } ' +
    'switch ("{action}") { ' +
    '"list" { Buttons | ForEach-Object { $_.Current.Name } | Select-Object -Unique } ' +
    '"press" { $b = Buttons | Where-Object { $_.Current.Name -eq \'{name}\' } | Select-Object -First 1; $p = $null; ' +
    'if ($b -and $b.TryGetCurrentPattern([Windows.Automation.InvokePattern]::Pattern, [ref]$p)) { $j = [powershell]::Create().AddScript({ param($x) $x.Invoke() }).AddArgument($p); $null = $j.BeginInvoke(); Start-Sleep -Milliseconds 1200; "pressed" } else { "missing" } } ' +
    '"dismiss" { foreach ($t in $tops) { $h = [IntPtr]$t.Current.NativeWindowHandle; if ($h -ne $main -and $h -ne 0) { [W.P]::PostMessage($h, 0x100, [IntPtr]0x1B, [IntPtr]0) | Out-Null; [W.P]::PostMessage($h, 0x101, [IntPtr]0x1B, [IntPtr]0) | Out-Null } } } }';
const buttonsDo = (action, name = '') => {
    const fill = s => s.replace(/\{pid\}/g, child.pid).replace(/\{action\}/g, action).replace(/\{name\}/g, name.replace(/'/g, "''"));
    try {
        return (opt.buttons ? execSync(fill(opt.buttons), {encoding: 'utf8', timeout: 60000})
            : execSync('powershell -NoProfile -Command -', {input: fill(UIA), encoding: 'utf8', timeout: 60000, stdio: ['pipe', 'pipe', 'ignore']})).trim();
    } catch (e) { return ''; }
};

// The size the picture is shown at, from the status line ("a×b → c×d").
const shown = async () => { const m = /→ (\d+)×(\d+)/.exec(await status()); return m ? m[1] + 'x' + m[2] : ''; };

const quit = async () => {
    if (alive()) { child.stdin.write('quit\n'); for (let i = 0; i < 30 && alive(); i++) await sleep(500); }
    const code = child.exitCode; if (alive()) child.kill(); return code;
};
const waitFor = async (test, tries, pause) => { for (let i = 0; i < tries; i++) { await sleep(pause); if (await test()) return true; } return false; };

const tests = {
    // Seven kinds of file in a row, then the controls under stress.
    async files() {
        start();
        await sleep(5000);
        const list = ['film1080p24.mp4', 'h264_1920x800.mkv', 'hevc10_1080p24.mp4', 'hdr10_1080p24.mp4', 'film720p24.mp4', 'mpeg2_1080i25.ts', 'film1080p60.mp4'];
        for (const f of list) {
            await add(clip(f)); await sleep(3500);
            const s = await status();
            check('plays ' + f, /status: [^n]/.test(s) && await moves(), s);
        }
        await add(clip('long1080p24.mp4')); await sleep(3000);
        let okSeeks = 0;
        for (let i = 0; i < 25; i++) { await ask('seek ' + ((i * 7) % 60), 250); if (alive()) okSeeks++; }
        await sleep(1500);
        check('25 fast seeks, still playing', okSeeks === 25 && await moves());
        await ask('seek 5'); await sleep(1500);
        await ask('pause'); await sleep(1200); const p1 = await time(); await sleep(1500); const p2 = await time();
        check('pause holds the position', p1 === p2 && p1 >= 0, p1 + ' ' + p2);
        await ask('pause'); await sleep(1000); check('resume moves on', await moves());
        await ask('seek 5'); await sleep(1000);
        await ask('rate 2'); await sleep(2000); const twice = await moves();
        await ask('rate 0.5'); await sleep(2000); await ask('rate 1'); await sleep(1000);
        check('speed 2, 0.5 and back to 1, still playing', twice && await moves(3000));
        await ask('pause'); for (let i = 0; i < 10; i++) await ask('frame', 150); await ask('pause'); await sleep(1000);
        check('10 frame steps, then playing again', await moves());
        await ask('seek 5'); await sleep(1000);
        for (let i = 0; i < 6; i++) await ask('fullscreen', 900);
        check('6 fullscreen toggles, still playing', await moves(), await status());
        for (const m of ['off', 'auto', 'balanced', 'quality', 'auto', 'off', 'quality', 'balanced', 'auto']) await ask('upscale ' + m, 700);
        await sleep(2500);
        check('9 upscaling mode changes, still playing', await moves(), await status());
        for (let i = 0; i < 8; i++) { await ask('stop', 500); await ask('play', 900); }
        await sleep(2500);
        check('8 stop and play cycles, still playing', await moves());
        for (let i = 0; i < 12; i++) await send('add\t' + clip(list[i % list.length]), 350);
        await sleep(4000);
        check('12 quick item switches, still playing', await moves(), await status());
        await ask('seek 100000'); await sleep(3000); check('seek past the end, player still there', alive());
        check('clean exit', (await quit()) === 0);
    },
    // The "too slow" question: appears, goes away with its item, comes
    // again for the next playback, and does not block leaving.
    async question() {
        start(['--fullscreen']);
        await sleep(5000);
        await ask('upscale auto'); await add(clip('film1080p60.mp4'));
        const pending = async () => /question: pending/.test(await status());
        const asked = await waitFor(pending, 25, 1000);
        check('question appears on 1080p60', asked, await status());
        if (!asked) console.log('     no question on this machine: the upscaler kept up, the next checks do not apply');
        await add(clip('film720p24.mp4')); await sleep(5000);
        const s = await status();
        check('switching item with the question open', /question: none/.test(s) && await moves(), s);
        await add(clip('film1080p60.mp4'));
        check('question appears again for the new playback', !asked || await waitFor(pending, 25, 1000));
        check('exit with the question open', (await quit()) === 0);
    },
    // AI upscaling over time: every mode on every kind of eligible file
    // (720p, 1080p, 10-bit, 60 fps, another shape, cropped), shown
    // fullscreen and sampled every 2 s. Upscaling has to stay active, the
    // picture has to move and few frames may be lost. A "too slow"
    // question is answered "keep" and counted.
    async upscale() {
        const minutes = +opt.minutes || 15;
        const modes = (opt.modes || 'auto,balanced,quality' + (process.platform === 'linux' ? ',amd' : '')).split(',');
        const files = [['film720p24.mp4'], ['film1080p24.mp4'], ['hevc10_1080p24.mp4'], ['film1080p60.mp4'],
                       ['h264_1920x800.mkv'], ['long1080p24.mp4', '4:3']];
        const only = opt.files ? opt.files.split(',') : null;
        const combos = files.filter(f => !only || only.includes(f[0])).flatMap(f => modes.map(m => [m, ...f]));
        const segment = Math.max(20000, minutes * 60000 / combos.length);
        const end = Date.now() + minutes * 60000;
        const total = Object.fromEntries(modes.map(m => [m, {segments: 0, samples: 0, active: 0, engines: new Set(),
            displayed: 0, lost: 0, questions: 0, stuck: 0, standard: 0}]));
        // On Linux LiveActionSR does not take cropped video (only the AMD
        // bridge does): those segments must play with standard scaling.
        const standardOnly = (mode, crop) => crop && process.platform === 'linux' && ['balanced', 'quality'].includes(mode);
        const counter = (text, name) => +((new RegExp(name + ' *: *(\\d+)').exec(text) || [])[1] || 0);
        start(['--fullscreen']);
        await sleep(5000);
        await ask('loop on');
        // Every combination once, then more rounds until the time is up.
        for (let i = 0; (i < combos.length || Date.now() < end) && alive(); i++) {
            const [mode, f, crop] = combos[i % combos.length], t = total[mode], begun = Date.now();
            await add(clip(f)); await ask('upscale ' + mode, 800);
            if (crop) await ask('vcrop ' + crop, 800);
            await sleep(4000);
            const stop = begun + segment - 1500;
            let last = await time();
            const seen = {};
            while (Date.now() < stop && alive()) {
                await sleep(2000);
                const st = await status(), now = await time();
                const m = /\|([^|]*)\|(standard|active|fallback)/.exec(st);
                if (standardOnly(mode, crop)) t.standard++;
                else {
                    t.samples++;
                    if (m && m[2] === 'active') { t.active++; t.engines.add(m[1]); }
                }
                const key = m ? (m[1] || '-') + ' ' + m[2] : 'no status';
                seen[key] = (seen[key] || 0) + 1;
                if (/question: pending/.test(st)) { t.questions++; await ask('upscale keep', 800); }
                // A looping clip may start over; only a frozen clock counts.
                if (now === last) t.stuck++;
                last = now;
            }
            const stats = await ask('stats', 800);
            t.displayed += counter(stats, 'frames displayed'); t.lost += counter(stats, 'frames lost');
            t.segments++;
            console.log(`     ${mode} ${f}${crop ? ' crop ' + crop : ''}: ${Object.entries(seen).map(([k, v]) => v + '× ' + k).join(', ')}`);
            if (crop) await ask('vcrop 16:9', 800);
        }
        for (const [mode, t] of Object.entries(total)) {
            const active = t.samples ? t.active / t.samples : 0, lost = t.displayed ? t.lost / t.displayed : 1;
            const info = `${t.segments} segments, active ${(100 * active).toFixed(1)}% of ${t.samples} samples (${[...t.engines].join(', ')}), ` +
                `${t.lost} of ${t.displayed} frames lost, ${t.questions} questions, ${t.stuck} frozen samples` +
                (t.standard ? `, ${t.standard} samples of cropped video with standard scaling as expected` : '');
            check(`upscale ${mode}: stays active, playback moves`, t.segments > 0 && active >= 0.9 && t.stuck <= 1, info);
            check(`upscale ${mode}: at most 1% of frames lost`, lost <= 0.01, info);
        }
        check('clean exit', (await quit()) === 0);
    },
    // Disc menu, file, main film, file: nothing of the disc may stay on
    // screen. Look at the captures; the checks only prove playback goes on.
    async disc() {
        start();
        await sleep(5000);
        await add(opt.disc);
        const menu = await waitFor(async () => /Menu/i.test(await ask('get_title')), 30, 3000);
        check('disc reaches its menu', menu, await ask('get_title'));
        await sleep(8000); capture('stability-disc-menu');
        await add(clip('h264_1920x800.mkv')); await sleep(7000);
        capture('stability-file-after-menu');
        check('file plays after the disc menu', await moves(), await status());
        await add(opt['disc-film'] || opt.disc + '?play=main');
        const size = opt['film-size'] || '2160';
        const film = await waitFor(async () => (await status()).includes(size) && (await time()) > 0, 30, 3000);
        check('disc main film plays after a file', film, await status());
        const d1 = await time(); await ask('seek ' + (d1 + 600), 6000); await sleep(4000); const d2 = await time();
        check('seek 10 minutes ahead on the disc', d2 >= d1 + 590, d1 + ' -> ' + d2);
        await ask('chapter_n', 5000);
        // A UHD disc can take a while to settle on the new chapter.
        check('next chapter on the disc, still playing', await waitFor(() => moves(2500), 8, 500), 't ' + await time());
        await add(clip('film720p24.mp4')); await sleep(7000);
        capture('stability-file-after-film');
        check('file plays after the disc film', await moves(), await status());
        check('clean exit', (await quit()) === 0);
    },
    // Window size changes, maximize, minimize and fullscreen during
    // playback, while paused, with upscaling on, and across an item change.
    async window() {
        start();
        await sleep(5000);
        await add(clip('long1080p24.mp4')); await sleep(3500);
        const sizes = [[1280, 720], [800, 450], [1600, 900], [640, 900], [1900, 500], [1024, 768], [480, 270], [1440, 810]];
        const first = await windowDo('size', 1280, 720, 1500);
        check('the window command works', first);
        if (!first) { check('clean exit', (await quit()) === 0); return; }
        const seen = new Set();
        for (const [w, h] of sizes) { await windowDo('size', w, h, 1200); seen.add(await shown()); }
        check('picture size follows 8 window sizes', seen.size >= 6 && !seen.has(''), [...seen].join(' '));
        check('still playing after the sizes', await moves());
        await ask('seek 5');
        for (let i = 0; i < 30; i++) await windowDo('size', 500 + (i * 137) % 1100, 300 + (i * 89) % 600, 60);
        await sleep(1500);
        check('30 size changes in a row, still playing', await moves(), await shown());
        await windowDo('maximize', 0, 0, 1500); const big = await shown();
        await windowDo('restore', 0, 0, 1500); const small = await shown();
        check('maximize and restore change the picture size', big && small && big !== small && await moves(), big + ' / ' + small);
        await ask('seek 5', 1500); const before = await time();
        await windowDo('minimize', 0, 0, 4000); await windowDo('restore', 0, 0, 2000);
        check('playback goes on while minimized', (await time()) >= before + 4 && await moves(), before + ' -> ' + await time());
        await ask('pause'); await sleep(800); const held = await time();
        for (const [w, h] of sizes) await windowDo('size', w, h, 300);
        await windowDo('maximize', 0, 0, 800); await windowDo('restore', 0, 0, 800);
        check('paused: position holds through size changes', (await time()) === held, held + ' ' + await time());
        await ask('pause'); await sleep(800); check('resume after resizing while paused', await moves());
        await ask('seek 5');
        for (let i = 0; i < 4; i++) { await ask('fullscreen', 1000); await windowDo('size', 900 + i * 100, 600, 500); }
        await ask('fullscreen', 1200); const full = await shown(); await ask('fullscreen', 1200); const back = await shown();
        check('fullscreen mixed with size changes', full !== back && await moves(), full + ' / ' + back);
        await ask('seek 5'); await ask('upscale auto', 1500);
        for (const [w, h] of sizes) await windowDo('size', w, h, 900);
        await windowDo('maximize', 0, 0, 2500);
        check('size changes with upscaling on, still playing', await moves(), await status());
        await windowDo('restore', 0, 0, 800); await windowDo('size', 1000, 560, 800);
        await add(clip('h264_1920x800.mkv')); await windowDo('size', 1300, 900, 300); await windowDo('size', 700, 700, 300); await sleep(4000);
        check('size changes while another item opens', await moves(), await status());
        await ask('upscale off');
        check('clean exit', (await quit()) === 0);
    },
    // Every playback command of the remote control, one after another.
    async controls() {
        start();
        await sleep(5000);
        await add(clip('long1080p24.mp4')); await send('enqueue\t' + clip('film720p24.mp4'), 500); await send('enqueue\t' + clip('h264_1920x800.mkv'), 500);
        await sleep(3500);
        check('first item plays', await moves());
        const refused = [];
        const run = async (cmd, wait = 600) => { const r = await ask(cmd, wait); if (!/^0\b/.test(r)) refused.push(cmd + ' -> ' + r.slice(0, 40)); return r; };
        for (const c of ['volume 200', 'volup 2', 'voldown 2', 'volume', 'adev', 'achan', 'atrack', 'vtrack', 'strack',
            'get_length', 'get_time', 'is_playing', 'status', 'stats', 'info', 'playlist'])
            await run(c);
        check('volume, tracks and information commands answer', alive() && !refused.length, refused.join('; '));
        refused.length = 0;
        for (const c of ['faster', 'faster', 'slower', 'slower', 'slower', 'normal', 'fastforward', 'rewind', 'rate 1.5', 'rate 1'])
            await run(c, 900);
        check('speed commands, still playing', !refused.length && await moves(), refused.join('; '));
        refused.length = 0;
        for (const c of ['vratio 16:9', 'vratio 4:3', 'vratio', 'vcrop 16:10', 'vcrop', 'vzoom 2', 'vzoom 0.5', 'vzoom 1', 'fullscreen', 'f', 'fs on', 'fs off'])
            await run(c, 900);
        await send('vratio\t', 600); await send('vcrop\t', 600);
        check('aspect, crop, zoom and fullscreen commands, still playing', !refused.length && await moves(), refused.join('; '));
        refused.length = 0;
        for (const c of ['repeat on', 'repeat off', 'loop on', 'loop off', 'random on', 'random off'])
            await run(c);
        const a = await ask('status');
        await run('next', 3500); const b = await ask('status'); const afterNext = await moves();
        await run('next', 3500); await run('prev', 3500); const afterPrev = await moves();
        await run('goto 1', 3500);
        check('repeat, loop, random, next, previous and goto', !refused.length && a !== b && afterNext && afterPrev && await moves(), refused.join('; '));
        refused.length = 0;
        await add(clip('long1080p24.mp4')); await sleep(3000);
        await run('pause', 900); await run('frame', 300); await run('frame', 300); await run('pause', 900);
        await run('seek 20', 1500); const at = await time();
        check('pause, frame and seek', !refused.length && at >= 19 && at <= 24 && await moves(), 't ' + at);
        refused.length = 0;
        await run('stop', 1200); const stopped = await ask('is_playing'); await run('play', 3000);
        check('stop and play', !refused.length && /\/ 0/.test(stopped) && await moves(), stopped);
        refused.length = 0;
        await run('upscale off'); await run('quality');
        check('upscaling commands answer', !refused.length);
        await ask('clear', 1500);
        check('clear empties the playlist, player still there', alive());
        check('clean exit', (await quit()) === 0);
    },
    // Press every button the window offers while a film plays, each of
    // them twice (most are switches), and close any menu that opens.
    async buttons() {
        start(['--no-fullscreen']);
        await sleep(5000);
        await add(clip('long1080p24.mp4')); await send('enqueue\t' + clip('film720p24.mp4'), 500); await send('enqueue\t' + clip('h264_1920x800.mkv'), 500);
        await sleep(4000);
        const skip = /^(close|minimi[sz]e|maximi[sz]e|restore|quit)/i;   // leave the window itself alone
        const names = buttonsDo('list').split(/\r?\n/).map(s => s.trim()).filter(s => s && !skip.test(s));
        check('the window offers buttons', names.length >= 5, names.length + ': ' + names.join(', '));
        const bad = [], gone = [];
        for (const name of names) {
            for (let round = 0; round < 2 && alive(); round++) {
                const r = buttonsDo('press', name);
                if (r !== 'pressed') { if (!round) gone.push(name); break; }
                await sleep(700);
                buttonsDo('dismiss'); await sleep(400);
                if (!alive() || !/^0\b/.test(await ask('is_playing', 400))) { bad.push(name); break; }
            }
            console.log('     ' + name + (bad.includes(name) ? ': PLAYER DID NOT ANSWER' : gone.includes(name) ? ': not there any more' : ': pressed'));
            if (!alive()) break;
        }
        check('every button pressed twice, player answers after each', alive() && !bad.length, bad.join(', '));
        check('buttons still found when their turn came', gone.length <= names.length / 4, gone.join(', '));
        if (alive()) { buttonsDo('dismiss'); await ask('stop', 1000); await send('add\t' + clip('long1080p24.mp4'), 3500); }
        check('a film plays after all buttons', await moves(), await status());
        const again = buttonsDo('list').split(/\r?\n/).filter(s => s.trim()).length;
        check('the buttons are still there', again >= 5, String(again));
        check('clean exit', (await quit()) === 0);
    },
};

(async () => {
    await tests[which]();
    await sleep(500);
    const text = fs.existsSync(opt.log) ? fs.readFileSync(opt.log, 'utf8') : '';
    const count = re => (text.match(re) || []).length;
    console.log('log: revision ' + ((/revision (\S+)/.exec(text) || [])[1]) + ', error lines ' + count(/ error: /g) +
        ', late pictures ' + count(/picture is too late/g) + ', deadlock lines ' + count(/deadlock/g));
    [...new Set((text.match(/^.* error: .*$/gm) || []).map(l => l.slice(0, 140)))].slice(0, 10).forEach(l => console.log('   ' + l));
    console.log(which + ': ' + (checks - fails) + ' of ' + checks + ' checks passed');
    process.exit(fails ? 1 : 0);
})();
