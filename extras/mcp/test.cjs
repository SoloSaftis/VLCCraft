// SPDX-License-Identifier: GPL-2.0-or-later
const {test} = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const {Client} = require('@modelcontextprotocol/sdk/client/index.js');
const {StdioClientTransport} = require('@modelcontextprotocol/sdk/client/stdio.js');
const {commands,blurayURL,discURL} = require('./server.cjs');
const {mediaURL,Player} = require('./player.cjs');

test('native command and hotkey coverage',()=>{
    const aliases = ['f','fs','longhelp','h','H','?','hotkey'];
    const localOnly = ['intf','logout'];
    const table = new Set();
    for (const file of ['player','playlist','cli']) {
        const src = fs.readFileSync('../../modules/control/cli/'+file+'.c','utf8');
        for (const [,name] of src.matchAll(/\{ "([^"]+)", \w+ \}/g))
            if (![...aliases,...localOnly].includes(name)) table.add(name);
    }
    assert.deepEqual(commands,table);
    const actions = fs.readFileSync('../../src/misc/actions.c','utf8');
    assert.deepEqual(require('./actions.json'),Array.from(actions.matchAll(/^\s*\{ "([^"]+)", ACTIONID_/gm),m=>m[1]));
});

test('Blu-ray movie selection is per item and restricted to an optical drive path',()=>{
    assert.equal(blurayURL('E:'), 'bluray:///E:/');
    assert.equal(blurayURL('E:', 'movie'), 'bluray:///E:/?play=main');
    assert.equal(blurayURL('E:', 'menus'), 'bluray:///E:/');
    assert.equal(blurayURL('/dev/sr0','movie'), 'bluray:///dev/sr0?play=main');
    for (const drive of ['', 'E:/?play=main', '/dev/sr0/../sda', 'E:\nquit', '//server/share'])
        assert.throws(()=>blurayURL(drive,'movie'));
    assert.equal(discURL('E:','dvd'), 'dvd:///E:/');
    assert.equal(discURL('E:','dvd','direct'), 'dvdsimple:///E:/');
    assert.equal(discURL('E:','bluray','direct'), 'bluray:///E:/?play=main');
    assert.equal(discURL('E:','cdda'), 'cdda:///E:/');
    assert.equal(discURL('E:','cdda','direct'), 'cdda:///E:/');
    assert.equal(discURL('E:','vcd'), 'vcd:///E:/');
    assert.equal(discURL('E:','dvda'), 'dvda:///E:/');
    assert.equal(discURL('/dev/sr0','dvd'), 'dvd:///dev/sr0');
    assert.equal(discURL('/dev/sr0','dvd','direct'), 'dvdsimple:///dev/sr0');
    for (const [drive,format,mode] of [['','dvd'],['E:','http'],['E:','dvd','movie'],['E:/x','dvd'],['E:','file'],['//server/share','cdda']])
        assert.throws(()=>discURL(drive,format,mode));
});

test('restrict paths, links and control characters',async t=>{
    const dir = fs.mkdtempSync(path.join(os.tmpdir(),'vlccraft-'));
    const root = path.join(dir,'media');
    fs.mkdirSync(root);
    const file = path.join(root,'demo :opt #1.mp4'.replace(':',''));
    fs.writeFileSync(file,'');
    const link = path.join(root,'link');
    fs.symlinkSync(dir,link,'junction');
    const other = path.join(dir,'outside.mp4');
    fs.writeFileSync(other,'');
    t.after(()=>{fs.unlinkSync(link);fs.unlinkSync(file);fs.unlinkSync(other);fs.rmdirSync(root);fs.rmdirSync(dir);});
    assert.match(mediaURL(file,[root]),/%20opt%20%23/);
    for (const name of [file+'\nquit',other,path.join(link,'outside.mp4'),'https://example.org/a.mp4','//server/share/a.mp4'])
        assert.throws(()=>mediaURL(name,[root]));
    await assert.rejects(new Player(process.execPath).run(['add','x\t:opt']));
});

test('MCP stdio negotiation and denial paths',async t=>{
    const client = new Client({name:'vlccraft-tests',version:'1'});
    const file = process.env.MCP_BUILD || path.join(__dirname,'server.cjs');
    const desktop = {};
    for (const key of ['DISPLAY','XAUTHORITY','WAYLAND_DISPLAY','XDG_RUNTIME_DIR','DBUS_SESSION_BUS_ADDRESS',
        'XDG_CONFIG_HOME','XDG_DATA_HOME','XDG_CACHE_HOME','PIPEWIRE_RUNTIME_DIR','PULSE_SERVER','LOCALAPPDATA'])
        if (process.env[key]) desktop[key]=process.env[key];
    await client.connect(new StdioClientTransport({command:process.execPath,args:[file],
        env:{...desktop,VLCCRAFT_EXE:process.env.VLCCRAFT_EXE || process.execPath,
             VLCCRAFT_MEDIA_ROOTS:process.env.VLCCRAFT_MEDIA_ROOTS || '',VLCCRAFT_ALLOW_WRITES:'0'}}));
    t.after(()=>client.close());
    const call = (name,args={})=>client.callTool({name:'vlccraft_'+name,arguments:args});
    assert.equal((await client.listTools()).tools.length,commands.size+6);
    for (const [name,args] of [['bluray',{mode:'movie\nquit'}],['bluray',{drive:'D:'}],['disc',{format:'http'}],['disc',{format:'dvd',drive:'D:'}],
        ['disc',{format:'dvd'}],['upscale',{mode:'max'}],['upscale',{mode:'auto\nquit'}],['quality',{extra:1}],['add',{file:'smb://example'}],['key',{action:'quit\nplay'}],
        ['key',{action:'snapshot'}],['record',{}],['seek',{percent:true,value:101}],['volume',{value:3}]])
        assert.equal((await call(name,args)).isError,true);
    const run = async (name,args)=>{
        const result = await call(name,args);
        assert.ok(!result.isError,JSON.stringify(result));
        return result.content[0].text;
    };
    assert.equal(JSON.parse(await run('connection')).connected,false);
    if (!process.env.VLCCRAFT_TEST_CLIP) return;
    await run('status');
    assert.equal(JSON.parse(await run('connection')).connected,true);
    await run('add',{file:process.env.VLCCRAFT_TEST_CLIP});
    await new Promise(resolve=>setTimeout(resolve,2500));
    assert.match(await run('playlist'),/playlist/i);
    assert.match(await run('stats'),/frames displayed\s*:\s*[1-9]/);
    let active;
    if (['win32','linux'].includes(process.platform)) {
        const pid = JSON.parse(await run('connection')).pid;
        active = JSON.parse(await run('sessions')).find(s=>s.pid===pid && !s.closed && s.displayed>0);
        assert.ok(active);
        if (process.platform==='linux') {
            assert.ok(active.renderer);
            if (active.renderer==='libplacebo') {
                assert.ok(active.source?.every(n=>n>0));
                assert.ok(active.output?.every(n=>n>0));
            }
            const watched=JSON.parse(await run('watch',{seconds:1})).find(r=>r.session===active.session);
            assert.equal(watched?.pid,pid);
            assert.equal(watched?.possibleStall,false);
        }
    }
    await run('pause');
    await run('seek',{value:1});
    await run('pause');
    await run('vtrack');
    await run('stop');
    await run('quit');
    if (active) {
        const final = JSON.parse(await run('sessions')).find(s=>s.session===active.session);
        assert.equal(final.closed,true);
        assert.equal(final.state,'stopped');
    }
});

test('monitor distinguishes interrupted playback from paused or inaccessible processes',()=>{
    const {reconcile} = require('./history.cjs');
    const row = {pid:123,state:'stopping',closed:false,ageMs:999999};
    const missing = (pid,signal)=>{
        assert.equal(pid,row.pid);
        assert.equal(signal,0);
        throw Object.assign(Error(),{code:'ESRCH'});
    };
    assert.deepEqual(reconcile(row,missing),{...row,state:'interrupted',lastState:'stopping',closed:true});
    assert.equal(reconcile(row,()=>{throw Object.assign(Error(),{code:'EPERM'})}),row);
    const paused = {...row,state:'paused'};
    assert.equal(reconcile(paused,()=>true),paused);
    for (const skipped of [{...row,closed:true},{...row,pid:-1},{...row,pid:0}])
        assert.equal(reconcile(skipped,missing),skipped);
});

test('quit waits for native shutdown and reports abnormal exits',async()=>{
    const {EventEmitter} = require('node:events');
    for (const code of [0,1]) {
        const player = new Player(process.execPath);
        const child = player.child = new EventEmitter();
        let exited = false;
        child.stdin = {end:()=>setImmediate(()=>{exited=true;child.emit('exit',code)})};
        player.exchange = async ()=>'Accepted';
        if (code) await assert.rejects(player.run(['quit']),/exit cleanly/);
        else assert.equal(await player.run(['quit']),'Accepted');
        assert.equal(exited,true);
    }
});

test('Linux numeric ring preserves private measurements and rejects unsafe files',
    {skip:process.platform!=='linux'}, t=>{
    const {history}=require('./history.cjs');
    const root=fs.mkdtempSync(path.join(os.tmpdir(),'vlccraft-history-'));
    const file=path.join(root,'VLCCraft-playback-v2.bin');
    const old={...process.env};
    t.after(()=>{
        for (const k of ['VLCCRAFT_NO_DIAGNOSTICS','XDG_RUNTIME_DIR']) {
            if (k in old) process.env[k]=old[k];
            else delete process.env[k];
        }
        fs.rmSync(root,{recursive:true,force:true});
    });
    process.env.XDG_RUNTIME_DIR=root;
    delete process.env.VLCCRAFT_NO_DIAGNOSTICS;
    assert.deepEqual(history(),[]);
    const ring=Buffer.alloc(8+128*320);
    const set=(slot,word,value)=>ring.writeBigUInt64LE(BigInt.asUintN(64,BigInt(value)),8+slot*320+8*word);
    set(1,0,3); // Interrupted writer.
    set(1,1,129);
    const row=[8,130,process.pid,100,1200,2,0,28,27,2,1,33,0,0,0,0,
        2,1,-1100,16667,3,2,3,2,640,360,1920,1080,1280,720,
        -100,1,1,8,48000,-12000,765,42000];
    row.forEach((v,i)=>set(2,i,v));
    set(2,38,2n | 21n<<8n | 16385n<<16n | 262145n<<40n);
    fs.writeFileSync(file,ring,{mode:0o600});
    const rows=history();
    assert.equal(rows.length,1);
    const r=rows[0];
    assert.equal(r.decoderSurface,'VA-API');
    assert.equal(r.renderer,'pl');
    assert.equal(r.upscaler,'LiveActionSR Quality');
    set(2,23,5);
    fs.writeFileSync(file,ring);
    assert.equal(history()[0].upscaler,'AMD VideoSR');
    assert.deepEqual(r.output,[1920,1080]);
    assert.equal(r.hdrSource,'HDR10+');
    assert.equal(r.hdrSurface,'HDR10');
    assert.equal(r.videoDriftUs,-1100);
    assert.equal(r.audioDriftUs,-100);
    assert.equal(r.frameIntervalUs,16667);
    assert.equal(r.audioBackend,'PipeWire');
    assert.equal(r.audioFormat,'F32');
    assert.equal(r.audioDelayUs,-12000);
    assert.equal(r.bufferPercent,76.5);
    assert.deepEqual(r.systemGpu,[{card:'card1',busyPercent:20,vramUsedBytes:2**30,vramTotalBytes:2**34}]);
    process.env.VLCCRAFT_NO_DIAGNOSTICS='1';
    assert.deepEqual(history(),[]);
    delete process.env.VLCCRAFT_NO_DIAGNOSTICS;
    fs.chmodSync(root,0o755);
    assert.throws(()=>history(),/private/);
    fs.chmodSync(root,0o700);
    fs.chmodSync(file,0o644);
    assert.throws(()=>history(),/private/);
    fs.chmodSync(file,0o600);
    fs.linkSync(file,file+'.link');
    assert.throws(()=>history(),/format/);
    fs.unlinkSync(file+'.link');
    fs.truncateSync(file,128);
    assert.throws(()=>history(),/format/);
    fs.renameSync(file,file+'.link');
    fs.symlinkSync(file+'.link',file);
    assert.throws(()=>history(),{code:'ELOOP'});
});

test('watch computes measured frame rate and flags stale playing sessions only',()=>{
    const {watchRow}=require('./history.cjs');
    const start={pid:333,startedMs:100,updatedMs:500,displayed:12,late:1,state:'playing',ageMs:5001,closed:false};
    const end={...start,updatedMs:2500,displayed:132,late:3};
    assert.equal(watchRow(end,start).displayedFps,60);
    assert.equal(watchRow(end,start).delta.late,2);
    assert.equal(watchRow(start,start).possibleStall,true);
    assert.equal(watchRow({...start,state:'paused'},start).possibleStall,false);
    assert.equal(watchRow({...start,closed:true},start).possibleStall,false);
    assert.equal(watchRow({...end,pid:334},start).displayedFps,null);
});
