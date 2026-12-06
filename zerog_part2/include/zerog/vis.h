// Visualizer scenes for ZERO-G PLAYER. Scenes do not draw; they emit simple primitives into a PrimList that the app
// renders with vita2d (and the browser demo renders with canvas). Header-only, platform-free, tested on PC.
#pragma once
#include <cmath>
#include <cstdint>
#include "zerog/analyzer.h"
#include "zerog/palette.h"
#include "zerog/wav.h"

namespace zerog {
namespace vis {

constexpr float kW = 960.f, kH = 544.f;
constexpr int kMaxPrims = 1500;
enum Kind : uint8_t { Line = 0, Rect = 1, Disc = 2, Ring = 3 };   // Line x0,y0->x1,y1 | Rect x0,y0..x1,y1 | Disc centre x0,y0 radius x1 | Ring centre x0,y0 radius x1 thickness y1
struct Prim { Kind kind; float x0, y0, x1, y1; uint32_t col; };

class PrimList {
 public:
  void clear() { n_ = 0; }
  int size() const { return n_; }
  const Prim& at(int i) const { return p_[i]; }
  bool add(Kind k, float x0, float y0, float x1, float y1, uint32_t col) {
    if (n_ >= kMaxPrims) return false;
    p_[n_++] = Prim{k, fin(x0), fin(y0), fin(x1), fin(y1), col}; return true;
  }
 private:
  static float fin(float v) { return (v == v && v > -1e6f && v < 1e6f) ? v : 0.f; }
  Prim p_[kMaxPrims]; int n_ = 0;
};

inline float c01(float v) { return v == v ? (v < 0.f ? 0.f : (v > 1.f ? 1.f : v)) : 0.f; }
inline float bass(const analyze::Readout& r) { float s = 0; for (int i = 0; i < 7; ++i) s += c01(r.bands[i]); return s / 7.f; }
inline float fract(float v) { return v - std::floor(v); }
inline float hash(uint32_t n) { n ^= n >> 16; n *= 0x7feb352du; n ^= n >> 15; n *= 0x846ca68bu; n ^= n >> 16; return float(n & 0xFFFFFF) / 16777216.f; }

// Scene 1: synthwave horizon. Rubellite sun, sapphire grid, spectrum bars on the horizon.
class Synthwave {
 public:
  void frame(const analyze::Readout& r, float dt, PrimList& out) {
    if (!(dt > 0.f) || dt > 0.25f) dt = dt > 0.25f ? 0.25f : 0.f;
    const float b = bass(r); lvl_ += (b - lvl_) * (1.f - std::exp(-dt * 6.f));
    speed_ = 0.12f + 0.9f * lvl_; scroll_ = fract(scroll_ + speed_ * dt);
    const float hy = 300.f, cx = kW * 0.5f;
    for (int i = 0; i < 12; ++i) { const float t = float(i) / 11.f; out.add(Rect, 0, hy * float(i) / 12.f, kW, hy * float(i + 1) / 12.f + 1.f, pal::mix(pal::graphite, pal::mix(pal::amethyst, pal::rubellite, t), 0.10f + 0.34f * t * t)); }
    const float sr = 92.f + 14.f * lvl_, sy = hy - 52.f;
    for (int k = 0; k < 24; ++k) {
      const float y0 = sy - sr + 2.f * sr * float(k) / 24.f, y1 = sy - sr + 2.f * sr * float(k + 1) / 24.f, dy = 0.5f * (y0 + y1) - sy;
      if (k >= 12 && (k % 3) == 2) continue;   // slits in the lower half
      const float hw = std::sqrt(std::fmax(0.f, sr * sr - dy * dy)); const float tt = (dy + sr) / (2.f * sr);
      out.add(Rect, cx - hw, y0, cx + hw, y1, pal::mix(pal::citrine, pal::rubellite, tt * 0.9f + 0.1f * lvl_));
    }
    out.add(Rect, 0, hy, kW, kH, pal::panel);
    for (int i = -10; i <= 10; ++i) out.add(Line, cx + float(i) * 14.f, hy, cx + float(i) * 150.f, kH, pal::withAlpha(pal::sapphire, 0.75f));
    for (int k = 0; k < 12; ++k) { const float d = (float(k) + scroll_) / 12.f; const float y = hy + (kH - hy) * d * d; out.add(Line, 0, y, kW, y, pal::withAlpha(pal::sapphire, 0.25f + 0.6f * d)); }
    // One set of 3D levelers: extruded bars in three jewel zones, LED segment cuts, bright caps, falling peak caps, reflection in the floor.
    const float bw = 20.f, gap = 2.f, x0 = cx - 0.5f * float(analyze::kBands) * (bw + gap), maxH = 120.f, dep = 6.f, z1 = 6.f + maxH * 0.5f, z2 = 6.f + maxH * 0.8f;
    float hs[analyze::kBands];
    for (int i = 0; i < analyze::kBands; ++i) {
      const float v = c01(r.bands[i]); cap_[i] = std::fmax(v, cap_[i] - 0.45f * dt); hs[i] = 6.f + maxH * v;
      const float x = x0 + float(i) * (bw + gap), h = hs[i]; const uint32_t c = pal::mix(pal::sapphire, pal::amethyst, float(i) / 31.f);
      out.add(Rect, x + dep, hy - h - dep, x + bw + dep, hy - dep, pal::mix(pal::graphite, c, 0.42f));
      out.add(Rect, x, hy - std::fmin(h, z1), x + bw, hy, c);
      if (h > z1) out.add(Rect, x, hy - std::fmin(h, z2), x + bw, hy - z1, pal::mix(c, pal::rubellite, 0.45f));
      if (h > z2) out.add(Rect, x, hy - h, x + bw, hy - z2, pal::rubellite);
      out.add(Rect, x, hy + 2.f, x + bw, hy + 2.f + h * 0.35f, pal::withAlpha(c, 0.2f));
    }
    for (int i = 0; i < analyze::kBands; ++i) {
      const float x = x0 + float(i) * (bw + gap), h = hs[i], ch = 6.f + maxH * cap_[i]; const uint32_t c = pal::mix(pal::sapphire, pal::amethyst, float(i) / 31.f);
      for (float y = hy - 6.f; y > hy - h; y -= 6.f) out.add(Rect, x, y - 1.f, x + bw, y + 1.f, pal::withAlpha(pal::graphite, 0.8f));   // LED segment cuts
      out.add(Rect, x, hy - h - 3.f, x + bw, hy - h, pal::mix(c, pal::moonstone, 0.7f));
      if (ch > h + 5.f) out.add(Rect, x, hy - ch - 2.f, x + bw, hy - ch, pal::withAlpha(pal::moonstone, 0.9f));
    }
    out.add(Line, 0, hy, kW, hy, pal::withAlpha(pal::moonstone, 0.55f));
  }
  float speed() const { return speed_; }
 private:
  float lvl_ = 0.f, speed_ = 0.12f, scroll_ = 0.f, cap_[analyze::kBands] = {0};
};

// Scene 2: ZERO-G star tunnel. Pearl-grey rings with amethyst and sapphire accents, emerald and ruby bubbles.
class Tunnel {
 public:
  void frame(const analyze::Readout& r, float dt, PrimList& out) {
    if (!(dt > 0.f) || dt > 0.25f) dt = dt > 0.25f ? 0.25f : 0.f;
    const float b = bass(r); lvl_ += (b - lvl_) * (1.f - std::exp(-dt * 5.f));
    speed_ = 0.025f + 0.17f * lvl_; pos_ = fract(pos_ + speed_ * dt); rot_ += (0.012f + 0.04f * lvl_) * dt; if (rot_ > 6.2831853f) rot_ -= 6.2831853f;
    const float cx = kW * 0.5f, cy = kH * 0.5f, two = 6.2831853f;
    out.add(Rect, 0, 0, kW, kH, pal::graphite);
    for (int i = 0; i < 80; ++i) { const float a = hash(uint32_t(i) * 3u + 1u) * two, z = fract(hash(uint32_t(i) * 3u + 2u) + pos_ * 0.6f); const float rr = 20.f + 520.f * z * z; const float s = 1.f + 2.f * z;
      out.add(Rect, cx + std::cos(a + rot_) * rr, cy + std::sin(a + rot_) * rr * 0.62f, cx + std::cos(a + rot_) * rr + s, cy + std::sin(a + rot_) * rr * 0.62f + s, pal::withAlpha(pal::moonstone, 0.15f + 0.6f * z)); }
    for (int i = 0; i < 40; ++i) { const float a = float(i) * two / 40.f + rot_; out.add(Line, cx + std::cos(a) * 24.f, cy + std::sin(a) * 24.f * 0.62f, cx + std::cos(a) * 640.f, cy + std::sin(a) * 640.f * 0.62f, pal::withAlpha(pal::dim, 0.14f)); }
    for (int k = 0; k < 16; ++k) {
      const float z = fract(float(k) / 16.f + pos_); const float rr = 8.f + 560.f * z * z; const uint32_t base = (k % 4 == 0) ? pal::amethyst : ((k % 7 == 3) ? pal::sapphire : pal::text);
      out.add(Ring, cx, cy, rr, 1.f + 3.f * z, pal::withAlpha(base, 0.12f + 0.8f * z));
    }
    for (int i = 0; i < 10; ++i) {
      const float amp = c01(r.bands[(i * 3) % analyze::kBands]); const float z = fract(float(i) * 0.137f + pos_ * 0.8f); const float a = float(i) * 2.399963f + rot_ * 2.f; const float rr = 30.f + 330.f * z;
      out.add(Disc, cx + std::cos(a) * rr, cy + std::sin(a) * rr * 0.62f, (4.f + 16.f * amp) * (0.4f + z), 0.f, pal::withAlpha((i & 1) ? pal::ruby : pal::emerald, 0.25f + 0.55f * z));
    }
  }
  float speed() const { return speed_; }
 private:
  float lvl_ = 0.f, speed_ = 0.025f, pos_ = 0.f, rot_ = 0.f;
};

// Scene 3: Console. Clean hi-fi look: brushed graphite, silver bezel, one orange accent, a single bank of 3D segmented levelers,
// with a slow light sweep along the bezel, drifting dust and jewel-tinted glints on loud peaks.
class Console {
 public:
  void frame(const analyze::Readout& r, float dt, PrimList& out) {
    if (!(dt > 0.f) || dt > 0.25f) dt = dt > 0.25f ? 0.25f : 0.f;
    t_ += dt; const float W = kW, H = kH;
    out.add(Rect, 0, 0, W, H, pal::graphite);
    for (int i = 0; i < 10; ++i) out.add(Rect, 0, H * float(i) / 10.f, W, H * float(i + 1) / 10.f + 1.f, pal::mix(pal::rgb(0x1D, 0x1E, 0x23), pal::rgb(0x11, 0x12, 0x15), float(i) / 9.f));
    for (int i = 0; i < 36; ++i) { const float y = hash(uint32_t(i) * 7u + 3u) * H; out.add(Line, 0, y, W, y, pal::withAlpha(pal::moonstone, 0.03f + 0.03f * hash(uint32_t(i) * 7u + 4u))); }
    for (int i = 0; i < 24; ++i) {
      const float x = hash(uint32_t(i) * 5u + 1u) * W, y = hash(uint32_t(i) * 5u + 2u) * 170.f, a = 0.1f + 0.35f * (0.5f + 0.5f * std::sin(t_ * (0.7f + hash(uint32_t(i) * 5u + 3u)) + float(i)));
      out.add(Rect, x, y, x + 2.f, y + 2.f, pal::withAlpha((i % 3 == 0) ? pal::amethyst : ((i % 3 == 1) ? pal::sapphire : pal::moonstone), a));
    }
    out.add(Rect, 66, 150, 126, 153, pal::orange);
    out.add(Rect, 66, 182, 894, 478, pal::mix(pal::silver, pal::graphite, 0.55f)); out.add(Rect, 68, 184, 892, 476, pal::mix(pal::silver, pal::graphite, 0.35f)); out.add(Rect, 76, 192, 884, 468, pal::recess);
    out.add(Line, 68, 184, 892, 184, pal::withAlpha(pal::moonstone, 0.5f)); out.add(Line, 68, 184, 68, 476, pal::withAlpha(pal::moonstone, 0.25f)); out.add(Line, 68, 476, 892, 476, pal::withAlpha(pal::recess, 0.8f));
    const int segs = 48; const float sw = 776.f / float(segs);
    auto meter = [&](float by, float db) {
      const float lit = c01((db + 60.f) / 60.f) * float(segs);
      for (int i = 0; i < segs; ++i) { const float f = float(i) / float(segs - 1); const uint32_t c = f < 0.75f ? pal::mix(pal::silver, pal::graphite, 0.1f) : (f < 0.9f ? pal::mix(pal::silver, pal::orange, 0.5f) : pal::orange); out.add(Rect, 92.f + float(i) * sw + 1.f, by, 92.f + float(i + 1) * sw, by + 9.f, (float(i) + 0.5f <= lit) ? c : pal::withAlpha(c, 0.14f)); }
    };
    meter(204.f, r.rmsDb); meter(220.f, r.peakDb);
    { const int hs = int(c01((r.peakHoldDb + 60.f) / 60.f) * float(segs - 1) + 0.5f); out.add(Rect, 92.f + float(hs) * sw + 1.f, 202.f, 92.f + float(hs + 1) * sw, 231.f, pal::withAlpha(pal::moonstone, 0.85f)); }
    const float base = 442.f, maxH = 168.f, pitch = 776.f / float(analyze::kBands), bw = 18.f, dep = 5.f, z1 = 6.f + maxH * 0.6f, z2 = 6.f + maxH * 0.85f; float hs[analyze::kBands], vv[analyze::kBands];
    for (int i = 0; i < analyze::kBands; ++i) {
      const float v = c01(r.bands[i]); vv[i] = v; cap_[i] = std::fmax(v, cap_[i] - 0.5f * dt); const float h = 6.f + maxH * v; hs[i] = h; const float x = 92.f + float(i) * pitch;
      const uint32_t c = pal::mix(pal::silver, pal::mix(pal::sapphire, pal::amethyst, float(i) / 31.f), 0.22f);
      out.add(Rect, x + dep, base - h - dep, x + bw + dep, base - dep, pal::mix(pal::recess, c, 0.4f));
      out.add(Rect, x, base - std::fmin(h, z1), x + bw, base, c);
      if (h > z1) out.add(Rect, x, base - std::fmin(h, z2), x + bw, base - z1, pal::mix(c, pal::moonstone, 0.25f));
      if (h > z2) out.add(Rect, x, base - h, x + bw, base - z2, pal::orange);
      out.add(Rect, x, base + 2.f, x + bw, base + 2.f + std::fmin(h * 0.18f, 24.f), pal::withAlpha(c, 0.2f));
    }
    for (float y = base - 5.f; y > base - maxH - 12.f; y -= 5.f) out.add(Line, 92.f, y, 868.f, y, pal::withAlpha(pal::recess, 0.9f));
    const uint32_t jewel[4] = {pal::sapphire, pal::emerald, pal::amethyst, pal::rubellite};
    for (int i = 0; i < analyze::kBands; ++i) {
      const float x = 92.f + float(i) * pitch, h = hs[i], ch = 6.f + maxH * cap_[i]; const uint32_t c = pal::mix(pal::silver, pal::mix(pal::sapphire, pal::amethyst, float(i) / 31.f), 0.22f);
      out.add(Rect, x, base - h - 2.f, x + bw, base - h, pal::mix(c, pal::moonstone, 0.7f));
      if (ch > h + 4.f) out.add(Rect, x, base - ch - 2.f, x + bw, base - ch, pal::orange);
      if (vv[i] > 0.8f) { const float gx = x + bw * 0.5f, gy = base - h - 2.f, gl = 6.f + 10.f * (vv[i] - 0.8f) * 5.f; const uint32_t g = jewel[(i + int(t_ * 2.f)) & 3];
        out.add(Line, gx - gl, gy, gx + gl, gy, pal::withAlpha(g, 0.8f)); out.add(Line, gx, gy - gl, gx, gy + gl, pal::withAlpha(g, 0.8f)); out.add(Disc, gx, gy, 2.5f, 0.f, pal::withAlpha(pal::moonstone, 0.9f)); }
    }
    { const float s = fract(t_ * 0.07f) * 1100.f - 150.f, x0 = std::fmax(66.f, s), x1 = std::fmin(894.f, s + 110.f); if (x1 > x0) out.add(Rect, x0, 184.f, x1, 186.f, pal::withAlpha(pal::moonstone, 0.55f)); }
  }
 private:
  float t_ = 0.f, cap_[analyze::kBands] = {0};
};

// Format LEDs: two glow dots. Colours crossfade over about 0.3 s when the track changes.
inline uint32_t ledColor(wav::Led l) {
  switch (l) { case wav::LedGrey: return pal::dim; case wav::LedCitrine: return pal::citrine; case wav::LedAquamarine: return pal::aquamarine; case wav::LedMoonstone: return pal::moonstone; default: return pal::dim; }
}
class LedFade {
 public:
  void set(wav::LedPair target, bool snap = false) { setOne(r_, target.rate, snap); setOne(d_, target.depth, snap); }
  void update(float dt) { if (!(dt > 0.f)) return; if (dt > 0.1f) dt = 0.1f; stepOne(r_, dt); stepOne(d_, dt); }
  uint32_t rate() const { return pal::withAlpha(r_.cur, r_.curA); }
  uint32_t depth() const { return pal::withAlpha(d_.cur, d_.curA); }
  void draw(PrimList& out, float x, float y) const {
    const uint32_t c[2] = {rate(), depth()};
    for (int i = 0; i < 2; ++i) {
      const float cx = x + float(i) * 22.f, a = float((c[i] >> 24) & 255u) / 255.f;
      out.add(Disc, cx, y, 9.f, 0.f, pal::withAlpha(c[i], a * 0.22f)); out.add(Disc, cx, y, 5.f, 0.f, pal::withAlpha(c[i], a));
    }
  }
 private:
  struct Chan { wav::Led target = wav::LedOff; uint32_t from = pal::dim, to = pal::dim, cur = pal::dim; float fromA = 0.f, toA = 0.f, curA = 0.f, t = 1.f; };
  static void setOne(Chan& c, wav::Led l, bool snap) {
    if (l == c.target && !snap) return;
    c.target = l; c.from = c.cur; c.fromA = c.curA; c.toA = l == wav::LedOff ? 0.f : 1.f;
    c.to = (l == wav::LedOff || c.fromA <= 0.001f) ? (l == wav::LedOff ? c.cur : ledColor(l)) : ledColor(l);
    if (c.fromA <= 0.001f && l != wav::LedOff) c.from = c.to;   // fading in from nothing: only the brightness moves
    c.t = 0.f; if (snap) { c.cur = c.to; c.curA = c.toA; c.t = 1.f; }
  }
  static void stepOne(Chan& c, float dt) { if (c.t >= 1.f) return; c.t += dt / 0.3f; if (c.t > 1.f) c.t = 1.f; c.cur = pal::mix(c.from, c.to, c.t); c.curA = c.fromA + (c.toA - c.fromA) * c.t; }
  Chan r_, d_;
};

// Sound check overlay: peak and RMS bars with a hold tick, a 32-band strip, correlation meter with a mono warning.
inline bool monoWarn(const analyze::Readout& r) { return r.correlation < -0.1f && r.rmsDb > -60.f; }
inline uint32_t meterColor(float db) {   // emerald up to -18 dBFS, through citrine at -6, to ruby at 0
  if (db < -18.f) return pal::emerald;
  if (db < -6.f) return pal::mix(pal::emerald, pal::citrine, (db + 18.f) / 12.f);
  return pal::mix(pal::citrine, pal::ruby, (db + 6.f) / 6.f);
}
inline void drawSoundCheck(PrimList& out, const analyze::Readout& r, float x, float y, float w, float h) {
  out.add(Rect, x, y, x + w, y + h, pal::withAlpha(pal::graphite, 0.88f)); out.add(Rect, x, y, x + w, y + 3.f, pal::rubellite);
  out.add(Line, x, y, x, y + h, pal::withAlpha(pal::dim, 0.5f)); out.add(Line, x + w, y, x + w, y + h, pal::withAlpha(pal::dim, 0.5f)); out.add(Line, x, y + h, x + w, y + h, pal::withAlpha(pal::dim, 0.5f));
  const int segs = 30; const float sw = (w - 24.f) / float(segs);
  auto meter = [&](float by, float db) {
    const float lit = c01((db + 60.f) / 60.f) * float(segs);
    for (int i = 0; i < segs; ++i) { const uint32_t c = meterColor(-60.f + 60.f * float(i) / float(segs - 1)); out.add(Rect, x + 12.f + float(i) * sw + 1.f, by, x + 12.f + float(i + 1) * sw, by + 12.f, (float(i) + 0.5f <= lit) ? c : pal::withAlpha(c, 0.14f)); }
  };
  meter(y + 16.f, r.rmsDb); meter(y + 34.f, r.peakDb);
  { int hs = int(c01((r.peakHoldDb + 60.f) / 60.f) * float(segs - 1) + 0.5f); const float hx = x + 12.f + float(hs) * sw; out.add(Rect, hx + 1.f, y + 32.f, hx + sw, y + 48.f, pal::moonstone); }
  for (int k = 0; k < 5; ++k) { const float tx = x + 12.f + (w - 24.f) * float(k) / 5.f * 0.8f + (w - 24.f) * 0.2f * (k == 4 ? 1.f : 0.f); out.add(Line, tx, y + 50.f, tx, y + 54.f, pal::dim); }
  const float bw = (w - 24.f) / float(analyze::kBands), by0 = y + h - 56.f, maxH = h - 160.f;
  for (int i = 0; i < analyze::kBands; ++i) {
    const float v = c01(r.bands[i]), bh = 4.f + maxH * v, bx = x + 12.f + bw * float(i); const uint32_t c = pal::mix(pal::sapphire, pal::amethyst, float(i) / 31.f);
    out.add(Rect, bx + 1.f, by0 - bh * 0.5f, bx + bw - 1.f, by0, pal::withAlpha(c, 0.62f)); out.add(Rect, bx + 1.f, by0 - bh, bx + bw - 1.f, by0 - bh * 0.5f, pal::mix(c, pal::moonstone, 0.18f + 0.3f * v));
    out.add(Rect, bx + 1.f, by0 - bh - 3.f, bx + bw - 1.f, by0 - bh, pal::mix(c, pal::moonstone, 0.7f)); const float rf = std::fmin(bh * 0.3f, 18.f); out.add(Rect, bx + 1.f, by0 + 2.f, bx + bw - 1.f, by0 + 2.f + rf, pal::withAlpha(c, 0.18f));
  }
  const float mx = x + w * 0.5f, cw = (w - 24.f) * 0.5f, cy = y + h - 30.f;
  out.add(Rect, x + 12.f, cy, mx, cy + 12.f, pal::withAlpha(pal::ruby, 0.25f)); out.add(Rect, mx, cy, x + w - 12.f, cy + 12.f, pal::withAlpha(pal::emerald, 0.25f)); out.add(Line, mx, cy - 2.f, mx, cy + 14.f, pal::dim);
  const float cpos = mx + cw * (r.correlation == r.correlation ? (r.correlation < -1.f ? -1.f : (r.correlation > 1.f ? 1.f : r.correlation)) : 0.f);
  out.add(Rect, cpos - 3.f, cy - 2.f, cpos + 3.f, cy + 14.f, monoWarn(r) ? pal::ruby : pal::moonstone);
  if (monoWarn(r)) out.add(Rect, x + 12.f, y + h - 10.f, x + w - 12.f, y + h - 6.f, pal::ruby);
}

// Waveform line, at most 128 segments, from mono samples (-1..1).
inline void drawScope(PrimList& out, const float* s, size_t n, float x, float y, float w, float h, uint32_t col) {
  if (!s || n < 2) return;
  const int segs = n < 128 ? int(n) - 1 : 128; float px = x, py = y + 0.5f * h; bool first = true;
  for (int i = 0; i <= segs; ++i) {
    const size_t idx = size_t(double(i) * double(n - 1) / double(segs)); float v = s[idx]; v = v == v ? (v < -1.f ? -1.f : (v > 1.f ? 1.f : v)) : 0.f;
    const float cx = x + w * float(i) / float(segs), cy = y + 0.5f * h - 0.5f * h * v; if (!first) out.add(Line, px, py, cx, cy, col); px = cx; py = cy; first = false;
  }
}

}  // namespace vis
}  // namespace zerog
