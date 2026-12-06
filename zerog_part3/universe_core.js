// JS port of include/zerog/universe.h (layout, flight, projection, warp). Used by the browser demo and checked
// against the C++ by demo/parity.js. Keep it line-for-line with the header; the header is the source of truth.
(function (root) {
  'use strict';
  const K = { planetRadius: 1.0, minGap: 0.6, baseSpeed: 3.0, minLogScale: -9.0, maxLogScale: 4.1, bank: 0.15, near: 0.05, farFade: 400.0, reachPx: 60.0 };
  const hash32 = (h) => { h = (h ^ (h >>> 16)) >>> 0; h = Math.imul(h, 0x7feb352d) >>> 0; h = (h ^ (h >>> 15)) >>> 0; h = Math.imul(h, 0x846ca68b) >>> 0; h = (h ^ (h >>> 16)) >>> 0; return h; };
  const hashStr = (s) => { let h = 2166136261; for (let i = 0; i < s.length; i++) { h = (h ^ (s.charCodeAt(i) & 255)) >>> 0; h = Math.imul(h, 16777619) >>> 0; } return h >>> 0; };
  const u = (h) => (h >>> 8) / 16777216;
  const letterOf = (c) => { const x = typeof c === 'string' ? c.charCodeAt(0) : c; if (x >= 65 && x <= 90) return String.fromCharCode(x); if (x >= 97 && x <= 122) return String.fromCharCode(x - 32); return '#'; };
  const dist = (a, b) => { const dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z; return Math.sqrt(dx * dx + dy * dy + dz * dz); };

  class Universe {
    build(keys) {
      const n = keys ? keys.length : 0; this.planets = []; this.galaxies = []; this.targets = [];
      for (let i = 0; i < n; i++) { const k = keys[i]; this.planets.push({ pos: { x: 0, y: 0, z: 0 }, radius: K.planetRadius * (0.85 + 0.3 * u(hash32((k.seed ^ 0xA5A5A5A5) >>> 0))), seed: k.seed >>> 0, galaxy: 0, letter: letterOf(k.letter) }); }
      const groups = Array.from({ length: 28 }, () => []);
      for (let i = 0; i < n; i++) { const L = this.planets[i].letter; const g = keys[i].recent ? 0 : (L === '#' ? 27 : 1 + (L.charCodeAt(0) - 65)); groups[g].push(i); }
      const members = [];
      for (let g = 0; g < 28; g++) {
        if (groups[g].length === 0 && g !== 0) continue;
        this.galaxies.push({ center: { x: 0, y: 0, z: 0 }, radius: this._layoutGroup(groups[g]), label: g === 0 ? '*' : (g === 27 ? '#' : String.fromCharCode(65 + g - 1)) });
        members.push(groups[g]);
      }
      for (let k = 1; k < this.galaxies.length; k++) {
        const theta = k * 2.399963229728653; let R = this.galaxies[0].radius + this.galaxies[k].radius + 8.0; let c = null;
        for (let guard = 0; guard < 100000; guard++, R += 3.0) {
          const zj = (u(hash32((Math.imul(k, 7919) + 11) >>> 0)) - 0.5) * R * 0.8;
          c = { x: R * Math.cos(theta), y: R * Math.sin(theta) * 0.6, z: zj };
          let clear = true; for (let j = 0; j < k && clear; j++) clear = dist(c, this.galaxies[j].center) >= this.galaxies[k].radius + this.galaxies[j].radius + 8.0;
          if (clear) break;
        }
        this.galaxies[k].center = c;
      }
      for (let k = 0; k < this.galaxies.length; k++) for (const i of members[k]) { const p = this.planets[i], c = this.galaxies[k].center; p.pos = { x: p.pos.x + c.x, y: p.pos.y + c.y, z: p.pos.z + c.z }; p.galaxy = k; }
      if (groups[0].length) this.targets.push({ label: '*', planet: groups[0][0] });
      for (let g = 1; g < 28; g++) if (groups[g].length) this.targets.push({ label: g === 27 ? '#' : String.fromCharCode(65 + g - 1), planet: groups[g][0] });
      const r0 = this.galaxies.length ? this.galaxies[0].radius : 0; this.home = { x: 0, y: 0, z: -(Math.max(r0, 3.0) * 1.8 + 4.0) };
    }
    _layoutGroup(idx) {
      const c = idx.length; let G = 2.2 * Math.cbrt(Math.max(c, 1)) + 1.8, enclose = 0;
      for (let a = 0; a < c; a++) {
        const p = this.planets[idx[a]];
        for (let attempt = 0; ; attempt++) {
          if (attempt > 0 && attempt % 40 === 0) G *= 1.08;
          const h = hash32((p.seed ^ Math.imul(attempt, 0x9E3779B1)) >>> 0);
          const zc = 2.0 * u(hash32((h + 1) >>> 0)) - 1.0, phi = 2.0 * Math.PI * u(hash32((h + 2) >>> 0)), rr = Math.sqrt(Math.max(0.0, 1.0 - zc * zc));
          const r = G * Math.cbrt(u(hash32((h + 3) >>> 0)));
          const cand = { x: r * rr * Math.cos(phi), y: r * rr * Math.sin(phi), z: r * zc };
          let ok = true; for (let b = 0; b < a && ok; b++) { const q = this.planets[idx[b]]; ok = dist(cand, q.pos) >= p.radius + q.radius + K.minGap; }
          if (ok) { p.pos = cand; break; }
        }
        enclose = Math.max(enclose, Math.sqrt(p.pos.x * p.pos.x + p.pos.y * p.pos.y + p.pos.z * p.pos.z) + p.radius);
      }
      return enclose;
    }
  }

  const cl = (v, lim) => (Number.isFinite(v) ? Math.max(-lim, Math.min(lim, v)) : 0);
  const clampL = (v) => (Number.isFinite(v) ? Math.max(K.minLogScale, Math.min(K.maxLogScale, v)) : 0);

  class Flight {
    constructor(uni) { this.uni = uni; this.vel = { x: 0, y: 0, z: 0 }; this.roll = 0; this.Loff = 0; this.warp = { on: false }; this.hud = { focus: -1, distance: 0, scaleLog10: 0 }; this.setPos(uni.home); }
    setPos(p) { this.pos = { x: p.x, y: p.y, z: p.z }; this.vel = { x: 0, y: 0, z: 0 }; this.warp = { on: false }; this.Loff = 0; this.L = this._autoL(p); }
    get scale() { return Math.exp(this.L); }
    get warping() { return this.warp.on; }
    get speed() { return Math.hypot(this.vel.x, this.vel.y, this.vel.z); }
    nearestSurface() { return this._surfaceAt(this.pos); }
    _surfaceAt(p) { let m = 1e300; for (const q of this.uni.planets) m = Math.min(m, dist(p, q.pos) - q.radius); return m; }
    _autoL(p) { const d = this._surfaceAt(p); return d > 1e200 ? 0.0 : clampL(Math.log(Math.max(0.35 * d, 1e-12))); }
    _collide() {
      for (const q of this.uni.planets) {
        let dx = this.pos.x - q.pos.x, dy = this.pos.y - q.pos.y, dz = this.pos.z - q.pos.z; const d = Math.sqrt(dx * dx + dy * dy + dz * dz), minD = q.radius * 1.02;
        if (d >= minD) continue;
        if (d < 1e-9) { dx = 0; dy = 0; dz = -1; } else { dx /= d; dy /= d; dz /= d; }
        this.pos = { x: q.pos.x + dx * minD, y: q.pos.y + dy * minD, z: q.pos.z + dz * minD };
        const vn = this.vel.x * dx + this.vel.y * dy + this.vel.z * dz; if (vn < 0) { this.vel.x -= vn * dx; this.vel.y -= vn * dy; this.vel.z -= vn * dz; }
      }
    }
    _startWarp(end) {
      const d = dist(this.pos, end);
      this.warp = { on: true, a: { ...this.pos }, b: end, L0: this.L, L1: this._autoL(end), t: 0, dur: Math.min(6.0, 1.2 + 0.9 * Math.log(1.0 + d)), bump: Math.min(3.0, 0.5 * Math.log(1.0 + d)) };
      this.vel = { x: 0, y: 0, z: 0 };
    }
    warpTo(planet) {
      if (planet < 0 || planet >= this.uni.planets.length) return;
      const pl = this.uni.planets[planet]; let end = { x: pl.pos.x, y: pl.pos.y, z: pl.pos.z - 3.0 * pl.radius };
      for (const m of [3.0, 4.5, 7.0, 10.0]) {
        const c = { x: pl.pos.x, y: pl.pos.y, z: pl.pos.z - m * pl.radius }; let clear = true;
        for (let i = 0; i < this.uni.planets.length && clear; i++) { if (i === planet) continue; const q = this.uni.planets[i]; clear = dist(c, q.pos) - q.radius >= 0.3; }
        if (clear) { end = c; break; }
      }
      this._startWarp(end);
    }
    goHome() { this._startWarp({ ...this.uni.home }); }
    step(dt, raw) {
      dt = (dt > 0 && Number.isFinite(dt)) ? Math.min(dt, 0.1) : 0.0;
      const inp = { sx: cl(raw.sx || 0, 1), sy: cl(raw.sy || 0, 1), z: cl(raw.z || 0, 1), shrink: cl(raw.shrink || 0, 1), pinch: cl(raw.pinch || 0, 0.5), dragX: cl(raw.dragX || 0, 1), dragY: cl(raw.dragY || 0, 1) };
      if (raw.home) this.goHome(); else if (raw.warp) this.warpTo(raw.warpTarget);
      const moving = Math.abs(inp.sx) > 0.05 || Math.abs(inp.sy) > 0.05 || Math.abs(inp.z) > 0.05 || Math.abs(inp.shrink) > 0.05 || Math.abs(inp.pinch) > 0 || inp.dragX !== 0 || inp.dragY !== 0;
      const rollTarget = K.bank * inp.sx;
      if (this.warp.on && !(moving && !raw.home && !raw.warp)) {
        const w = this.warp; w.t += dt; const uu = Math.min(1.0, w.t / w.dur), s = uu * uu * (3 - 2 * uu);
        this.pos = { x: w.a.x + (w.b.x - w.a.x) * s, y: w.a.y + (w.b.y - w.a.y) * s, z: w.a.z + (w.b.z - w.a.z) * s };
        this.L = clampL(w.L0 + (w.L1 - w.L0) * s + w.bump * Math.sin(Math.PI * s));
        this.vel = { x: 0, y: 0, z: 0 }; this._collide(); this.roll += (0 - this.roll) * (1 - Math.exp(-dt * 5));
        if (uu >= 1.0) { w.on = false; this.pos = { ...w.b }; this._collide(); this.Loff = 0; this.L = clampL(w.L1); }
        return;
      }
      if (this.warp.on) { this.warp.on = false; this.vel = { x: 0, y: 0, z: 0 }; }
      const sc = Math.exp(this.L); let wx = inp.sx, wy = inp.sy, wz = inp.z; const m = Math.sqrt(wx * wx + wy * wy + wz * wz);
      if (m > 1.0) { wx /= m; wy /= m; wz /= m; }
      const k = 1 - Math.exp(-dt * 6.0), v = sc * K.baseSpeed;
      this.vel.x += (wx * v - this.vel.x) * k; this.vel.y += (wy * v - this.vel.y) * k; this.vel.z += (wz * v - this.vel.z) * k;
      this.pos.x += this.vel.x * dt + -inp.dragX * sc * 12.0; this.pos.y += this.vel.y * dt + inp.dragY * sc * 12.0; this.pos.z += this.vel.z * dt;
      this._collide();
      if (inp.shrink !== 0) this.Loff -= inp.shrink * dt * 1.5; else this.Loff *= Math.exp(-dt * 2.0);
      this.Loff = Math.max(-5.0, Math.min(5.0, this.Loff + inp.pinch));
      this.L = clampL(this.L + (clampL(this._autoL(this.pos) + this.Loff) - this.L) * (1 - Math.exp(-dt * 2.5)));
      this.roll += (rollTarget - this.roll) * (1 - Math.exp(-dt * 5));
    }
    project(w, h) {
      const out = [], stars = []; this.hud = { focus: -1, distance: 0, scaleLog10: this.L / 2.302585092994046 };
      const cx = w * 0.5, cy = h * 0.5, f = 0.9 * h, sc = Math.exp(this.L), cr = Math.cos(this.roll), sr = Math.sin(this.roll);
      const pls = this.uni.planets;
      for (let i = 0; i < pls.length; i++) {
        const p = pls[i], rx = p.pos.x - this.pos.x, ry = p.pos.y - this.pos.y, dz = p.pos.z - this.pos.z;
        if (!(dz > K.near * sc)) continue;
        const x0 = f * rx / dz, y0 = -f * ry / dz, rad = f * p.radius / dz, sx = cx + x0 * cr - y0 * sr, sy = cy + x0 * sr + y0 * cr;
        if (!Number.isFinite(sx) || !Number.isFinite(sy) || !Number.isFinite(rad) || rad < 0.4) continue;
        if (sx + rad < 0 || sx - rad > w || sy + rad < 0 || sy - rad > h) continue;
        const rel = dz / sc, a = rel <= K.farFade ? 1.0 : Math.max(0.0, 1.0 - (rel - K.farFade) / (2 * K.farFade));
        if (a <= 0) continue;
        out.push({ sx, sy, sr: rad, depth: dz, alpha: a, index: i, focused: false, reachable: false });
      }
      out.sort((a, b) => b.depth - a.depth);
      let inside = -1, near = -1, best = 1.2;
      for (let k = 0; k < out.length; k++) { const d = out[k], ratio = Math.hypot(d.sx - cx, d.sy - cy) / Math.max(1e-6, d.sr); if (ratio <= 1.0) inside = k; else if (ratio < best) { best = ratio; near = k; } }
      const fk = inside >= 0 ? inside : near;
      if (fk >= 0) { const d = out[fk]; d.focused = true; d.reachable = d.sr >= K.reachPx; this.hud.focus = d.index; this.hud.distance = dist(this.pos, pls[d.index].pos) - pls[d.index].radius; }
      const relv = Math.max(-1.0, Math.min(1.0, this.vel.z / (sc * K.baseSpeed)));
      for (let i = 0; i < 200; i++) {
        const hh = hash32((Math.imul(i, 2654435761) + 17) >>> 0), ang = 2.0 * Math.PI * u(hh), layer = 0.25 + 0.75 * u(hash32((hh + 1) >>> 0)), r0 = u(hash32((hh + 2) >>> 0));
        let rr = r0 + this.pos.z * 0.002 * layer; rr -= Math.floor(rr);
        const rad = rr * rr * 0.7 * w, x0 = Math.cos(ang) * rad, y0 = Math.sin(ang) * rad, sx = cx + x0 * cr - y0 * sr, sy = cy + x0 * sr + y0 * cr;
        if (sx < 0 || sx >= w || sy < 0 || sy >= h || !Number.isFinite(sx) || !Number.isFinite(sy)) continue;
        stars.push({ sx, sy, len: Math.max(0, relv) * 14.0 * rr * layer, bright: (0.3 + 0.7 * layer) * Math.min(1.0, rr * 3.0) });
      }
      return { items: out, stars };
    }
  }
  const api = { K, hash32, hashStr, letterOf, Universe, Flight, dist };
  if (typeof module !== 'undefined' && module.exports) module.exports = api; else root.ZU = api;
})(typeof self !== 'undefined' ? self : this);
