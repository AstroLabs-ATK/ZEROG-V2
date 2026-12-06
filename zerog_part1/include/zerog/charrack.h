#pragma once
// ZERO-G character rack: Leveler -> Tube -> Iron -> Tape -> Comp. Stereo, zero latency, one amount knob per stage plus a
// selector, a latching enable with a 12 ms crossfade and a bit-exact bypass (same Latch as the texture modules).
//
//  Leveler  slow opto-style gain rider: 10 ms attack, 60 ms to half-release, then a slow tail that depends on how long
//           the level was held down (the published LA-2A behaviour; the circuit itself is not modelled).
//  Tube     one triode stage from OlliEQ (Koren equation, five colours), 4x oversampled with the all-pass half-bands.
//  Iron     transformer-style saturation of the low end only: a low-passed copy is bent by a tanh, the rest is left alone.
//  Tape     emphasis -> soft clip -> de-emphasis (so the highs saturate first), a level-dependent high-frequency
//           roll-off that relaxes when the level falls, and a head bump (60 Hz at 15 ips, 120 Hz at 30 ips).
//  Comp     the OlliEQ "GLASS" peak-hold compressor, three characters (Glue 2:1 auto, Punch 4:1, Squash 8:1).
//
// Re-used code (MIT, from the user's own MPC plugin SDK): vendor/olli_tube.h, vendor/olli_comp.h (unchanged copies),
// and the rational tanh from VISE (fastTanh below). Everything else is written for this project.
#include <cmath>
#include "texture.h"
#include "vendor/olli_comp.h"
#include "vendor/olli_tube.h"
#include "tubeadaa.h"

