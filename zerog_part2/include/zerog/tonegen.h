// Test tone generator for ZERO-G AUDIO. Platform-free, tested on the PC. Output is interleaved stereo int16.
// Safety: the level is limited to -6 dBFS at most (default -24), and every start, stop and mode change fades over 10 ms so there is no click.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstddef>

namespace zerog {
namespace tone {

enum Mode { kOff = 0, kLeft, kRight, kBoth, kPhase, kSweep, kPink, kWhite, kModes };
inline const char* modeName(int m) {
  static const char* n[kModes] = {"Off", "Left only 1 kHz", "Right only 1 kHz", "Both 1 kHz", "Polarity pair (left +, right -)", "Sweep 20 Hz to 20 kHz", "Pink noise", "White noise"};
  return (m >= 0 && m < kModes) ? n[m] : "?";
}
constexpr float kMaxDb = -6.f, kMinDb = -60.f, kDefaultDb = -24.f, kFadeSamples = 480.f, kSweepSeconds = 12.f;

class Gen {
 public:
  void init(float sampleRate = 48000.f) { sr_ = sampleRate > 8000.f ? sampleRate : 48000.f; mode_ = target_ = kOff; g_ = 0.f; ph_ = swph_ = 0.0; swt_ = 0.0; setDb(kDefaultDb); rng_ = 0x2545F491u; for (double& b : pk_) b = 0.0; }
  void setMode(int m) { target_ = (m >= 0 && m < kModes) ? m : int(kOff); }
  int mode() const { return target_; }
  void setDb(float db) { db_ = !(db == db) ? kDefaultDb : (db > kMaxDb ? kMaxDb : (db < kMinDb ? kMinDb : db)); amp_ = float(std::pow(10.0, double(db_) / 20.0)); }
  float db() const { return db_; }
  float sweepHz() const { return float(20.0 * std::pow(1000.0, swt_ / double(kSweepSeconds))); }
  void fill(int16_t* out, size_t frames) {
    for (size_t i = 0; i < frames; ++i) {
      const float step = 1.f / kFadeSamples;
      if (target_ != mode_) { g_ -= step; if (g_ <= 0.f) { g_ = 0.f; mode_ = target_; ph_ = 0.0; if (mode_ == kSweep) { swt_ = 0.0; swph_ = 0.0; } } }
      else if (g_ < 1.f) { g_ += step; if (g_ > 1.f) g_ = 1.f; }
      float l = 0.f, r = 0.f;
      if (mode_ != kOff) {
        float s = 0.f;
        switch (mode_) {
          case kLeft: case kRight: case kBoth: case kPhase: s = float(std::sin(ph_)); ph_ += 2.0 * 3.14159265358979323846 * 1000.0 / sr_; if (ph_ > 6.283185307179586) ph_ -= 6.283185307179586; break;
          case kSweep: { const double f = 20.0 * std::pow(1000.0, swt_ / double(kSweepSeconds)); s = float(std::sin(swph_)); swph_ += 2.0 * 3.14159265358979323846 * f / sr_; if (swph_ > 6.283185307179586) swph_ -= 6.283185307179586;
            swt_ += 1.0 / sr_; if (swt_ >= double(kSweepSeconds)) swt_ = 0.0; break; }
          case kPink: s = pink(); break;
          case kWhite: s = white(); break;
          default: break;
        }
        const float a = amp_ * g_;
        l = (mode_ == kRight) ? 0.f : s * a; r = (mode_ == kLeft) ? 0.f : (mode_ == kPhase ? -s * a : s * a);
      }
      out[2 * i] = toS16(l); out[2 * i + 1] = toS16(r);
    }
  }
 private:
  static int16_t toS16(float v) { const float c = v > 1.f ? 1.f : (v < -1.f ? -1.f : v); return int16_t(std::lrintf(c * 32767.f)); }
  float white() { rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5; return float(int32_t(rng_)) / 2147483648.f; }
  // Paul Kellet's economy pink filter (published algorithm, re-implemented). Scaled so the peaks stay under full scale.
  float pink() {
    const double w = double(white());
    pk_[0] = 0.99765 * pk_[0] + w * 0.0990460; pk_[1] = 0.96300 * pk_[1] + w * 0.2965164; pk_[2] = 0.57000 * pk_[2] + w * 1.0526913;
    const double p = pk_[0] + pk_[1] + pk_[2] + w * 0.1848; return float(p * 0.11);
  }
  float sr_ = 48000.f, db_ = kDefaultDb, amp_ = 0.063f, g_ = 0.f; int mode_ = kOff, target_ = kOff; double ph_ = 0, swph_ = 0, swt_ = 0; uint32_t rng_ = 1; double pk_[3] = {0, 0, 0};
};

}  // namespace tone
}  // namespace zerog
