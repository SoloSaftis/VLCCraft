// SPDX-License-Identifier: GPL-2.0-or-later
const {test} = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const {Client} = require('@modelcontextprotocol/sdk/client/index.js');
const {StdioClientTransport} = require('@modelcontextprotocol/sdk/client/stdio.js');
const {commands,blurayURL} = require('./server.cjs');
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
    await client.connect(new StdioClientTransport({command:process.execPath,args:[file],
        env:{VLCCRAFT_EXE:process.env.VLCCRAFT_EXE || process.execPath,
             VLCCRAFT_MEDIA_ROOTS:process.env.VLCCRAFT_MEDIA_ROOTS || '',VLCCRAFT_ALLOW_WRITES:'0'}}));
    t.after(()=>client.close());
    const call = (name,args={})=>client.callTool({name:'vlccraft_'+name,arguments:args});
    assert.equal((await client.listTools()).tools.length,commands.size+5);
    for (const [name,args] of [['bluray',{mode:'movie\nquit'}],['bluray',{drive:'D:'}],['add',{file:'smb://example'}],['key',{action:'quit\nplay'}],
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
    await run('pause');
    await run('seek',{value:1});
    await run('pause');
    await run('vtrack');
    let active;
    if (process.platform==='win32') {
        const pid = JSON.parse(await run('connection')).pid;
        active = JSON.parse(await run('sessions')).find(s=>s.pid===pid && !s.closed && s.displayed>0);
        assert.ok(active);
    }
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