namespace zerog {
namespace chr {

using tex::clamp01;
using tex::dbToLin;
using tex::Latch;

// Rational tanh (7/6 Pade) from plugins/VISE/src/vise.h (MIT): |err| about 1e-6 on [-4.97, 4.97], saturates beyond.
inline double fastTanh(double x) {
  if (x > 4.97) return 1.0;
  if (x < -4.97) return -1.0;
  const double x2 = x * x;
  const double n = x * (135135.0 + x2 * (17325.0 + x2 * (378.0 + x2)));
  const double d = 135135.0 + x2 * (62370.0 + x2 * (3150.0 + x2 * 28.0));
  return n / d;
}

// ------------------------------------------------------------------------------------------------ Tube
class Tube {
 public:
  void prepare(double sr) {
    sr_ = sr;
    latch_.prepare(sr);
    updatePole();
    tables_ = tube::tables();
    reset();
  }
  void reset() {
    for (auto& c : ch_) c = tube::Channel();
    for (auto& c : ch2_) c = Chan2();
    for (auto& c : ch1_) c = Chan1();
    resetExt();
    latch_.snap(latch_.wanted());
  }
  // Oversampling of the nonlinearity: 1 (none), 2 (default) or 4. Costs about 1 : 2.5 : 4.5 (Vita measurement of 4x: 24 % of a
  // core at 333 MHz). Changing it clears the tube's filter state, so do it while the slot is off.
  void resetExt() {
    for (auto& c : ch1x_) c = Chan1X();
    if (dyn_) { for (auto& c : ch1x_) c.a = dynMaxA_; }
  }
  void setOversample(int os) {
    const int n = os <= 1 ? 1 : (os <= 2 ? 2 : 4);
    if (n == os_) return;
    os_ = n;
    updatePole();
    for (auto& c : ch_) c = tube::Channel();
    for (auto& c : ch2_) c = Chan2();
    for (auto& c : ch1_) c = Chan1();
  }
  int oversample() const { return os_; }
  // ---- 1x anti-aliasing modes (apply only when oversample is 1; the 2x and 4x paths are unchanged) ----
  // ADAA1: antiderivative anti-aliasing of the table (tubeadaa.h). Half a sample of delay on the added harmonics.
  void setAdaa(bool on) { adaa_ = on; }
  bool adaa() const { return adaa_; }
  // Band split: only the band below `hz` goes through the shaper; the highs pass dry (linear gain 1). 0 = off (full band).
  // The split is two cascaded one-pole low-passes, 12 dB per octave, so the -3 dB point is about 0.64 * hz.
  void setSplitHz(float hz) {
    splitHz_ = hz <= 0.f ? 0.f : hz;
    splitA_ = splitHz_ > 0.f ? onePole(splitHz_) : 0.0;
  }
  float splitHz() const { return splitHz_; }
  // Dynamic crossover: the split frequency moves down between maxHz (quiet / dull input) and minHz (loud, bright input).
  // The risk figure is drive * (input energy above 3 kHz, 12 dB/oct high-pass) + harmW * (energy of the added harmonics above 8 kHz), each as a fast-attack,
  // slow-release peak follower, mapped linearly to the one-pole coefficient between risk0 (fully open) and risk1 (fully closed).
  void setDynamicSplit(bool on, float minHz = 2500.f, float maxHz = 6000.f) {
    dyn_ = on;
    dynMinA_ = onePole(std::max(200.f, minHz));
    dynMaxA_ = onePole(std::max(minHz + 100.f, maxHz));
    if (on) { for (auto& c : ch1x_) { c.a = dynMaxA_; } }
  }
  bool dynamicSplit() const { return dyn_; }
  void setDynamicRisk(float risk0, float risk1, float harmWeight) {
    risk0_ = risk0;
    risk1_ = std::max(risk0 + 1e-6f, risk1);
    harmW_ = harmWeight;
  }
  float currentSplitHz() const { return float(hzOf(ch1x_[0].a)); }
  float lastRisk() const { return float(lastRisk_); }
  void setEnabled(bool on) { latch_.set(on); }
  void setColor(int c) { color_ = c < 0 ? 0 : (c >= tube::kColors ? tube::kColors - 1 : c); }
  // 0 .. 1; drive = 4 * a^2, like OlliEQ's Intensity: a = 1 is 5 % THD for a -12 dBFS sine
  void setAmount(float a) {
    amount_ = clamp01(a);
    drive_ = amount_ < 0.005f ? 0.0 : tube::kMaxDrive * double(amount_) * double(amount_);
  }
  void process(float& l, float& r) {
    const float g = latch_.next();
    if (g <= 0.f) return;
    const tube::Table& t = tables_[color_];
    const double d = drive_;
    auto shape = [&](double u) { return d > 0.0 ? t.added(u, d) : 0.0; };
    const double dn = double(tex::kAntiDenormal);
    float yl, yr;
    if (os_ == 1 && (adaa_ || splitHz_ > 0.f || dyn_)) {
      runExtended(double(l) + dn, double(r) + dn, d, t, yl, yr);
    } else if (os_ == 4) {
      yl = float(ch_[0].run(double(l) + dn, dcPole_, shape));
      yr = float(ch_[1].run(double(r) + dn, dcPole_, shape));
    } else if (os_ == 2) {
      yl = float(ch2_[0].run(double(l) + dn, dcPole_, shape));
      yr = float(ch2_[1].run(double(r) + dn, dcPole_, shape));
    } else {
      yl = float(ch1_[0].run(double(l) + dn, dcPole_, shape));
      yr = float(ch1_[1].run(double(r) + dn, dcPole_, shape));
    }
    l += g * (yl - l);
    r += g * (yr - r);
  }

