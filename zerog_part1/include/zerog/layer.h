// ZERO-G texture generator: one synth layer (oscillator morph, sub, noise, state-variable filter, slow motion and drift) and the mixer that sums
// tracks of two layers each through a texture rack. No allocation while processing. Platform-free, tested on the PC.
// Cost on the Vita is an ESTIMATE until measured (kLayerCostPct444 below).
#pragma once
#include "cascade.h"
#include "engine.h"
#include "texture.h"

namespace zerog {
namespace gen {

constexpr float kLayerCostPct444 = 2.0f;   // ESTIMATE, % of one core at 444 MHz per layer. Measure with an M1-style run.

class Layer {
 public:
  void prepare(double sr, uint64_t seed) { sr_ = float(sr > 8000 ? sr : 48000); rng_ = Rng(seed); reset(); }
  void reset() { phL_ = phR_ = phSub_ = lfo_ = 0.f; ic1_ = ic2_ = ic1r_ = ic2r_ = 0.f; drift_ = driftT_ = 0.f; driftCount_ = 0; }
  void set(const float* p) {   // p points at kLayerParams values in 0..1
    level_ = clamp01(p[kLevel]); level_ *= level_;
    freq_ = 27.5f * std::pow(2.f, 7.f * clamp01(p[kPitch]));                 // 27.5 Hz .. 3520 Hz
    wave_ = clamp01(p[kWave]); cutoff_ = 80.f * std::pow(150.f, clamp01(p[kTone])); reso_ = clamp01(p[kReso]);   // 80 Hz .. 12 kHz
    motion_ = clamp01(p[kMotion]); rate_ = 0.05f * std::pow(160.f, clamp01(p[kRate]));   // 0.05 .. 8 Hz
    driftAmt_ = clamp01(p[kDrift]); sub_ = clamp01(p[kSub]); noise_ = clamp01(p[kNoise]); spread_ = clamp01(p[kSpread]);
  }
  void process(float& l, float& r) {
    if (level_ <= 1e-6f) { l = r = 0.f; return; }
    lfo_ += rate_ / sr_; if (lfo_ >= 1.f) lfo_ -= 1.f; const float lf = std::sin(2.f * kPi * lfo_);
    if (++driftCount_ >= int(sr_ / 8.f)) { driftCount_ = 0; driftT_ = rng_.gauss() * 0.33f; }   // a new slow target eight times a second
    drift_ += (driftT_ - drift_) * (1.f / (sr_ * 0.25f)); const float cents = driftAmt_ * 40.f * drift_;
    const float f = freq_ * std::pow(2.f, cents / 1200.f);
    phL_ += f / sr_; if (phL_ >= 1.f) phL_ -= 1.f; phR_ += f * (1.f + spread_ * 0.012f) / sr_; if (phR_ >= 1.f) phR_ -= 1.f; phSub_ += 0.5f * f / sr_; if (phSub_ >= 1.f) phSub_ -= 1.f;
    const float nl = rng_.range(-1.f, 1.f), nr = rng_.range(-1.f, 1.f), sb = std::sin(2.f * kPi * phSub_) * sub_;
    const float xl = (osc(phL_) + sb) * (1.f - 0.6f * noise_) + nl * noise_ * 0.8f, xr = (osc(phR_) + sb) * (1.f - 0.6f * noise_) + nr * noise_ * 0.8f;
    const float fc = clampf(cutoff_ * std::pow(2.f, motion_ * 1.5f * lf), 40.f, 0.45f * sr_);
    const float g = std::tan(kPi * fc / sr_), k = 2.f - 1.95f * reso_, a1 = 1.f / (1.f + g * (g + k)), a2 = g * a1, a3 = g * a2;
    const float amp = level_ * (1.f - 0.5f * motion_ * (0.5f - 0.5f * lf)) * 0.5f;
    l = svf(xl, g, k, a1, a2, a3, ic1_, ic2_) * amp; r = svf(xr, g, k, a1, a2, a3, ic1r_, ic2r_) * amp;
  }
 private:
  float osc(float ph) const {   // sine -> triangle -> saw as Wave goes 0..2/3, then toward louder noise-like saw stack is left to the Noise dial
    const float s = std::sin(2.f * kPi * ph), t = 4.f * std::fabs(ph - 0.5f) - 1.f, w = 2.f * ph - 1.f;
    const float x = wave_ * 2.f; return x < 1.f ? lerpf(s, t, x) : lerpf(t, w, std::min(1.f, x - 1.f));
  }
  static float svf(float x, float g, float k, float a1, float a2, float a3, float& ic1, float& ic2) {   // TPT state-variable low-pass, stable for any cutoff
    const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3; ic1 = 2.f * v1 - ic1; ic2 = 2.f * v2 - ic2; (void)g; (void)k; return v2;
  }
  float sr_ = 48000.f, level_ = 0, freq_ = 110, wave_ = 0, cutoff_ = 2000, reso_ = 0, motion_ = 0, rate_ = 1, driftAmt_ = 0, sub_ = 0, noise_ = 0, spread_ = 0;
  float phL_ = 0, phR_ = 0, phSub_ = 0, lfo_ = 0, ic1_ = 0, ic2_ = 0, ic1r_ = 0, ic2r_ = 0, drift_ = 0, driftT_ = 0; int driftCount_ = 0; Rng rng_{1};
};

constexpr int kMaxTracks = 4;

struct Track {
  Layer layer[2]; tex::Rack rack; float gain = 0.8f, pan = 0.5f; bool mute = false;
};

class Mixer {
 public:
  void prepare(double sr, uint64_t seed) { for (int t = 0; t < kMaxTracks; ++t) { trk_[t].layer[0].prepare(sr, seed + 101u * t + 1); trk_[t].layer[1].prepare(sr, seed + 101u * t + 2); trk_[t].rack.prepare(sr, seed + 977u * t); } active_ = 1; }
  void setActive(int n) { active_ = std::max(0, std::min(kMaxTracks, n)); }   // the governor lowers this when the CPU runs short
  int active() const { return active_; }
  void setTrack(int t, const ParamSet& p) {
    if (t < 0 || t >= kMaxTracks) return;
    Track& k = trk_[t];
    k.layer[0].set(p.v + layerBase(0)); k.layer[1].set(p.v + layerBase(1));
    for (int s = 0; s < kSlots; ++s) { const float a = clamp01(p.v[slotIndex(s)]); k.rack.amount(s, a); k.rack.enable(s, a > 0.02f); }
  }
  void setMix(int t, float gain, float pan, bool mute) { if (t < 0 || t >= kMaxTracks) return; trk_[t].gain = clamp01(gain); trk_[t].pan = clamp01(pan); trk_[t].mute = mute; }
  void process(float* l, float* r, int n) {
    for (int i = 0; i < n; ++i) { float sl = 0, sr = 0;
      for (int t = 0; t < active_; ++t) { Track& k = trk_[t]; if (k.mute) continue; float al, ar, bl, br; k.layer[0].process(al, ar); k.layer[1].process(bl, br);
        float x = al + bl, y = ar + br; k.rack.process(x, y); const float pl = std::cos(k.pan * 0.5f * kPi), pr = std::sin(k.pan * 0.5f * kPi); sl += x * k.gain * pl * 1.4142f; sr += y * k.gain * pr * 1.4142f; }
      l[i] = sl; r[i] = sr; }
  }
  // % of one core at 444 MHz for the active tracks: the layer estimate plus the measured cost of every texture module that is switched on (full cost, so on the safe side).
  float costPct444(const ParamSet* sets, int nSets) const {
    float c = 0; for (int t = 0; t < active_ && t < nSets; ++t) { c += 2 * kLayerCostPct444; for (int s = 0; s < kSlots; ++s) if (sets[t].v[slotIndex(s)] > 0.02f) c += eng::cost::kTex[s].pct444; c += eng::cost::kBaseTex; }
    return c;
  }
  static int maxTracksFor(float budgetPct, const ParamSet* sets, int nSets) {   // most tracks (of the first nSets) that fit the budget
    float c = 0; int n = 0; for (int t = 0; t < nSets && t < kMaxTracks; ++t) { float tc = 2 * kLayerCostPct444 + eng::cost::kBaseTex; for (int s = 0; s < kSlots; ++s) if (sets[t].v[slotIndex(s)] > 0.02f) tc += eng::cost::kTex[s].pct444; if (c + tc > budgetPct) break; c += tc; ++n; }
    return n;
  }
 private:
  Track trk_[kMaxTracks]; int active_ = 1;
};


// ---- who is heard, and who gets suspended when the CPU runs short -------------------------------------------------------------------------
// Solo wins over everything except a dropped track; mute, drop and an automatic CPU suspension silence a track.
inline bool trackAudible(bool mute, bool solo, bool dropped, bool suspended, bool anySolo) { return !mute && !dropped && !suspended && (!anySolo || solo); }
// Cost of one track in % of a core at 444 MHz (ESTIMATE): its two layers, the rack's base and every switched-on texture module.
inline float trackCostPct444(const ParamSet& p) {
  float c = 2 * kLayerCostPct444 + eng::cost::kBaseTex; for (int s = 0; s < kSlots; ++s) if (p.v[slotIndex(s)] > 0.02f) c += eng::cost::kTex[s].pct444; return c;
}
// Which audible track to suspend for now: the most expensive one, and only when at least two are audible (a single track is never suspended). -1 = none.
inline int pickSuspend(const bool* audible, const float* cost, int n) {
  int cnt = 0, best = -1; for (int t = 0; t < n; ++t) if (audible[t]) { ++cnt; if (best < 0 || cost[t] > cost[best]) best = t; }
  return cnt >= 2 ? best : -1;
}

}  // namespace gen
}  // namespace zerog
