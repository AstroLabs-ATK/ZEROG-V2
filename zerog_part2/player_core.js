// Browser port of the ZERO-G PLAYER's platform-free cores: palette, WAV header + LED colours, analyzer, scenes.
// Mirrors include/zerog/{palette,wav,analyzer,vis}.h. Checked against the C++ by player_parity.js.
var ZP = (function () {
  'use strict';
  var W = 960, H = 544, kBands = 32, kFft = 2048;
  function rgb(r, g, b, a) { return (((a === undefined ? 255 : a) << 24) | (b << 16) | (g << 8) | r) >>> 0; }
  var pal = { graphite: rgb(0x17, 0x18, 0x1C), panel: rgb(0x22, 0x24, 0x2A), text: rgb(0xC9, 0xCB, 0xD1), dim: rgb(0x7C, 0x80, 0x8A), rubellite: rgb(0xB0, 0x3A, 0x74), ruby: rgb(0xA3, 0x28, 0x3F), sapphire: rgb(0x3E, 0x64, 0xA0), emerald: rgb(0x2F, 0x84, 0x66), amethyst: rgb(0x7A, 0x52, 0x99), citrine: rgb(0xD2, 0xA5, 0x3C), aquamarine: rgb(0x45, 0xB5, 0xAD), moonstone: rgb(0xE8, 0xE6, 0xE1), silver: rgb(0xB9, 0xBC, 0xC2), silverDark: rgb(0x6E, 0x71, 0x79), orange: rgb(0xE0, 0x7B, 0x2E), recess: rgb(0x0E, 0x0F, 0x12) };
  function cl(v, lo, hi) { return v !== v ? lo : (v < lo ? lo : (v > hi ? hi : v)); }
  function withAlpha(c, a) { a = cl(a, 0, 1); return (((c & 0x00FFFFFF) | (Math.floor(a * 255 + 0.5) << 24)) >>> 0); }
  function mix(a, b, t) { t = cl(t, 0, 1); var o = 0; for (var s = 0; s < 32; s += 8) { var ca = (a >>> s) & 255, cb = (b >>> s) & 255; o |= Math.floor(ca + (cb - ca) * t + 0.5) << s; } return o >>> 0; }
  function css(c) { return 'rgba(' + (c & 255) + ',' + ((c >>> 8) & 255) + ',' + ((c >>> 16) & 255) + ',' + (((c >>> 24) & 255) / 255).toFixed(3) + ')'; }

  // ---- WAV header and LEDs ----
  var Led = { Off: 0, Grey: 1, Citrine: 2, Aquamarine: 3, Moonstone: 4 };
  function ledColors(rate, bits, isFloat) {
    var r = (rate === 44100 || rate === 48000) ? Led.Citrine : (rate >= 88200 ? Led.Moonstone : Led.Grey), d;
    if (isFloat) d = bits === 32 ? Led.Moonstone : Led.Grey; else d = bits === 16 ? Led.Citrine : (bits === 24 ? Led.Aquamarine : (bits === 32 ? Led.Moonstone : Led.Grey));
    return { rate: r, depth: d };
  }
  function ledColor(l) { return [pal.dim, pal.dim, pal.citrine, pal.aquamarine, pal.moonstone][l] >>> 0; }
  // Reads RIFF/WAVE fmt (PCM, float, extensible). bytes: Uint8Array. Returns {ok, sampleRate, bits, channels, isFloat, frames, error}.
  function parseWav(bytes) {
    var bad = function (e) { return { ok: false, error: e }; };
    if (bytes.length < 12 || String.fromCharCode(bytes[0], bytes[1], bytes[2], bytes[3]) !== 'RIFF' || String.fromCharCode(bytes[8], bytes[9], bytes[10], bytes[11]) !== 'WAVE') return bad('not RIFF/WAVE');
    var dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.length), p = 12, fmt = null, dataBytes = 0;
    while (p + 8 <= bytes.length) {
      var id = String.fromCharCode(bytes[p], bytes[p + 1], bytes[p + 2], bytes[p + 3]), sz = dv.getUint32(p + 4, true), body = p + 8;
      if (id === 'fmt ' && body + 16 <= bytes.length) {
        var tag = dv.getUint16(body, true), sub = tag; if (tag === 0xFFFE && sz >= 40 && body + 26 <= bytes.length) sub = dv.getUint16(body + 24, true);
        fmt = { tag: sub, channels: dv.getUint16(body + 2, true), rate: dv.getUint32(body + 4, true), align: dv.getUint16(body + 12, true), bits: dv.getUint16(body + 14, true) };
      } else if (id === 'data') { dataBytes = Math.min(sz === 0xFFFFFFFF ? bytes.length : sz, bytes.length - body); break; }
      p = body + sz + (sz & 1);
    }
    if (!fmt) return bad('no fmt chunk');
    var isFloat = fmt.tag === 3;
    if (!(fmt.tag === 1 || fmt.tag === 3)) return bad('unsupported format');
    if (isFloat ? fmt.bits !== 32 : !(fmt.bits === 16 || fmt.bits === 24 || fmt.bits === 32)) return bad('unsupported depth');
    if (fmt.channels < 1 || fmt.channels > 2 || fmt.rate < 1000 || fmt.rate > 768000 || !fmt.align) return bad('unsupported layout');
    return { ok: true, sampleRate: fmt.rate, bits: fmt.bits, channels: fmt.channels, isFloat: isFloat, frames: Math.floor(dataBytes / fmt.align) };
  }

  // ---- analyzer (mirror of analyzer.h) ----
  function Analyzer(sr) {
    this.sr = sr > 1000 ? sr : 48000; this.mono = new Float32Array(kFft); this.wpos = 0; this.win = new Float64Array(kFft); this.re = new Float64Array(kFft); this.im = new Float64Array(kFft); this.edge = new Float64Array(kBands + 1);
    this.bands = new Float32Array(kBands); this.peakDb = -120; this.peakHoldDb = -120; this.rmsDb = -120; this.correlation = 1; this.width = 0;
    this.ll = 0; this.rr = 0; this.lr = 0; this.mm = 0; this.ss = 0; this.peakLin = 0; this.holdLin = 0; this.holdAge = 0; this.resetBlock();
    for (var i = 0; i < kFft; i++) this.win[i] = 0.5 * (1 - Math.cos(2 * Math.PI * i / kFft));
    for (var b = 0; b <= kBands; b++) this.edge[b] = Analyzer.bandEdge(b);
  }
  Analyzer.bandEdge = function (i) { return 40 * Math.pow(16000 / 40, i / kBands); };
  Analyzer.prototype.resetBlock = function () { this.bl = 0; this.br = 0; this.blr = 0; this.bm = 0; this.bs = 0; this.bn = 0; this.blockPeak = 0; };
  Analyzer.prototype.push = function (L, R, start, n) {
    for (var i = 0; i < n; i++) {
      var l = Math.fround(L[start + i]), r = Math.fround(R ? R[start + i] : L[start + i]); l = (l === l && Math.abs(l) < 8) ? l : 0; r = (r === r && Math.abs(r) < 8) ? r : 0;
      this.mono[this.wpos] = 0.5 * (l + r); this.wpos = (this.wpos + 1) & (kFft - 1);
      this.bl += l * l; this.br += r * r; this.blr += l * r; var m = 0.5 * (l + r), s = 0.5 * (l - r); this.bm += m * m; this.bs += s * s; this.bn++;
      this.blockPeak = Math.max(this.blockPeak, Math.abs(l), Math.abs(r));
    }
  };
  function toDb(x) { return x > 1e-6 ? 20 * Math.log10(x) : -120; }
  Analyzer.prototype.update = function (dt) {
    dt = (dt > 0 && dt < 1) ? dt : (dt >= 1 ? 1 : 0);
    if (this.bn) { var a = 1 - Math.exp(-dt / 0.3), n = this.bn; this.ll += (this.bl / n - this.ll) * a; this.rr += (this.br / n - this.rr) * a; this.lr += (this.blr / n - this.lr) * a; this.mm += (this.bm / n - this.mm) * a; this.ss += (this.bs / n - this.ss) * a; }
    var energy = 0.5 * (this.ll + this.rr); this.rmsDb = toDb(Math.sqrt(Math.max(0, energy)));
    var den = Math.sqrt(this.ll * this.rr); this.correlation = den > 1e-12 ? cl(this.lr / den, -1, 1) : 1;
    var tot = this.mm + this.ss; this.width = tot > 1e-12 ? Math.sqrt(this.ss / tot) : 0;
    var fall = Math.pow(10, -20 * dt / 20);
    this.peakLin = Math.max(this.blockPeak, this.peakLin * fall); this.peakDb = toDb(this.peakLin);
    if (this.blockPeak >= this.holdLin) { this.holdLin = this.blockPeak; this.holdAge = 0; } else { this.holdAge += dt; if (this.holdAge > 1.5) this.holdLin *= fall; }
    this.peakHoldDb = toDb(this.holdLin); this.resetBlock();
    for (var i = 0; i < kFft; i++) { this.re[i] = this.mono[(this.wpos + i) & (kFft - 1)] * this.win[i]; this.im[i] = 0; }
    this.fft();
    var binHz = this.sr / kFft, atk = 1 - Math.exp(-dt / 0.02), rel = 1 - Math.exp(-dt / 0.25);
    for (var b = 0; b < kBands; b++) {
      var k0 = Math.ceil(this.edge[b] / binHz), k1 = Math.ceil(this.edge[b + 1] / binHz) - 1; if (k1 < k0) { k0 = k1 = Math.round(0.5 * (this.edge[b] + this.edge[b + 1]) / binHz); }
      k0 = Math.max(1, k0); k1 = Math.min(kFft / 2 - 1, Math.max(k0, k1)); var mx = 0;
      for (var k = k0; k <= k1; k++) mx = Math.max(mx, Math.sqrt(this.re[k] * this.re[k] + this.im[k] * this.im[k]));
      var amp = 4 * mx / kFft, db = amp > 1e-6 ? 20 * Math.log10(amp) : -120, t = cl((db + 80) / 80, 0, 1);
      this.bands[b] += (t - this.bands[b]) * (t > this.bands[b] ? atk : rel);
    }
  };
  Analyzer.prototype.fft = function () {
    var re = this.re, im = this.im, n = kFft;
    for (var i = 1, j = 0; i < n; i++) { var bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) { var t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; } }
    for (var len = 2; len <= n; len <<= 1) {
      var ang = -2 * Math.PI / len, wr = Math.cos(ang), wi = Math.sin(ang);
      for (var s = 0; s < n; s += len) { var cr = 1, ci = 0; for (var k = 0; k < len / 2; k++) { var a = s + k, b = s + k + len / 2, xr = re[b] * cr - im[b] * ci, xi = re[b] * ci + im[b] * cr; re[b] = re[a] - xr; im[b] = im[a] - xi; re[a] += xr; im[a] += xi; var tt = cr * wr - ci * wi; ci = cr * wi + ci * wr; cr = tt; } }
    }
  };

  // ---- scenes (mirror of vis.h) ----
  var Line = 0, Rect = 1, Disc = 2, Ring = 3;
  function List() { this.p = []; } List.prototype.add = function (k, x0, y0, x1, y1, c) { if (this.p.length < 1500) this.p.push({ k: k, x0: x0, y0: y0, x1: x1, y1: y1, c: c >>> 0 }); };
  function bass(a) { var s = 0; for (var i = 0; i < 7; i++) s += cl(a.bands[i], 0, 1); return s / 7; }
  function fract(v) { return v - Math.floor(v); }
  function hash(n) { n = n >>> 0; n = (n ^ (n >>> 16)) >>> 0; n = Math.imul(n, 0x7feb352d) >>> 0; n = (n ^ (n >>> 15)) >>> 0; n = Math.imul(n, 0x846ca68b) >>> 0; n = (n ^ (n >>> 16)) >>> 0; return (n & 0xFFFFFF) / 16777216; }
  function fixDt(dt) { return !(dt > 0) || dt > 0.25 ? (dt > 0.25 ? 0.25 : 0) : dt; }
  function Synthwave() { this.lvl = 0; this.speed = 0.12; this.scroll = 0; this.cap = new Float64Array(kBands); }
  Synthwave.prototype.frame = function (r, dt, out) {
    dt = fixDt(dt); var b = bass(r); this.lvl += (b - this.lvl) * (1 - Math.exp(-dt * 6)); this.speed = 0.12 + 0.9 * this.lvl; this.scroll = fract(this.scroll + this.speed * dt);
    var hy = 300, cx = W * 0.5, i, k;
    for (i = 0; i < 12; i++) { var t = i / 11; out.add(Rect, 0, hy * i / 12, W, hy * (i + 1) / 12 + 1, mix(pal.graphite, mix(pal.amethyst, pal.rubellite, t), 0.10 + 0.34 * t * t)); }
    var sr = 92 + 14 * this.lvl, sy = hy - 52;
    for (k = 0; k < 24; k++) {
      var y0 = sy - sr + 2 * sr * k / 24, y1 = sy - sr + 2 * sr * (k + 1) / 24, dy = 0.5 * (y0 + y1) - sy;
      if (k >= 12 && (k % 3) === 2) continue;
      var hw = Math.sqrt(Math.max(0, sr * sr - dy * dy)), tt = (dy + sr) / (2 * sr);
      out.add(Rect, cx - hw, y0, cx + hw, y1, mix(pal.citrine, pal.rubellite, tt * 0.9 + 0.1 * this.lvl));
    }
    out.add(Rect, 0, hy, W, H, pal.panel);
    for (i = -10; i <= 10; i++) out.add(Line, cx + i * 14, hy, cx + i * 150, H, withAlpha(pal.sapphire, 0.75));
    for (k = 0; k < 12; k++) { var d = (k + this.scroll) / 12, y = hy + (H - hy) * d * d; out.add(Line, 0, y, W, y, withAlpha(pal.sapphire, 0.25 + 0.6 * d)); }
    var bw = 20, gap = 2, x0 = cx - 0.5 * kBands * (bw + gap), maxH = 120, dep = 6, z1 = 6 + maxH * 0.5, z2 = 6 + maxH * 0.8, hs = [], c, x, h;
    for (i = 0; i < kBands; i++) {
      var v = cl(r.bands[i], 0, 1); this.cap[i] = Math.max(v, this.cap[i] - 0.45 * dt); hs[i] = h = 6 + maxH * v; x = x0 + i * (bw + gap); c = mix(pal.sapphire, pal.amethyst, i / 31);
      out.add(Rect, x + dep, hy - h - dep, x + bw + dep, hy - dep, mix(pal.graphite, c, 0.42));
      out.add(Rect, x, hy - Math.min(h, z1), x + bw, hy, c);
      if (h > z1) out.add(Rect, x, hy - Math.min(h, z2), x + bw, hy - z1, mix(c, pal.rubellite, 0.45));
      if (h > z2) out.add(Rect, x, hy - h, x + bw, hy - z2, pal.rubellite);
      out.add(Rect, x, hy + 2, x + bw, hy + 2 + h * 0.35, withAlpha(c, 0.2));
    }
    for (i = 0; i < kBands; i++) {
      x = x0 + i * (bw + gap); h = hs[i]; var ch = 6 + maxH * this.cap[i]; c = mix(pal.sapphire, pal.amethyst, i / 31);
      for (var yy = hy - 6; yy > hy - h; yy -= 6) out.add(Rect, x, yy - 1, x + bw, yy + 1, withAlpha(pal.graphite, 0.8));
      out.add(Rect, x, hy - h - 3, x + bw, hy - h, mix(c, pal.moonstone, 0.7));
      if (ch > h + 5) out.add(Rect, x, hy - ch - 2, x + bw, hy - ch, withAlpha(pal.moonstone, 0.9));
    }
    out.add(Line, 0, hy, W, hy, withAlpha(pal.moonstone, 0.55));
  };
  function Tunnel() { this.lvl = 0; this.speed = 0.025; this.pos = 0; this.rot = 0; }
  Tunnel.prototype.frame = function (r, dt, out) {
    dt = fixDt(dt); var b = bass(r); this.lvl += (b - this.lvl) * (1 - Math.exp(-dt * 5)); this.speed = 0.025 + 0.17 * this.lvl; this.pos = fract(this.pos + this.speed * dt); this.rot += (0.012 + 0.04 * this.lvl) * dt; if (this.rot > 6.2831853) this.rot -= 6.2831853;
    var cx = W * 0.5, cy = H * 0.5, two = 6.2831853, i, k;
    out.add(Rect, 0, 0, W, H, pal.graphite);
    for (i = 0; i < 80; i++) { var a = hash(i * 3 + 1) * two, z = fract(hash(i * 3 + 2) + this.pos * 0.6), rr = 20 + 520 * z * z, s = 1 + 2 * z, px = cx + Math.cos(a + this.rot) * rr, py = cy + Math.sin(a + this.rot) * rr * 0.62; out.add(Rect, px, py, px + s, py + s, withAlpha(pal.moonstone, 0.15 + 0.6 * z)); }
    for (i = 0; i < 40; i++) { var a2 = i * two / 40 + this.rot; out.add(Line, cx + Math.cos(a2) * 24, cy + Math.sin(a2) * 24 * 0.62, cx + Math.cos(a2) * 640, cy + Math.sin(a2) * 640 * 0.62, withAlpha(pal.dim, 0.14)); }
    for (k = 0; k < 16; k++) { var z2 = fract(k / 16 + this.pos), r2 = 8 + 560 * z2 * z2, base = (k % 4 === 0) ? pal.amethyst : ((k % 7 === 3) ? pal.sapphire : pal.text); out.add(Ring, cx, cy, r2, 1 + 3 * z2, withAlpha(base, 0.12 + 0.8 * z2)); }
    for (i = 0; i < 10; i++) { var amp = cl(r.bands[(i * 3) % kBands], 0, 1), z3 = fract(i * 0.137 + this.pos * 0.8), a3 = i * 2.399963 + this.rot * 2, r3 = 30 + 330 * z3; out.add(Disc, cx + Math.cos(a3) * r3, cy + Math.sin(a3) * r3 * 0.62, (4 + 16 * amp) * (0.4 + z3), 0, withAlpha((i & 1) ? pal.ruby : pal.emerald, 0.25 + 0.55 * z3)); }
  };
  function Console() { this.t = 0; this.cap = new Float64Array(kBands); }
  Console.prototype.frame = function (r, dt, out) {
    dt = fixDt(dt); this.t += dt; var t = this.t, i, Wd = W, Ht = H;
    out.add(Rect, 0, 0, Wd, Ht, pal.graphite);
    for (i = 0; i < 10; i++) out.add(Rect, 0, Ht * i / 10, Wd, Ht * (i + 1) / 10 + 1, mix(rgb(0x1D, 0x1E, 0x23), rgb(0x11, 0x12, 0x15), i / 9));
    for (i = 0; i < 36; i++) { var y = hash(i * 7 + 3) * Ht; out.add(Line, 0, y, Wd, y, withAlpha(pal.moonstone, 0.03 + 0.03 * hash(i * 7 + 4))); }
    for (i = 0; i < 24; i++) { var x = hash(i * 5 + 1) * Wd, yy = hash(i * 5 + 2) * 170, a = 0.1 + 0.35 * (0.5 + 0.5 * Math.sin(t * (0.7 + hash(i * 5 + 3)) + i)); out.add(Rect, x, yy, x + 2, yy + 2, withAlpha((i % 3 === 0) ? pal.amethyst : ((i % 3 === 1) ? pal.sapphire : pal.moonstone), a)); }
    out.add(Rect, 66, 150, 126, 153, pal.orange);
    out.add(Rect, 66, 182, 894, 478, mix(pal.silver, pal.graphite, 0.55)); out.add(Rect, 68, 184, 892, 476, mix(pal.silver, pal.graphite, 0.35)); out.add(Rect, 76, 192, 884, 468, pal.recess);
    out.add(Line, 68, 184, 892, 184, withAlpha(pal.moonstone, 0.5)); out.add(Line, 68, 184, 68, 476, withAlpha(pal.moonstone, 0.25)); out.add(Line, 68, 476, 892, 476, withAlpha(pal.recess, 0.8));
    var segs = 48, sw = 776 / segs;
    function meter(by, db) { var lit = cl((db + 60) / 60, 0, 1) * segs; for (var i = 0; i < segs; i++) { var f = i / (segs - 1), c = f < 0.75 ? mix(pal.silver, pal.graphite, 0.1) : (f < 0.9 ? mix(pal.silver, pal.orange, 0.5) : pal.orange); out.add(Rect, 92 + i * sw + 1, by, 92 + (i + 1) * sw, by + 9, (i + 0.5 <= lit) ? c : withAlpha(c, 0.14)); } }
    meter(204, r.rmsDb); meter(220, r.peakDb);
    var hsi = Math.trunc(cl((r.peakHoldDb + 60) / 60, 0, 1) * (segs - 1) + 0.5); out.add(Rect, 92 + hsi * sw + 1, 202, 92 + (hsi + 1) * sw, 231, withAlpha(pal.moonstone, 0.85));
    var base = 442, maxH = 168, pitch = 776 / kBands, bw = 18, dep = 5, z1 = 6 + maxH * 0.6, z2 = 6 + maxH * 0.85, hs = [], vv = [], c, h, bx;
    for (i = 0; i < kBands; i++) {
      var v = cl(r.bands[i], 0, 1); vv[i] = v; this.cap[i] = Math.max(v, this.cap[i] - 0.5 * dt); h = 6 + maxH * v; hs[i] = h; bx = 92 + i * pitch;
      c = mix(pal.silver, mix(pal.sapphire, pal.amethyst, i / 31), 0.22);
      out.add(Rect, bx + dep, base - h - dep, bx + bw + dep, base - dep, mix(pal.recess, c, 0.4));
      out.add(Rect, bx, base - Math.min(h, z1), bx + bw, base, c);
      if (h > z1) out.add(Rect, bx, base - Math.min(h, z2), bx + bw, base - z1, mix(c, pal.moonstone, 0.25));
      if (h > z2) out.add(Rect, bx, base - h, bx + bw, base - z2, pal.orange);
      out.add(Rect, bx, base + 2, bx + bw, base + 2 + Math.min(h * 0.18, 24), withAlpha(c, 0.2));
    }
    for (var yl = base - 5; yl > base - maxH - 12; yl -= 5) out.add(Line, 92, yl, 868, yl, withAlpha(pal.recess, 0.9));
    var jewel = [pal.sapphire, pal.emerald, pal.amethyst, pal.rubellite];
    for (i = 0; i < kBands; i++) {
      bx = 92 + i * pitch; h = hs[i]; var ch = 6 + maxH * this.cap[i]; c = mix(pal.silver, mix(pal.sapphire, pal.amethyst, i / 31), 0.22);
      out.add(Rect, bx, base - h - 2, bx + bw, base - h, mix(c, pal.moonstone, 0.7));
      if (ch > h + 4) out.add(Rect, bx, base - ch - 2, bx + bw, base - ch, pal.orange);
      if (vv[i] > 0.8) { var gx = bx + bw * 0.5, gy = base - h - 2, gl = 6 + 10 * (vv[i] - 0.8) * 5, g = jewel[(i + Math.trunc(t * 2)) & 3];
        out.add(Line, gx - gl, gy, gx + gl, gy, withAlpha(g, 0.8)); out.add(Line, gx, gy - gl, gx, gy + gl, withAlpha(g, 0.8)); out.add(Disc, gx, gy, 2.5, 0, withAlpha(pal.moonstone, 0.9)); }
    }
    var sx = fract(t * 0.07) * 1100 - 150, xa = Math.max(66, sx), xb = Math.min(894, sx + 110); if (xb > xa) out.add(Rect, xa, 184, xb, 186, withAlpha(pal.moonstone, 0.55));
  };
  function monoWarn(r) { return r.correlation < -0.1 && r.rmsDb > -60; }
  function meterColor(db) { if (db < -18) return pal.emerald; if (db < -6) return mix(pal.emerald, pal.citrine, (db + 18) / 12); return mix(pal.citrine, pal.ruby, (db + 6) / 6); }
  function drawSoundCheck(out, r, x, y, w, h) {
    out.add(Rect, x, y, x + w, y + h, withAlpha(pal.graphite, 0.88)); out.add(Rect, x, y, x + w, y + 3, pal.rubellite);
    out.add(Line, x, y, x, y + h, withAlpha(pal.dim, 0.5)); out.add(Line, x + w, y, x + w, y + h, withAlpha(pal.dim, 0.5)); out.add(Line, x, y + h, x + w, y + h, withAlpha(pal.dim, 0.5));
    var segs = 30, sw = (w - 24) / segs, i;
    function meter(by, db) { var lit = cl((db + 60) / 60, 0, 1) * segs; for (var i = 0; i < segs; i++) { var c = meterColor(-60 + 60 * i / (segs - 1)); out.add(Rect, x + 12 + i * sw + 1, by, x + 12 + (i + 1) * sw, by + 12, (i + 0.5 <= lit) ? c : withAlpha(c, 0.14)); } }
    meter(y + 16, r.rmsDb); meter(y + 34, r.peakDb);
    var hs = Math.trunc(cl((r.peakHoldDb + 60) / 60, 0, 1) * (segs - 1) + 0.5), hx = x + 12 + hs * sw; out.add(Rect, hx + 1, y + 32, hx + sw, y + 48, pal.moonstone);
    for (var k = 0; k < 5; k++) { var tx = x + 12 + (w - 24) * k / 5 * 0.8 + (w - 24) * 0.2 * (k === 4 ? 1 : 0); out.add(Line, tx, y + 50, tx, y + 54, pal.dim); }
    var bw = (w - 24) / kBands, by0 = y + h - 56, maxH = h - 160;
    for (i = 0; i < kBands; i++) {
      var v = cl(r.bands[i], 0, 1), bh = 4 + maxH * v, bx = x + 12 + bw * i, c2 = mix(pal.sapphire, pal.amethyst, i / 31);
      out.add(Rect, bx + 1, by0 - bh * 0.5, bx + bw - 1, by0, withAlpha(c2, 0.62)); out.add(Rect, bx + 1, by0 - bh, bx + bw - 1, by0 - bh * 0.5, mix(c2, pal.moonstone, 0.18 + 0.3 * v));
      out.add(Rect, bx + 1, by0 - bh - 3, bx + bw - 1, by0 - bh, mix(c2, pal.moonstone, 0.7)); var rf = Math.min(bh * 0.3, 18); out.add(Rect, bx + 1, by0 + 2, bx + bw - 1, by0 + 2 + rf, withAlpha(c2, 0.18));
    }
    var mx = x + w * 0.5, cw = (w - 24) * 0.5, cy = y + h - 30;
    out.add(Rect, x + 12, cy, mx, cy + 12, withAlpha(pal.ruby, 0.25)); out.add(Rect, mx, cy, x + w - 12, cy + 12, withAlpha(pal.emerald, 0.25)); out.add(Line, mx, cy - 2, mx, cy + 14, pal.dim);
    var cpos = mx + cw * cl(r.correlation, -1, 1), warn = monoWarn(r); out.add(Rect, cpos - 3, cy - 2, cpos + 3, cy + 14, warn ? pal.ruby : pal.moonstone); if (warn) out.add(Rect, x + 12, y + h - 10, x + w - 12, y + h - 6, pal.ruby);
  }
  // Linear 0.3 s crossfade of the two format LEDs, like LedFade in vis.h.
  function LedFade() { this.ch = [this.mk(), this.mk()]; }
  LedFade.prototype.mk = function () { return { target: 0, from: pal.dim, to: pal.dim, cur: pal.dim, fromA: 0, toA: 0, curA: 0, t: 1 }; };
  LedFade.prototype.set = function (rate, depth, snap) { this.one(this.ch[0], rate, snap); this.one(this.ch[1], depth, snap); };
  LedFade.prototype.one = function (c, l, snap) {
    if (l === c.target && !snap) return; c.target = l; c.from = c.cur; c.fromA = c.curA; c.toA = l === Led.Off ? 0 : 1;
    c.to = (l === Led.Off) ? c.cur : ledColor(l); if (c.fromA <= 0.001 && l !== Led.Off) c.from = c.to; c.t = 0; if (snap) { c.cur = c.to; c.curA = c.toA; c.t = 1; }
  };
  LedFade.prototype.update = function (dt) { if (!(dt > 0)) return; if (dt > 0.1) dt = 0.1; for (var i = 0; i < 2; i++) { var c = this.ch[i]; if (c.t >= 1) continue; c.t = Math.min(1, c.t + dt / 0.3); c.cur = mix(c.from, c.to, c.t); c.curA = c.fromA + (c.toA - c.fromA) * c.t; } };
  LedFade.prototype.draw = function (out, x, y) { for (var i = 0; i < 2; i++) { var c = this.ch[i], cx = x + i * 22; out.add(Disc, cx, y, 9, 0, withAlpha(c.cur, c.curA * 0.22)); out.add(Disc, cx, y, 5, 0, withAlpha(c.cur, c.curA)); } };

  return { W: W, H: H, kBands: kBands, pal: pal, Led: Led, ledColors: ledColors, ledColor: ledColor, parseWav: parseWav, Analyzer: Analyzer, List: List, Synthwave: Synthwave, Tunnel: Tunnel, Console: Console, LedFade: LedFade, drawSoundCheck: drawSoundCheck, monoWarn: monoWarn, withAlpha: withAlpha, mix: mix, css: css, Line: Line, Rect: Rect, Disc: Disc, Ring: Ring };
})();
if (typeof module !== 'undefined') module.exports = ZP;