 private:
  // 2x: one all-pass half-band pair (the 1x <-> 2x one of the 4x chain). 1x: the table straight on the signal.
  struct Chan2 {
    tube::First up, down;
    double dcX = 0.0, dcY = 0.0;
    template <class Shape> double run(double x, double pole, const Shape& shape) {
      double u0, u1;
      up.up(x, u0, u1);
      const double a0 = shape(u0);
      const double b0 = a0 - dcX + pole * dcY; dcX = a0; dcY = b0;
      const double a1 = shape(u1);
      const double b1 = a1 - dcX + pole * dcY; dcX = a1; dcY = b1;
      return down.down(u0 + b0, u1 + b1);
    }
  };
  struct Chan1 {
    double dcX = 0.0, dcY = 0.0;
    template <class Shape> double run(double x, double pole, const Shape& shape) {
      const double a = shape(x);
      const double b = a - dcX + pole * dcY; dcX = a; dcY = b;
      return x + b;
    }
  };
  // 1x with ADAA and/or a (static or dynamic) band split. Stereo: both channels share one cutoff (the louder one decides).
  struct Chan1X {
    double lp1 = 0, lp2 = 0;     // split low-pass
    double a = 0;                // current split coefficient (dynamic) -- shared value kept in channel 0
    double sPrev = 0, uPrev = 0; // ADAA memory
    double dcX = 0, dcY = 0;
    double detLp = 0, detLp2 = 0, env = 0;   // input >3 kHz detector (second-order high-pass)
    double harmLp = 0, harmEnv = 0;  // added-harmonics >8 kHz detector
  };
  double onePole(double hz) const { return 1.0 - std::exp(-2.0 * M_PI * hz / sr_); }
  double hzOf(double a) const { return a >= 1.0 ? sr_ * 0.5 : -std::log(1.0 - a) * sr_ / (2.0 * M_PI); }
  void runExtended(double xl, double xr, double d, const tube::Table& t, float& yl, float& yr) {
    const AdaaTable& at = adaaTables()[color_];
    double a = splitA_;
    if (dyn_) {
      // detectors (both channels, shared result)
      double risk = 0.0;
      const double x2[2] = {xl, xr};
      for (int c = 0; c < 2; ++c) {
        Chan1X& k = ch1x_[c];
        k.detLp += kDetA3k * (x2[c] - k.detLp);
        k.detLp2 += kDetA3k * (k.detLp - k.detLp2);
        const double hf = std::fabs(x2[c] - 2.0 * k.detLp + k.detLp2);  // 12 dB/oct high-pass, corner about 3 kHz
        k.env = hf > k.env ? hf : k.env * kRelease;
        const double r = d * k.env + harmW_ * k.harmEnv;
        if (r > risk) risk = r;
      }
      lastRisk_ = risk;
      double u = (risk - risk0_) / (risk1_ - risk0_);
      u = u < 0.0 ? 0.0 : (u > 1.0 ? 1.0 : u);
      const double target = dynMaxA_ + (dynMinA_ - dynMaxA_) * u;
      Chan1X& k0 = ch1x_[0];
      k0.a += (target - k0.a) * (target < k0.a ? kAttackA : kReleaseA);
      a = k0.a;
    }
    const double xin[2] = {xl, xr};
    double out[2];
    for (int c = 0; c < 2; ++c) {
      Chan1X& k = ch1x_[c];
      double u = xin[c];
      if (a > 0.0) {
        k.lp1 += a * (xin[c] - k.lp1);
        k.lp2 += a * (k.lp1 - k.lp2);
        u = k.lp2;
      }
      double added;
      if (adaa_) {
        const double s = d * u;
        const double avg = d > 0.0 ? at.avgF(k.sPrev, s) / d : 0.0;
        added = d > 0.0 ? avg - 0.5 * (u + k.uPrev) : 0.0;
        k.sPrev = s;
        k.uPrev = u;
      } else {
        added = d > 0.0 ? t.added(u, d) : 0.0;
      }
      const double b = added - k.dcX + dcPole_ * k.dcY;
      k.dcX = added;
      k.dcY = b;
      if (dyn_) {
        k.harmLp += kDetA8k * (b - k.harmLp);
        const double hh = std::fabs(b - k.harmLp);
        k.harmEnv = hh > k.harmEnv ? hh : k.harmEnv * kRelease;
      }
      out[c] = xin[c] + b;
    }
    yl = float(out[0]);
    yr = float(out[1]);
  }
  void updatePole() { dcPole_ = std::exp(-2.0 * M_PI * 5.0 / (double(os_) * sr_)); }
  double sr_ = 48000, dcPole_ = 0.999, drive_ = 0;
  int os_ = 2;
  const tube::Table* tables_ = nullptr;
  tube::Channel ch_[2];
  Chan2 ch2_[2];
  Chan1 ch1_[2];
  Chan1X ch1x_[2];
  bool adaa_ = false, dyn_ = false;
  float splitHz_ = 0.f;
  double splitA_ = 0.0, dynMinA_ = 0.0, dynMaxA_ = 0.0;
  float risk0_ = 0.15f, risk1_ = 1.5f, harmW_ = 0.f;
  double lastRisk_ = 0.0;
  // detector and smoothing constants for 48 kHz (not re-derived for other rates)
  static constexpr double kDetA3k = 0.3236;      // one-pole at 3 kHz
  static constexpr double kDetA8k = 0.6477;      // one-pole at 8 kHz
  static constexpr double kRelease = 0.99948;    // 40 ms peak-follower release
  static constexpr double kAttackA = 0.02;       // cutoff moves down ~1 ms time constant
  static constexpr double kReleaseA = 0.0005;    // cutoff moves back up ~40 ms
  Latch latch_;
  int color_ = 0;
  float amount_ = 0;
};

// ------------------------------------------------------------------------------------------------ Comp
class Comp {
 public:
  enum Character { Glue = 0, Punch = 1, Squash = 2 };
  void prepare(double sr) {
    latch_.prepare(sr);
    c_.prepare(sr);
    apply(true);
  }
  void reset() {
    apply(true);
    latch_.snap(latch_.wanted());
  }
  void setEnabled(bool on) { latch_.set(on); }
  void setCharacter(int c) {
    ch_ = c < 0 ? 0 : (c > 2 ? 2 : c);
    apply(false);
  }
  void setAmount(float a) {
    amount_ = clamp01(a);
    apply(false);
  }
  double reductionDb() const { return c_.reductionDb(); }
  double thresholdDb() const { return p_.thresholdDb; }
  double makeupDb() const { return p_.makeupDb; }
  double ratio() const { return p_.ratio; }
  void process(float& l, float& r) {
    const float g = latch_.next();
    if (g <= 0.f) return;
    double a = l, b = r;
    c_.process(a, b);
    l += g * (float(a) - l);
    r += g * (float(b) - r);
  }

