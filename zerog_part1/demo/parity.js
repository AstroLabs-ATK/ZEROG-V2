// node demo/parity.js : runs the same scenario as parity_dump.cpp in the JS port and compares with the C++ output.
const { execFileSync } = require('child_process'); const path = require('path'); const ZU = require('./universe_core.js');
const root = path.join(__dirname, '..'); const bin = '/tmp/parity_dump';
execFileSync('g++', ['-std=c++17', '-O2', '-I' + path.join(root, 'include'), path.join(__dirname, 'parity_dump.cpp'), '-o', bin]);
const cpp = execFileSync(bin).toString().trim().split('\n');
const keys = []; for (let i = 0; i < 90; i++) keys.push({ seed: ZU.hashStr('APP' + i), letter: String.fromCharCode(65 + Math.floor((i * 26) / 90)), recent: i < 5 });
const uni = new ZU.Universe(); uni.build(keys); const out = [];
uni.planets.forEach((p) => out.push(`P ${p.pos.x} ${p.pos.y} ${p.pos.z} ${p.radius} ${p.galaxy}`));
const f = new ZU.Flight(uni); let inp = { z: 1, sx: 0.4 };
for (let i = 0; i < 300; i++) { if (i === 150) inp = { warp: true, warpTarget: uni.targets[uni.targets.length - 1].planet }; else if (i > 150) inp = {}; f.step(1 / 60, inp); if (i % 50 === 49) out.push(`F ${f.pos.x} ${f.pos.y} ${f.pos.z} ${f.L} ${Math.fround(f.roll)}`); if (inp.warp) inp = { ...inp, warp: false }; }
const pr = f.project(960, 544); out.push(`D ${pr.items.length} ${pr.stars.length}`); if (pr.items.length) out.push(`D0 ${pr.items[0].sx} ${pr.items[0].sy} ${pr.items[0].sr} ${pr.items[0].index}`);
let worst = 0, bad = 0; if (cpp.length !== out.length) { console.log('LINE COUNT MISMATCH', cpp.length, out.length); process.exit(1); }
for (let i = 0; i < cpp.length; i++) { const a = cpp[i].split(' '), b = out[i].split(' '); if (a[0] !== b[0]) { bad++; console.log('TAG', i, a[0], b[0]); continue; }
  for (let j = 1; j < a.length; j++) { const d = Math.abs(parseFloat(a[j]) - parseFloat(b[j])); if (d > worst) worst = d; if (d > (a[0] === 'D' ? 0 : 1e-3)) { bad++; if (bad < 8) console.log('DIFF', cpp[i], '|', out[i]); } } }
console.log(`parity: ${cpp.length} lines, worst abs diff ${worst.toExponential(2)}, ${bad ? bad + ' MISMATCHES' : 'OK'}`); process.exit(bad ? 1 : 0);
