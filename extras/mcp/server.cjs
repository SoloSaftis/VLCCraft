// SPDX-License-Identifier: GPL-2.0-or-later
const {McpServer} = require('@modelcontextprotocol/sdk/server/mcp.js');
const {StdioServerTransport} = require('@modelcontextprotocol/sdk/server/stdio.js');
const {z} = require('zod');
const path = require('node:path');
const {Player, mediaURL, local} = require('./player.cjs');
const {history,watchRow} = require('./history.cjs');
const actions = require('./actions.json');

const server = new McpServer({name:'vlccraft', version:'1.0.0'});
const env = process.env;
const exe = env.VLCCRAFT_EXE || path.join(__dirname,'..',process.platform === 'win32' ? 'vlccraft.exe' : 'vlccraft');
const player = new Player(exe);
const roots = (env.VLCCRAFT_MEDIA_ROOTS || '').split(path.delimiter).filter(Boolean).map(local);
const writes = env.VLCCRAFT_ALLOW_WRITES === '1';
const commands = new Set();
const index = z.int().min(0).max(1000000);
const reply = text => ({content:[{type:'text',text}]});

function tool(name, description, shape, fn, readOnlyHint=false) {
    server.registerTool('vlccraft_'+name, {
        description, inputSchema:z.strictObject(shape),
        annotations:{readOnlyHint, openWorldHint:!readOnlyHint}
    }, async (args, extra) => {
        try {
            return reply(await fn(args, extra.signal));
        } catch (err) {
            return {...reply(err.code ? 'Local operation failed: '+err.code : err.message),isError:true};
        }
    });
}
function command(name, description, shape={}, params=()=>[]) {
    commands.add(name);
    tool(name,description,shape,(args,signal) => {
        if (!writes && ['record','snapshot'].includes(name)) throw Error('File writes disabled by host');
        return player.run([name,...params(args).map(String)], signal);
    });
}
for (const [name, description] of Object.entries({
    help:'Show player remote control help',status:'Get playback state, current URI and volume',
    stats:'Get playback statistics including late and lost frames',is_playing:'Check whether playback is active',
    get_time:'Read playback time in seconds',get_length:'Read duration in seconds',get_title:'Read media title',
    titles:'List disc titles and episodes with zero-based indexes',chapters:'List chapter names and times for the selected title',
    playlist:'List the current queue',sort:'Sort the queue by title',clear:'Clear the queue',
    play:'Start or resume playback',pause:'Toggle pause',stop:'Stop playback',prev:'Previous queue item',next:'Next queue item',
    faster:'Increase playback rate',slower:'Decrease playback rate',normal:'Restore normal rate',
    fastforward:'Fast forward',rewind:'Rewind',frame:'Step forward one video frame',
    title_n:'Next title',title_p:'Previous title',chapter_n:'Next chapter',chapter_p:'Previous chapter',
    snapshot:'Save a snapshot (requires writes)',quit:'Close the controlled player only'
})) command(name,description);

for (const name of ['repeat','loop','random','fullscreen','record'])
    command(name,'Set '+name+' on or off, or omit to toggle'+(name==='record'?' (requires writes)':''),
        {enabled:z.boolean().optional()},a=>a.enabled===undefined?[]:[a.enabled?'on':'off']);
for (const [name,desc,type] of [
    ['info','Queue item details (default current)',index],
    ['title','Select title or episode',index],['chapter','Select chapter',index],
    ['atrack','Audio track',index.or(z.literal(-1))],['strack','Subtitle track',index.or(z.literal(-1))],
    ['vtrack','Video track',index.or(z.literal(-1))],['achan','Stereo mode',z.int().min(-1).max(16)],
    ['adev','Audio output device ID',z.string().min(1).max(512)],
    ['vratio','Video aspect ratio',z.string().regex(/^\d{1,4}:[1-9]\d{0,3}$/)],
    ['vcrop','Video crop ratio',z.string().regex(/^\d{1,4}:[1-9]\d{0,3}$/)],
    ['vzoom','Video zoom ratio',z.number().min(0.1).max(4)],
    ['volume','Player volume ratio (1 = 100%)',z.number().min(0).max(2)],
    ['rate','Playback speed multiplier',z.number().min(0.25).max(4)]
]) command(name,desc+'. Omit value to query. Indexes are zero-based. Track -1 disables.',
    {value:type.optional()},a=>a.value===undefined?[]:[name==='volume'?a.value.toFixed(4):a.value]);

for (const name of ['volup','voldown'])
    command(name,'Adjust player volume in steps',{steps:z.int().min(1).max(20).default(1)},a=>[a.steps]);