 private:
  void apply(bool hard) {
    static const double ratio[3] = {2.0, 4.0, 8.0}, att[3] = {10.0, 30.0, 3.0}, rel[3] = {0.0, 120.0, 80.0};
    p_.on = true;
    p_.thresholdDb = -30.0 * double(amount_);
    p_.ratio = ratio[ch_];
    p_.attackMs = att[ch_];
    p_.releaseMs = rel[ch_];  // 0 = auto
    // makeup restores about 40 % of the reduction a -18 dBFS programme sees
    p_.makeupDb = 0.4 * std::max(0.0, -18.0 - p_.thresholdDb) * (1.0 - 1.0 / p_.ratio);
    if (p_.thresholdDb > -18.0) p_.makeupDb = 0.0;
    p_.mix = 1.0;
    if (hard) c_.reset(p_);
    else c_.set(p_);
  }
  comp::Compressor c_;
  comp::Params p_;
  Latch latch_;
  int ch_ = 0;
  float amount_ = 0;
};

// ------------------------------------------------------------------------------------------------ Leveler
// Stereo-linked, feed-forward. Detector: mean square, 20 ms attack and 8 ms release. Gain computer: 3:1 above the threshold with an 8 dB soft
// knee. Two followers on the wanted gain reduction: a fast one (10 ms attack, 50 ms release time constant, tuned so that the measured time to half release, detector included, is about 60 ms) and a slow
// one that charges only on a held level (2 s attack) and lets go slowly. The reduction is the larger of the two, so a
// short peak is gone in a fraction of a second and a held one leaves a long tail.
class Leveler {
 public:
  enum Speed { Fast = 0, Normal = 1, Slow = 2 };
  void prepare(double sr) {
    sr_ = sr;
    latch_.prepare(sr);
    detA_ = 1.0 - std::exp(-1.0 / (0.020 * sr));
    detR_ = 1.0 - std::exp(-1.0 / (0.008 * sr));
    fastAtt_ = 1.0 - std::exp(-1.0 / (0.010 * sr));
    fastRel_ = 1.0 - std::exp(-1.0 / (0.050 * sr));
    slowAtt_ = 1.0 - std::exp(-1.0 / (2.0 * sr));
    setSpeed(speed_);
    setAmount(amount_);
    reset();
  }
  void reset() {
    ms_ = fast_ = slow_ = 0.0;
    latch_.snap(latch_.wanted());
  }
  void setEnabled(bool on) { latch_.set(on); }
  void setSpeed(int s) {
    speed_ = s < 0 ? 0 : (s > 2 ? 2 : s);
    static const double relS[3] = {1.5, 5.0, 12.0};  // full-release scale of the slow follower
    slowRel_ = 1.0 - std::exp(-1.0 / (relS[speed_] * sr_ / 3.0));
  }
  void setAmount(float a) {
    amount_ = clamp01(a);
    thr_ = -4.0 - 26.0 * double(amount_);  // dBFS (mean-square level of the detector)
    makeup_ = amount_ <= 0.f ? 0.0 : 0.5 * (-14.0 - thr_) * (1.0 - 1.0 / 3.0);
    if (makeup_ < 0) makeup_ = 0;
  }
  double reductionDb() const { return std::max(fast_, slow_); }
  void process(float& l, float& r) {
    const float g = latch_.next();
    const double pk = std::max(double(std::fabs(l)), double(std::fabs(r)));
    ms_ += (pk * pk > ms_ ? detA_ : detR_) * (pk * pk - ms_);
    if (ms_ < 1e-30) ms_ = 0.0;
    if (g <= 0.f && fast_ == 0.0 && slow_ == 0.0) return;
    double target = 0.0;
    if (ms_ > 1e-12) {
      const double lvl = comp::log2Fast(ms_) * 3.0102999566398120;  // 10 log10(ms), mean-square dB (a sine peak at x is -3 dB)
      const double over = lvl + 3.0103 - thr_;                       // peak-referred level above the threshold
      if (over >= 4.0) target = over * (1.0 - 1.0 / 3.0);
      else if (over > -4.0) target = (over + 4.0) * (over + 4.0) / 16.0 * (1.0 - 1.0 / 3.0);
    }
    fast_ += (target > fast_ ? fastAtt_ : fastRel_) * (target - fast_);
    slow_ += (target > slow_ ? slowAtt_ : slowRel_) * (target - slow_);
    // the slow follower may not exceed the fast one's target by more than it was charged: it just follows the target
    if (target == 0.0 && fast_ < 1e-4) fast_ = 0.0;
    if (target == 0.0 && slow_ < 1e-4) slow_ = 0.0;
    const double gr = std::max(fast_, slow_);
    if (g <= 0.f) return;  // winding down while off
    const float k = float(comp::exp2Fast((makeup_ - gr) * 0.16609640474436813));
    const float kk = 1.f + g * (k - 1.f);
    l *= kk;
    r *= kk;
  }

