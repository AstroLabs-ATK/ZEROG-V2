#pragma once
// ZERO-G FX: a system-wide audio effect chain for the PS Vita (portable C++17, header-only, no allocation while processing).
//
//   int16 stereo in -> input trim -> 5-band EQ -> Leveler -> Tube -> Iron -> Tape -> Comp -> mono / width -> crossfeed
//                   -> output gain -> limiter -> (dither) -> int16 out
//
// The vintage stages and the compressor are the ZERO-G character rack (charrack.h). The Tube stage has the anti-aliasing
// choices measured on the PC (plain 1x, ADAA, ADAA + band split, ADAA + dynamic split, 2x, 4x oversampled).
// A load guard (the governor from engine.h) sheds the most expensive stages if blocks run close to their deadline, because
// on the Vita this code runs inside the game's own audio call.
//
// Params is a plain-old-data block with no pointers, so the same bytes go through the plugin's kernel mailbox unchanged.
// Bypass is exact: when the chain is off, the hook forwards the game's buffer untouched and no sample is changed.
#include <cmath>
#include <cstdint>
#include <cstring>
#include "charrack.h"
#include "dsp.h"
#include "engine.h"

namespace zerog {
namespace fx {

constexpr uint32_t kMagic = 0x5A474658u;  // 'ZGFX'
constexpr uint32_t kVersion = 1;
constexpr int kBands = 5;
constexpr int kMods = chr::CharRack::kSlots;  // Leveler, Tube, Iron, Tape, Comp (rack order)
constexpr float kCeilingDb = -1.0f;           // the limiter's ceiling

struct Band {
  float hz, gainDb, q;  // band 0 is a low shelf, bands 1-3 peaking, band 4 a high shelf; gain 0 dB = off
};

struct Params {
  uint32_t magic, version, seq;
  uint8_t enabled;            // whole chain on/off (12 ms crossfade)
  uint8_t limiter;            // output limiter on (recommended)
  uint8_t dither;             // TPDF dither on the 16-bit output
  uint8_t governor;           // load guard on
  uint8_t modOn[kMods];       // Leveler, Tube, Iron, Tape, Comp
  uint8_t modSel[kMods];      // Leveler speed 0..2, Tube colour 0..4, Iron corner 0..2, Tape speed 0..1, Comp character 0..2
  uint8_t tubeMode;           // eng::TubeMode: 0 plain 1x, 1 ADAA, 2 ADAA + split, 3 ADAA + dynamic split, 4 2x, 5 4x
  uint8_t mono;               // sum to mono (after the vintage stages)
  uint8_t preset;             // informational: last preset applied
  uint8_t usb;                // USB bridge switch (1 = on): sends the game's audio to a USB host and takes host audio back; independent of 'enabled'
  float modAmt[kMods];        // 0..1 per stage
  float trimDb, outDb;        // -24..+12
  float width;                // 0..2 (1 = unchanged)
  float crossfeed;            // 0..0.5, mid-preserving headphone crossfeed
  float budget;               // governor target load, 0.3..1.2 (default 0.85)
  Band eq[kBands];
};
static_assert(sizeof(Params) % 4 == 0 && sizeof(Params) <= 256, "Params must stay small and 4-byte aligned");

inline float clampf(float v, float lo, float hi) {
  if (!(v == v)) return lo;  // NaN
  return v < lo ? lo : (v > hi ? hi : v);
}

inline Params defaults() {
  Params p;
  std::memset(&p, 0, sizeof p);
  p.magic = kMagic;
  p.version = kVersion;
  p.limiter = 1;
  p.dither = 1;
  p.governor = 1;
  p.tubeMode = eng::TmAdaa;
  for (int i = 0; i < kMods; ++i) p.modAmt[i] = 0.5f;
  p.width = 1.f;
  p.budget = 0.85f;
  static const float hz[kBands] = {100.f, 400.f, 1500.f, 4000.f, 10000.f};
  static const float q[kBands] = {0.7f, 1.0f, 1.0f, 1.0f, 0.7f};
  for (int i = 0; i < kBands; ++i) p.eq[i] = Band{hz[i], 0.f, q[i]};
  return p;
}

// Bring any Params (from a file, a syscall, a bug) into the valid range. Returns false if the header is wrong, in which case
// the caller should keep its previous parameters.
inline bool sanitize(Params& p) {
  if (p.magic != kMagic || p.version != kVersion) return false;
  p.enabled = p.enabled ? 1 : 0;
  p.limiter = p.limiter ? 1 : 0;
  p.dither = p.dither ? 1 : 0;
  p.governor = p.governor ? 1 : 0;
  p.mono = p.mono ? 1 : 0;
  p.usb = p.usb ? 1 : 0;
  static const uint8_t selMax[kMods] = {2, 4, 2, 1, 2};
  for (int i = 0; i < kMods; ++i) {
    p.modOn[i] = p.modOn[i] ? 1 : 0;
    if (p.modSel[i] > selMax[i]) p.modSel[i] = selMax[i];
    p.modAmt[i] = clampf(p.modAmt[i], 0.f, 1.f);
  }
  if (p.tubeMode >= eng::kTubeModes) p.tubeMode = eng::TmAdaa;
  p.trimDb = clampf(p.trimDb, -24.f, 12.f);
  p.outDb = clampf(p.outDb, -24.f, 12.f);
  p.width = clampf(p.width, 0.f, 2.f);
  p.crossfeed = clampf(p.crossfeed, 0.f, 0.5f);
  p.budget = clampf(p.budget, 0.3f, 1.2f);
  for (int i = 0; i < kBands; ++i) {
    p.eq[i].hz = clampf(p.eq[i].hz, 20.f, 18000.f);
    p.eq[i].gainDb = clampf(p.eq[i].gainDb, -15.f, 15.f);
    p.eq[i].q = clampf(p.eq[i].q, 0.3f, 4.f);
  }
  return true;
}

// ------------------------------------------------------------------------------------------------ presets
constexpr int kPresets = 6;
inline const char* presetName(int i) {
  static const char* n[kPresets] = {"Flat", "Warm", "Tape", "Punch", "Headphones", "Loud"};
  return n[i < 0 ? 0 : (i >= kPresets ? kPresets - 1 : i)];
}
// Starts from the defaults but keeps the chain's on/off state and the user's trim, output gain, governor and dither choices.
inline void applyPreset(Params& p, int id) {
  if (id < 0 || id >= kPresets) id = 0;
  Params d = defaults();
  d.enabled = p.enabled;
  d.trimDb = p.trimDb;
  d.outDb = p.outDb;
  d.governor = p.governor;
  d.dither = p.dither;
  d.limiter = p.limiter;
  d.budget = p.budget;
  d.preset = uint8_t(id);
  d.usb = p.usb;   // a preset never switches the USB bridge
  auto on = [&](int m, float amt, int sel) { d.modOn[m] = 1; d.modAmt[m] = amt; d.modSel[m] = uint8_t(sel); };
  switch (id) {
    case 1:  // Warm: a little low-end weight, softer top, gentle triode and glue
      d.eq[0].gainDb = 2.0f; d.eq[0].hz = 120.f; d.eq[4].gainDb = -1.5f; d.eq[4].hz = 9000.f;
      on(chr::CharRack::SlotTube, 0.45f, 1); on(chr::CharRack::SlotComp, 0.25f, chr::Comp::Glue);
      break;
    case 2:  // Tape: iron and tape, highs rounded
      d.eq[4].gainDb = -2.0f; d.eq[4].hz = 10000.f;
      on(chr::CharRack::SlotIron, 0.4f, 1); on(chr::CharRack::SlotTape, 0.5f, chr::Tape::Ips15);
      break;
    case 3:  // Punch: low-end and presence, fast compressor, light tube
      d.eq[0].gainDb = 2.0f; d.eq[0].hz = 100.f; d.eq[3].gainDb = 1.5f; d.eq[3].hz = 4000.f;
      on(chr::CharRack::SlotComp, 0.45f, chr::Comp::Punch); on(chr::CharRack::SlotTube, 0.3f, 0);
      break;
    case 4:  // Headphones: crossfeed, gentle shelves
      d.crossfeed = 0.3f; d.eq[0].gainDb = 1.5f; d.eq[0].hz = 110.f; d.eq[4].gainDb = -1.0f; d.eq[4].hz = 9000.f;
      break;
    case 5:  // Loud: smile EQ, leveler, squash, tube
      d.eq[0].gainDb = 3.0f; d.eq[0].hz = 80.f; d.eq[4].gainDb = 2.5f; d.eq[4].hz = 10000.f;
      on(chr::CharRack::SlotLeveler, 0.5f, chr::Leveler::Normal); on(chr::CharRack::SlotComp, 0.4f, chr::Comp::Squash);
      on(chr::CharRack::SlotTube, 0.5f, 2);
      break;
    default: break;
  }
  p = d;
}

// ------------------------------------------------------------------------------------------------ EQ
// RBJ biquads (low shelf, three peaks, high shelf) in double, transposed direct form II. Coefficients glide to a new target
// over 10 ms so a changing knob does not click. A band at 0 dB costs nothing once it has settled.
class Eq {
 public:
  void prepare(double sr) {
    sr_ = sr;
    ramp_ = std::max(1, int(0.010 * sr));
    for (int b = 0; b < kBands; ++b) { bd_[b] = B(); }
    left_ = 0;
  }
  void reset() {
    for (int b = 0; b < kBands; ++b) { bd_[b].z[0][0] = bd_[b].z[0][1] = bd_[b].z[1][0] = bd_[b].z[1][1] = 0.0; }
  }
  void set(const Band* bands) {
    for (int b = 0; b < kBands; ++b) {
      Co t = identity();
      if (std::fabs(bands[b].gainDb) >= 0.05f) t = design(b, bands[b].hz, bands[b].gainDb, bands[b].q);
      B& x = bd_[b];
      const bool wasIdle = x.idle;
      for (int k = 0; k < 5; ++k) x.step[k] = 0.0;
      x.tgt = t;
      if (wasIdle && !isIdentity(t)) { x.cur = identity(); x.z[0][0] = x.z[0][1] = x.z[1][0] = x.z[1][1] = 0.0; }
      x.idle = false;
      for (int k = 0; k < 5; ++k) x.step[k] = (x.tgt.c[k] - x.cur.c[k]) / double(ramp_);
    }
    left_ = ramp_;
  }
  void process(double& l, double& r) {
    for (int b = 0; b < kBands; ++b) {
      B& x = bd_[b];
      if (x.idle) continue;
      if (left_ > 0) { for (int k = 0; k < 5; ++k) x.cur.c[k] += x.step[k]; }
      l = run(x, 0, l);
      r = run(x, 1, r);
    }
    if (left_ > 0 && --left_ == 0) {
      for (int b = 0; b < kBands; ++b) {
        bd_[b].cur = bd_[b].tgt;
        if (isIdentity(bd_[b].tgt)) { bd_[b].idle = true; bd_[b].z[0][0] = bd_[b].z[0][1] = bd_[b].z[1][0] = bd_[b].z[1][1] = 0.0; }
      }
    }
  }
  // Magnitude response of the target coefficients, in dB (for tests and the settings screen).
  double responseDb(double hz) const {
    double tot = 0;
    for (int b = 0; b < kBands; ++b) tot += magDb(bd_[b].tgt, hz);
    return tot;
  }