command('goto','Play queue index',{index},a=>[a.index]);
command('move','Move queue item to another zero-based position',{from:index,to:index},a=>[a.from,a.to]);
command('seek','Seek by seconds or percent',{value:z.number().min(-864000).max(864000),
    relative:z.boolean().default(false),percent:z.boolean().default(false)},a=>{
    if ((!a.relative && a.value<0) || (a.percent && Math.abs(a.value)>100)) throw Error('Invalid seek');
    return [(a.relative && a.value>=0?'+':'')+a.value+(a.percent?'%':'')];
});
for (const name of ['add','enqueue'])
    command(name,name==='add'?'Open a permitted local media file':'Queue a permitted local media file',
        {file:z.string().min(1).max(4096)},a=>[mediaURL(a.file,roots)]);
command('key','Run a named player action, including disc-menu, nav-up/down/left/right and nav-activate.',
    {action:z.enum(actions)},a=>{
        if (!writes && /^(record|snapshot|set-bookmark)/.test(a.action)) throw Error('File writes disabled by host');
        return ['key-'+a.action];
    });
command('quality','Read the playback quality: output surface, source and shown size, upscaled size, the AI upscaler in use and its state '+
    '(active, starting, fallback or standard), then the upscaling mode and whether the "AI upscaling is too slow" question is waiting.');
command('upscale','Set the AI upscaling mode for this player: off, auto (the graphics driver upscaler), balanced or quality (LiveActionSR); '+
    'amd and nvidia exist on Linux only. With the player window open the mode is saved as its AI & MCP menu setting. '+
    'Use keep, lighter or stop to answer the "AI upscaling is too slow" question; lighter exists only when the question offers it. Omit mode to read it.',
    {mode:z.enum(['off','auto','balanced','quality','amd','nvidia','keep','lighter','stop']).optional()},a=>a.mode===undefined?[]:[a.mode]);
function discURL(drive, format='bluray', mode='menus') {
    if (!/^(?:[A-Za-z]:|\/dev\/sr\d+)$/.test(drive)) throw Error('Set VLCCRAFT_DISC to a drive such as E: or /dev/sr0');
    if (!['dvd','bluray','cdda','vcd','dvda'].includes(format) || !['menus','direct'].includes(mode)) throw Error('Unknown disc format or mode');
    // The same locations as the player's Open Disc panel.
    const scheme = format === 'dvd' && mode === 'direct' ? 'dvdsimple' : format;
    const url = drive.startsWith('/') ? scheme+'://'+drive : scheme+':///'+drive+'/';
    return format === 'bluray' && mode === 'direct' ? url+'?play=main' : url;
}
function blurayURL(drive, mode='menus') {
    return discURL(drive,'bluray',mode === 'movie' ? 'direct' : 'menus');
}

tool('bluray','Play the authorized Blu-ray with menus by default, or start the main movie directly',
    {mode:z.enum(['menus','movie']).default('menus')},({mode},signal)=>{
    return player.run(['add',blurayURL(env.VLCCRAFT_DISC || '',mode)],signal);
});
tool('disc','Play the disc in the authorized drive: dvd, bluray, cdda (Audio CD), vcd or dvda (DVD-Audio). '+
    'Menus by default; direct skips the menus of a DVD or Blu-ray.',
    {format:z.enum(['dvd','bluray','cdda','vcd','dvda']),mode:z.enum(['menus','direct']).default('menus')},({format,mode},signal)=>{
    return player.run(['add',discURL(env.VLCCRAFT_DISC || '',format,mode)],signal);
});
tool('sessions','Recent Linux and Windows playback counters across player instances. No media names. An old open row can mean paused, stalled or interrupted playback.',
    {limit:z.int().min(1).max(128).default(20)},a=>JSON.stringify(history(a.limit)),true);
tool('watch','Measure progress and new faults across Linux and Windows playback sessions. Still menus and paused playback may have no progress.',
    {seconds:z.int().min(1).max(15).default(3)},async (a,signal)=>{
        const before = new Map(history(128).map(row=>[row.session,row]));
        await require('node:timers/promises').setTimeout(a.seconds*1000,null,{signal});
        return JSON.stringify(history(128).filter(row=>!row.closed || !before.get(row.session)?.closed).map(row=>
            watchRow(row,before.get(row.session))));
    },true);
tool('logout','Disconnect from the dedicated player and close it. Other instances stay open.',{},async ()=>{
    await player.shutdown();
    return 'Disconnected';
});
tool('connection','Check this MCP server without starting playback',{},()=>JSON.stringify({
    connected:!!player.child, pid:player.child?.pid, mediaRoots:roots.length, writes, disc:!!env.VLCCRAFT_DISC
}),true);

if (require.main === module) {
    server.server.onclose = () => player.close();
    for (const sig of ['SIGTERM','SIGINT']) process.once(sig,()=>{player.close(); server.close(); process.stdin.pause();});
    server.connect(new StdioServerTransport()).catch(()=>{player.close();process.exitCode=1;});
}
module.exports = {commands,blurayURL,discURL};