 private:
  double sr_ = 48000, detA_ = 0, detR_ = 0, fastAtt_ = 0, fastRel_ = 0, slowAtt_ = 0, slowRel_ = 0;
  double ms_ = 0, fast_ = 0, slow_ = 0, thr_ = -4, makeup_ = 0;
  Latch latch_;
  int speed_ = Normal;
  float amount_ = 0;
};

// ------------------------------------------------------------------------------------------------ Iron
class Iron {
 public:
  void prepare(double sr) {
    sr_ = sr;
    latch_.prepare(sr);
    setCorner(corner_);
    setAmount(amount_);
    reset();
  }
  void reset() {
    lp_[0] = lp_[1] = 0.0;
    latch_.snap(latch_.wanted());
  }
  void setEnabled(bool on) { latch_.set(on); }
  // 0: 40 Hz, 1: 80 Hz, 2: 160 Hz
  void setCorner(int c) {
    corner_ = c < 0 ? 0 : (c > 2 ? 2 : c);
    static const double hz[3] = {40.0, 80.0, 160.0};
    a_ = 1.0 - std::exp(-2.0 * M_PI * hz[corner_] / sr_);
  }
  void setAmount(float a) {
    amount_ = clamp01(a);
    drive_ = 1.0 + 7.0 * double(amount_) * double(amount_);
    wet_ = double(amount_);
  }
  void process(float& l, float& r) {
    const float g = latch_.next();
    if (g <= 0.f) return;
    float* ch[2] = {&l, &r};
    for (int c = 0; c < 2; ++c) {
      const double x = double(*ch[c]) + double(tex::kAntiDenormal);
      lp_[c] += a_ * (x - lp_[c]);
      // the band below the corner is bent; at small signals tanh(d u)/d = u, so nothing changes
      const double bent = fastTanh(drive_ * lp_[c] * 2.0) / (drive_ * 2.0);
      const double y = x + wet_ * (bent - lp_[c]);
      *ch[c] += g * (float(y) - *ch[c]);
    }
  }