 private:
  struct Co { double c[5]; };  // b0 b1 b2 a1 a2 (a0 normalised to 1)
  struct B {
    Co cur{{1, 0, 0, 0, 0}}, tgt{{1, 0, 0, 0, 0}};
    double step[5] = {};
    double z[2][2] = {};
    bool idle = true;
  };
  static Co identity() { return Co{{1, 0, 0, 0, 0}}; }
  static bool isIdentity(const Co& c) { return c.c[0] == 1.0 && c.c[1] == 0.0 && c.c[2] == 0.0 && c.c[3] == 0.0 && c.c[4] == 0.0; }
  static double run(B& x, int ch, double in) {
    const double* c = x.cur.c;
    const double out = c[0] * in + x.z[ch][0];
    x.z[ch][0] = c[1] * in - c[3] * out + x.z[ch][1];
    x.z[ch][1] = c[2] * in - c[4] * out;
    return out;
  }
  Co design(int band, double hz, double gainDb, double q) const {
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * M_PI * std::min(hz, 0.45 * sr_) / sr_;
    const double cw = std::cos(w0), sw = std::sin(w0), al = sw / (2.0 * q);
    double b0, b1, b2, a0, a1, a2;
    if (band == 0) {  // low shelf
      const double s = 2.0 * std::sqrt(A) * al;
      b0 = A * ((A + 1) - (A - 1) * cw + s); b1 = 2 * A * ((A - 1) - (A + 1) * cw); b2 = A * ((A + 1) - (A - 1) * cw - s);
      a0 = (A + 1) + (A - 1) * cw + s; a1 = -2 * ((A - 1) + (A + 1) * cw); a2 = (A + 1) + (A - 1) * cw - s;
    } else if (band == kBands - 1) {  // high shelf
      const double s = 2.0 * std::sqrt(A) * al;
      b0 = A * ((A + 1) + (A - 1) * cw + s); b1 = -2 * A * ((A - 1) + (A + 1) * cw); b2 = A * ((A + 1) + (A - 1) * cw - s);
      a0 = (A + 1) - (A - 1) * cw + s; a1 = 2 * ((A - 1) - (A + 1) * cw); a2 = (A + 1) - (A - 1) * cw - s;
    } else {  // peaking
      b0 = 1 + al * A; b1 = -2 * cw; b2 = 1 - al * A;
      a0 = 1 + al / A; a1 = -2 * cw; a2 = 1 - al / A;
    }
    return Co{{b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0}};
  }
  double magDb(const Co& c, double hz) const {
    const double w = 2.0 * M_PI * hz / sr_;
    const double cw = std::cos(w), sw = std::sin(w), c2 = std::cos(2 * w), s2 = std::sin(2 * w);
    const double nr = c.c[0] + c.c[1] * cw + c.c[2] * c2, ni = -(c.c[1] * sw + c.c[2] * s2);
    const double dr = 1 + c.c[3] * cw + c.c[4] * c2, di = -(c.c[3] * sw + c.c[4] * s2);
    return 10.0 * std::log10((nr * nr + ni * ni) / (dr * dr + di * di));
  }
  double sr_ = 48000;
  int ramp_ = 480, left_ = 0;
  B bd_[kBands];
};

// ------------------------------------------------------------------------------------------------ chain
struct Status {
  float loadEma = 0, loadWorst = 0, predictedPct = 0, peakDb = -120.f, reductionDb = 0;
  uint32_t blocks = 0, late = 0, shedLevel = 0;
};

class Chain {
 public:
  // Allocates (the limiter's delay lines). Call from the thread that opens the port, never from the audio callback.
  void prepare(double sr, int blockFrames, int clockMHz = 444) {
    sr_ = sr;
    clock_ = clockMHz;
    block_ = blockFrames < 1 ? 1 : blockFrames;
    eq_.prepare(sr);
    chr_.prepare(sr);
    lim_.configure(float(sr), kCeilingDb, 80.f, 1.5f);
    wet_.prepare(sr);
    wet_.snap(false);
    gov_.prepare(double(block_) / sr);
    static const eng::ShedStep ladder[] = {{false, chr::CharRack::SlotTape}, {false, chr::CharRack::SlotIron},
                                           {false, chr::CharRack::SlotLeveler}, {false, chr::CharRack::SlotTube},
                                           {false, chr::CharRack::SlotComp}};
    float cst[5];
    for (int i = 0; i < 5; ++i) cst[i] = eng::cost::kChr[ladder[i].slot].pct444;
    gov_.setLadder(ladder, cst, 5);
    const double k = 2.0 * M_PI * 700.0 / sr;
    cfA_ = 1.0 - std::exp(-k);
    cfL_ = cfR_ = 0.0;
    Params d = defaults();
    setParams(d);
    reset();
    rng_ = 0x9E3779B9u;
  }
  void reset() {
    eq_.reset();
    chr_.reset();
    lim_.reset();
    cfL_ = cfR_ = 0.0;
  }
  // Cheap and allocation-free: safe to call from the audio callback when the parameters changed.
  void setParams(const Params& in) {
    Params p = in;
    if (!sanitize(p)) return;
    p_ = p;
    trim_ = std::pow(10.f, p.trimDb / 20.f);
    out_ = std::pow(10.f, p.outDb / 20.f);
    eq_.set(p.eq);
    for (int s = 0; s < kMods; ++s) {
      chr_.amount(s, p.modAmt[s]);
      chr_.select(s, p.modSel[s]);
    }
    applyTubeMode(p.tubeMode);
    gov_.setEnabled(p.governor != 0);
    gov_.setBudget(p.budget);
    if (!p.governor) gov_.prepare(double(block_) / sr_);
    reapply();
    const bool was = wet_.wanted();
    wet_.set(p.enabled != 0);
    if (p.enabled && !was && !wet_.active()) reset();  // coming back from fully off: clear stale filter and limiter state
  }
  const Params& params() const { return p_; }
  bool active() const { return wet_.active(); }

