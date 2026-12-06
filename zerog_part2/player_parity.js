// node demo/player_parity.js "$(./out/parity_player)"   -> compares the JS port with the C++ output
var ZP = require('./player_core.js'), txt = process.argv[2] || require('fs').readFileSync(0, 'utf8');
var ref = {}; txt.trim().split('\n').forEach(function (l) { var p = l.split(' '); ref[p[0]] = p.slice(1).map(Number); });
var a = new ZP.Analyzer(48000), sw = new ZP.Synthwave(), tu = new ZP.Tunnel(), co = new ZP.Console(), lastCo, pi = Math.PI, n = 0, lastSw, lastTu, L = new Float32Array(800), R = new Float32Array(800);
for (var f = 0; f < 120; f++) {
  for (var i = 0; i < 800; i++, n++) { var t = n / 48000, env = 0.5 + 0.5 * Math.sin(2 * pi * 1.5 * t); L[i] = 0.4 * env * Math.sin(2 * pi * 440 * t) + 0.2 * Math.sin(2 * pi * 3000 * t); R[i] = 0.4 * env * Math.sin(2 * pi * 440 * t + 0.4) + 0.1 * Math.sin(2 * pi * 5000 * t); }
  a.push(L, R, 0, 800); a.update(1 / 60); lastSw = new ZP.List(); lastTu = new ZP.List(); lastCo = new ZP.List(); sw.frame(a, 1 / 60, lastSw); co.frame(a, 1 / 60, lastCo); tu.frame(a, 1 / 60, lastTu);
}
function sum(l) { var s = 0; l.p.forEach(function (q) { s += q.x0 + 3 * q.y0 + 5 * q.x1 + 7 * q.y1; }); return s; }
var fails = 0, checks = 0;
function cmp(name, got, want, tol) { checks++; var err = Math.abs(got - want) / Math.max(1, Math.abs(want)); if (!(err <= tol)) { fails++; console.log('FAIL', name, got, want, err); } }
ref.bands.forEach(function (w, i) { cmp('band' + i, a.bands[i], w, 2e-3); });
['peakDb', 'rmsDb', 'peakHoldDb', 'correlation', 'width'].forEach(function (k, i) { cmp(k, a[k], ref.levels[i], 2e-3); });
cmp('co.count', lastCo.p.length, ref.co[0], 0); cmp('co.sum', sum(lastCo), ref.co[1], 1e-4); cmp('sw.count', lastSw.p.length, ref.sw[0], 0); cmp('sw.sum', sum(lastSw), ref.sw[1], 1e-4); cmp('tu.count', lastTu.p.length, ref.tu[0], 0); cmp('tu.sum', sum(lastTu), ref.tu[1], 1e-4);
var sc = new ZP.List(); ZP.drawSoundCheck(sc, a, 600, 60, 340, 380); cmp('sc.count', sc.p.length, ref.sc[0], 0); cmp('sc.sum', sum(sc), ref.sc[1], 1e-4);
console.log(checks + ' checks, ' + fails + ' fail'); process.exit(fails ? 1 : 0);