 private:
  double sr_ = 48000, a_ = 0.01, drive_ = 1, wet_ = 0;
  double lp_[2] = {0, 0};
  Latch latch_;
  int corner_ = 1;
  float amount_ = 0;
};

// ------------------------------------------------------------------------------------------------ Tape
class Tape {
 public:
  enum Speed { Ips15 = 0, Ips30 = 1 };
  void prepare(double sr) {
    sr_ = sr;
    latch_.prepare(sr);
    emA_ = 1.0 - std::exp(-2.0 * M_PI * 3000.0 / sr);
    envA_ = 1.0 - std::exp(-1.0 / (0.0005 * sr));
    envR_ = 1.0 - std::exp(-1.0 / (0.040 * sr));
    setSpeed(speed_);
    setAmount(amount_);
    reset();
  }
  void reset() {
    for (int c = 0; c < 2; ++c) s_[c] = S();
    env_ = 0;
    cnt_ = 0;
    latch_.snap(latch_.wanted());
  }
  void setEnabled(bool on) { latch_.set(on); }
  void setSpeed(int s) {
    speed_ = s ? Ips30 : Ips15;
    const double f0 = speed_ == Ips30 ? 120.0 : 60.0;
    bumpHi_ = 1.0 - std::exp(-2.0 * M_PI * f0 * 1.5 / sr_);
    bumpLo_ = 1.0 - std::exp(-2.0 * M_PI * f0 * 0.667 / sr_);
  }
  void setAmount(float a) {
    amount_ = clamp01(a);
    emph_ = 1.5 * double(amount_);
    drive_ = 1.0 + 2.5 * double(amount_);
    wet_ = double(amount_);
    bump_ = 0.7 * double(amount_);  // about +2 dB at the bump frequency (an estimate)
    rolloff_ = double(amount_);
  }
  double corner() const { return corner_; }
  void process(float& l, float& r) {
    const float g = latch_.next();
    float* ch[2] = {&l, &r};
    const double pk = std::max(std::fabs(double(l)), std::fabs(double(r)));
    env_ += (pk > env_ ? envA_ : envR_) * (pk - env_);
    if (g <= 0.f) return;
    if (++cnt_ >= 16) {
      cnt_ = 0;
      // level-dependent high-frequency loss: 18 kHz at silence, down to 6 kHz when the level is full, scaled by amount
      const double lev = env_ > 1.0 ? 1.0 : env_;
      corner_ = 18000.0 * std::pow(6000.0 / 18000.0, rolloff_ * std::sqrt(lev));
      lpA_ = rolloff_ <= 0.0 ? 1.0 : 1.0 - std::exp(-2.0 * M_PI * corner_ / sr_);
    }
    const double e = emph_, b = 1.0 - emA_;
    for (int c = 0; c < 2; ++c) {
      S& s = s_[c];
      double x = double(*ch[c]) + double(tex::kAntiDenormal);
      // head bump: band-pass around f0 added back
      s.bh += bumpHi_ * (x - s.bh);
      s.bl += bumpLo_ * (x - s.bl);
      x += bump_ * (s.bh - s.bl);
      // pre-emphasis: x + e * (x - lowpass(x))
      s.pl += emA_ * (x - s.pl);
      const double pre = x + e * (x - s.pl);
      // soft clip with gain 1 at small signals
      const double sat = pre + wet_ * (fastTanh(drive_ * pre) / drive_ - pre);  // amount 0: untouched
      // de-emphasis: exact inverse of the pre-emphasis one-pole/one-zero
      const double y = (sat - b * s.dx + (1.0 + e) * b * s.dy) / (1.0 + e - e * emA_);
      s.dx = sat;
      s.dy = y;
      // dynamic roll-off
      s.lp += lpA_ * (y - s.lp);
      *ch[c] += g * (float(s.lp) - *ch[c]);
    }
  }