  // One stereo frame in float, +-1.0 full scale. Returns the processed frame in place (no dither, no int16).
  void processFrame(float& l, float& r) {
    const float g = wet_.next();
    if (g <= 0.f) return;
    const float dl = l, dr = r;
    double a = double(l) * trim_, b = double(r) * trim_;
    eq_.process(a, b);
    float fl = float(a), fr = float(b);
    chr_.process(fl, fr);
    if (p_.mono) { fl = fr = 0.5f * (fl + fr); }
    if (p_.width != 1.f) {
      const float m = 0.5f * (fl + fr), s = 0.5f * (fl - fr) * p_.width;
      fl = m + s;
      fr = m - s;
    }
    if (p_.crossfeed > 0.f) {  // each side gains a low-passed copy of the other side's lows and loses its own: L+R is unchanged
      cfL_ += cfA_ * (double(fl) - cfL_);
      cfR_ += cfA_ * (double(fr) - cfR_);
      const float k = p_.crossfeed;
      const float xl = k * float(cfR_ - cfL_), xr = k * float(cfL_ - cfR_);
      fl += xl;
      fr += xr;
    }
    fl *= out_;
    fr *= out_;
    if (p_.limiter) lim_.process(fl, fr);
    l = dl + g * (fl - dl);
    r = dr + g * (fr - dr);
  }
  // Process interleaved stereo int16 in place. Returns false (and leaves the buffer alone) when the chain is fully off.
  bool processS16(int16_t* io, int frames) {
    if (!wet_.active()) return false;
    float pk = 0.f;
    for (int i = 0; i < frames; ++i) {
      float l = float(io[2 * i]) * (1.f / 32768.f), r = float(io[2 * i + 1]) * (1.f / 32768.f);
      processFrame(l, r);
      if (std::fabs(l) > pk) pk = std::fabs(l);
      if (std::fabs(r) > pk) pk = std::fabs(r);
      io[2 * i] = toS16(l);
      io[2 * i + 1] = toS16(r);
    }
    peak_ = pk;
    return true;
  }
  // Tell the chain how long the block took (seconds). Runs the load guard.
  void endBlock(double seconds, int frames) {
    if (frames != block_ && frames > 0) { block_ = frames; gov_.prepare(double(frames) / sr_); }
    const float load = float(seconds / (double(block_) / sr_));
    ++st_.blocks;
    if (load > 1.f) ++st_.late;
    st_.loadEma = st_.loadEma * 0.98f + load * 0.02f;
    float w = 0.f;
    const int act = gov_.update(load, clock_, &w);
    st_.loadWorst = w;
    if (act != 0) reapply();
    st_.shedLevel = uint32_t(gov_.level());
    st_.reductionDb = float(chr_.comp.reductionDb());
    st_.peakDb = peak_ > 1e-6f ? 20.f * std::log10(peak_) : -120.f;
    st_.predictedPct = predictedPct();
  }
  const Status& status() const { return st_; }
  float predictedPct() const {
    bool tex[tex::Rack::kSlots] = {};
    return bank_.predictPct(tex, eff_, p_.tubeMode, clock_);
  }
  bool effective(int mod) const { return eff_[mod]; }
  Eq& eq() { return eq_; }
  chr::CharRack& rack() { return chr_; }
  void setDither(bool on) { p_.dither = on ? 1 : 0; }
  void setTubeCost(int mode, float pct444) { bank_.setTubeCost(mode, pct444); }

