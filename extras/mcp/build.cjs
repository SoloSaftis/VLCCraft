// SPDX-License-Identifier: GPL-2.0-or-later
const fs = require('node:fs');
const path = require('node:path');
const result = require('esbuild').buildSync({
    entryPoints:['server.cjs'],platform:'node',format:'cjs',target:'node22',
    bundle:true,outfile:'dist/server.cjs',metafile:true,legalComments:'inline'
});
const dirs = new Set();
for (const name of Object.keys(result.metafile.inputs)) {
    if (!name.startsWith('node_modules/')) continue;
    const parts = name.split('/');
    const n = parts.lastIndexOf('node_modules') + 1;
    dirs.add(parts.slice(0,n+(parts[n].startsWith('@')?2:1)).join('/'));
}
const notices = [];
for (const dir of [...dirs].sort()) {
    const pkg = JSON.parse(fs.readFileSync(path.join(dir,'package.json')));
    const licenses = fs.readdirSync(dir).filter(name=>/^(license|licence|notice)(\.|$)/i.test(name));
    if (!licenses.length) throw Error('Missing license in '+dir);
    notices.push(pkg.name+' '+pkg.version, ...licenses.map(f=>fs.readFileSync(path.join(dir,f),'utf8')));
}
fs.writeFileSync('dist/NOTICES.txt',notices.join('\n\n'));
fs.copyFileSync('README.md','dist/README.md');