 private:
  struct S {
    double bh = 0, bl = 0, pl = 0, dx = 0, dy = 0, lp = 0;
  };
  double sr_ = 48000, emA_ = 0.3, envA_ = 0.1, envR_ = 0.001, bumpHi_ = 0.01, bumpLo_ = 0.005, lpA_ = 0.9;
  double emph_ = 0, drive_ = 1, wet_ = 0, bump_ = 0, rolloff_ = 0, env_ = 0, corner_ = 18000;
  S s_[2];
  Latch latch_;
  int speed_ = Ips15, cnt_ = 0;
  float amount_ = 0;
};

// ------------------------------------------------------------------------------------------------ Rack
class CharRack {
 public:
  enum Slot { SlotLeveler = 0, SlotTube = 1, SlotIron = 2, SlotTape = 3, SlotComp = 4, kSlots = 5 };
  void prepare(double sr) {
    leveler.prepare(sr);
    tube.prepare(sr);
    iron.prepare(sr);
    tape.prepare(sr);
    comp.prepare(sr);
  }
  void reset() {
    leveler.reset();
    tube.reset();
    iron.reset();
    tape.reset();
    comp.reset();
  }
  int latency() const { return 0; }
  void enable(int s, bool on) {
    switch (s) {
      case SlotLeveler: leveler.setEnabled(on); break;
      case SlotTube: tube.setEnabled(on); break;
      case SlotIron: iron.setEnabled(on); break;
      case SlotTape: tape.setEnabled(on); break;
      default: comp.setEnabled(on); break;
    }
  }
  void amount(int s, float a) {
    switch (s) {
      case SlotLeveler: leveler.setAmount(a); break;
      case SlotTube: tube.setAmount(a); break;
      case SlotIron: iron.setAmount(a); break;
      case SlotTape: tape.setAmount(a); break;
      default: comp.setAmount(a); break;
    }
  }
  // Tube oversampling 1, 2 (default) or 4: a CPU/aliasing trade (see CHARACTER_RACK.md). Set it while the slot is off.
  void setTubeOversample(int os) { tube.setOversample(os); }
  void select(int s, int v) {
    switch (s) {
      case SlotLeveler: leveler.setSpeed(v); break;
      case SlotTube: tube.setColor(v); break;
      case SlotIron: iron.setCorner(v); break;
      case SlotTape: tape.setSpeed(v); break;
      default: comp.setCharacter(v); break;
    }
  }
  void process(float& l, float& r) {
    leveler.process(l, r);
    tube.process(l, r);
    iron.process(l, r);
    tape.process(l, r);
    comp.process(l, r);
  }
  Leveler leveler;
  Tube tube;
  Iron iron;
  Tape tape;
  Comp comp;
};

}  // namespace chr
}  // namespace zerog