 private:
  int16_t toS16(float v) {
    float x = v * 32768.f;
    if (p_.dither) {
      rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
      const uint32_t a = rng_ & 0xFFFFu;
      rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
      const uint32_t b = rng_ & 0xFFFFu;
      x += (float(a) - float(b)) * (1.f / 65536.f);  // triangular, +-1 LSB
    }
    const long k = std::lround(x);
    return int16_t(k > 32767 ? 32767 : (k < -32768 ? -32768 : k));
  }
  void applyTubeMode(int m) {
    if (m < 0 || m >= eng::kTubeModes) m = eng::TmAdaa;
    chr::Tube& t = chr_.tube;
    const bool os = m == eng::TmOs2 || m == eng::TmOs4;
    t.setOversample(m == eng::TmOs2 ? 2 : (m == eng::TmOs4 ? 4 : 1));
    t.setAdaa(!os && m != eng::TmPlain1x);
    t.setSplitHz(m == eng::TmAdaaSplit ? 6000.f : 0.f);
    t.setDynamicSplit(m == eng::TmAdaaDynamic);
    t.setDynamicRisk(0.15f, 1.5f, 0.f);
  }
  void reapply() {
    for (int s = 0; s < kMods; ++s) eff_[s] = p_.modOn[s] != 0;
    if (gov_.enabled())
      for (int i = 0; i < gov_.level(); ++i) eff_[gov_.step(i).slot] = false;
    for (int s = 0; s < kMods; ++s) chr_.enable(s, eff_[s]);
  }

  double sr_ = 48000, cfA_ = 0.08, cfL_ = 0, cfR_ = 0;
  int block_ = 256, clock_ = 444;
  float trim_ = 1.f, out_ = 1.f, peak_ = 0.f;
  uint32_t rng_ = 1;
  Params p_ = defaults();
  Eq eq_;
  chr::CharRack chr_;
  Limiter lim_;
  tex::Latch wet_;
  eng::Governor gov_;
  eng::CostBank bank_;
  bool eff_[kMods] = {};
  Status st_;
};

}  // namespace fx
}  // namespace zerog
