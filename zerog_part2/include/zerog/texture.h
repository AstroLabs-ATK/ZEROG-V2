#pragma once
// ZERO-G texture modules: Wobble, Dropout, NoiseBed, Worn, Vinyl, GrainStutter, and a rack that chains them.
//
// Design rules (so each module can be a ZERO-G stage, an MPC plugin, or both):
//  * One amount knob (0..1) per module, plus one optional selector. Nothing else is needed to get a useful sound.
//  * A latching enable with a click-free crossfade (Latch). Fully off => the module does no work and the
//    output is the input, sample for sample (Wobble: the input delayed by its fixed centre delay, always).
//  * No allocation after prepare(). Per-sample cost is a few multiplies; no transcendentals in process().
//  * Deterministic: the same seed and the same input give the same output on every platform.
//  * Stereo in/out, one sample at a time: process(float& l, float& r).
//
// Everything is original code written for this project; the only outside idea is the Voss-McCartney
// pink-noise scheme (a published algorithm, re-implemented here).
#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>
#include "common.h"

namespace zerog {
namespace tex {

// Flush tiny values to zero so decaying states never reach denormal numbers (slow on ARM and x86).
inline float flush(float x) { return (x > -1e-18f && x < 1e-18f) ? 0.f : x; }
// Added to the input of filters that can ring down to nothing, so their states never become denormal (-500 dB: inaudible,
// and far below one float step of any real signal, so it changes nothing when the input is not silent).
constexpr float kAntiDenormal = 1e-25f;
inline float clamp01(float x) { return x < 0.f ? 0.f : (x > 1.f ? 1.f : x); }
inline float dbToLin(float db) { return std::pow(10.f, db * 0.05f); }

// Smooth 0..1 weight from a linear ramp 0..1 (C1 continuous at both ends).
inline float smoothWeight(float s) { return s * s * (3.f - 2.f * s); }

// Latching enable. gain() is exactly 0 when settled off and exactly 1 when settled on.
class Latch {
 public:
  void prepare(double sr, float ms = 12.f) {
    const int n = std::max(1, int(sr * ms * 0.001));
    step_ = 1.f / float(n);
  }
  void set(bool on) { target_ = on ? 1.f : 0.f; }
  bool wanted() const { return target_ > 0.f; }
  void snap(bool on) { target_ = g_ = on ? 1.f : 0.f; }
  bool active() const { return g_ > 0.f || target_ > 0.f; }
  // Advance one sample and return the smoothed crossfade weight.
  float next() {
    if (g_ < target_) g_ = std::min(target_, g_ + step_);
    else if (g_ > target_) g_ = std::max(target_, g_ - step_);
    return g_ <= 0.f ? 0.f : (g_ >= 1.f ? 1.f : smoothWeight(g_));
  }

 private:
  float g_ = 0.f, target_ = 0.f, step_ = 0.01f;
};

namespace detail {
struct Gen {  // white -> 3 poles p; if q > 0 the result has 3 more poles q subtracted (a band-pass)
  float a = 0, b = 0, c = 0, d = 0, e = 0, f = 0;
  Rng rng{1};
  void reset(uint64_t seed) {
    a = b = c = d = e = f = 0;
    rng = Rng(seed);
  }
  float step(float p, float q, float norm) {
    const float x = (rng.uniform() * 2.f - 1.f) * 1.7320508f;
    a += p * (x - a);
    b += p * (a - b);
    c += p * (b - c);
    float y = c;
    if (q > 0.f) {
      d += q * (c - d);
      e += q * (d - e);
      f += q * (e - f);
      y = c - f;
    }
    return y * norm;
  }
};

// Exact unit-RMS normalisation, and RMS step per sample at unit RMS, of Gen(p, q) driven by unit-variance white noise.
inline void genStats(double p, double q, float& norm, float& stepPerUnit) {
  const int K = 40000;
  double var = 0, dvar = 0;
  for (int k = 0; k < K; ++k) {
    const double w = M_PI * (k + 0.5) / K;
    const std::complex<double> z(std::cos(w), -std::sin(w));
    const std::complex<double> hp = p / (1.0 - (1.0 - p) * z);
    std::complex<double> h = hp * hp * hp;
    if (q > 0) {
      const std::complex<double> hq = q / (1.0 - (1.0 - q) * z);
      h = h * (1.0 - hq * hq * hq);
    }
    const double m = std::norm(h);
    var += m;
    dvar += m * std::norm(1.0 - z);
  }
  norm = float(1.0 / std::sqrt(var / K));
  stepPerUnit = float(std::sqrt(dvar / var));
}
}  // namespace detail

// ---------------------------------------------------------------------------------------------
// Wobble: tape-style wow (below 4 Hz) and flutter (above 4 Hz) as a modulated delay.
// The amount sets the RMS pitch deviation: wow up to 0.40 %, flutter up to 0.12 % (about 7 and 2 cents).
// Mean delay is constant (the centre delay), so there is no pitch drift; latency() is always the centre delay.
class Wobble {
 public:
  void prepare(double sr, uint64_t seed = 1) {
    sr_ = sr;
    centre_ = std::max(16, int(std::lround(sr * 0.004)));
    size_t n = 1;
    while (n < size_t(2 * centre_ + 8)) n <<= 1;
    buf_[0].assign(n, 0.f);
    buf_[1].assign(n, 0.f);
    mask_ = n - 1;
    w_ = 0;
    latch_.prepare(sr);
    seed_ = seed;
    // Wow = three cascaded one-poles at 1 Hz (97.6 % of its pitch power is below 4 Hz).
    // Flutter = 3 poles at 12 Hz, minus those passed through 3 poles at 5 Hz (91 % of its pitch power is in 4-40 Hz).
    wowA_ = pole(1.0);
    fluHi_ = pole(12.0);
    fluLo_ = pole(5.0);
    calibrate();
    reset();
  }
  void reset() {
    std::fill(buf_[0].begin(), buf_[0].end(), 0.f);
    std::fill(buf_[1].begin(), buf_[1].end(), 0.f);
    gw_.reset(seed_);
    gf_.reset(seed_ ^ 0xA5A5A5A5ull);
    latch_.snap(latch_.wanted());
  }
  void setEnabled(bool on) { latch_.set(on); }
  void setAmount(float a) {
    amount_ = clamp01(a);
    pitchW_ = amount_ * 0.0040f;
    pitchF_ = amount_ * 0.0012f;
  }
  int latency() const { return centre_; }
  // Delay of the last wet read, in samples (for tests).
  float lastDelay() const { return lastTau_; }

  void process(float& l, float& r) {
    const size_t wi = w_ & mask_;
    buf_[0][wi] = l;
    buf_[1][wi] = r;
    const float g = latch_.next();
    const size_t di = (w_ - size_t(centre_)) & mask_;
    const float dl = buf_[0][di], dr = buf_[1][di];  // exact input delayed by the centre
    if (g > 0.f) {
      float tau = float(centre_) + ampW_ * pitchW_ * gw_.step(wowA_, 0.f, normW_) +
                  ampF_ * pitchF_ * gf_.step(fluHi_, fluLo_, normF_);
      const float lo = 4.f, hi = float(2 * centre_) - 4.f;
      tau = tau < lo ? lo : (tau > hi ? hi : tau);
      lastTau_ = tau;
      const float fi = std::floor(tau);
      const float t = tau - fi;
      const size_t base = w_ - size_t(fi);  // sample at delay floor(tau)
      const float wl = cubic(buf_[0], base, t), wr = cubic(buf_[1], base, t);
      l = dl + g * (wl - dl);
      r = dr + g * (wr - dr);
    } else {
      l = dl;
      r = dr;
    }
    ++w_;
  }

 private:
  using Gen = detail::Gen;
  float pole(double hz) const { return float(1.0 - std::exp(-2.0 * M_PI * hz / sr_)); }
  static float cubic(const std::vector<float>& b, size_t base, float t) {
    // Catmull-Rom through samples at delays fi-1, fi, fi+1, fi+2 (newest is the smallest delay).
    const size_t m = b.size() - 1;
    const float p0 = b[(base + 1) & m], p1 = b[base & m], p2 = b[(base - 1) & m], p3 = b[(base - 2) & m];
    return p1 + 0.5f * t * (p2 - p0 + t * (2.f * p0 - 5.f * p1 + 4.f * p2 - p3 + t * (3.f * (p1 - p2) + p3 - p0)));
  }
  void calibrate() {
    float dps = 1.f;
    detail::genStats(wowA_, 0.0, normW_, dps);
    ampW_ = 1.f / dps;
    detail::genStats(fluHi_, fluLo_, normF_, dps);
    ampF_ = 1.f / dps;
  }

  double sr_ = 48000;
  int centre_ = 192;
  std::vector<float> buf_[2];
  size_t mask_ = 511, w_ = 0;
  Latch latch_;
  Gen gw_, gf_;
  uint64_t seed_ = 1;
  float wowA_ = 0, fluHi_ = 0, fluLo_ = 0;
  float normW_ = 1, normF_ = 1, ampW_ = 1, ampF_ = 1;  // amp: delay RMS (samples) per unit pitch RMS
  float amount_ = 0, pitchW_ = 0, pitchF_ = 0, lastTau_ = 0;
};

// ---------------------------------------------------------------------------------------------
// Dropout: tape-like level dips with a high-frequency loss that follows the dip.
// amount 0 = none. amount 1 = about 5 dropouts a second, up to 24 dB deep, 6..70 ms long.
class Dropout {
 public:
  void prepare(double sr, uint64_t seed = 1) {
    sr_ = sr;
    seed_ = seed;
    latch_.prepare(sr);
    lpCoef_ = float(1.0 - std::exp(-2.0 * M_PI * 4000.0 / sr));
    reset();
  }
  void reset() {
    rng_ = Rng(seed_);
    lpL_ = lpR_ = 0.f;
    pos_ = len_ = 0;
    latch_.snap(latch_.wanted());
  }
  void setEnabled(bool on) { latch_.set(on); }
  void setAmount(float a) {
    amount_ = clamp01(a);
    rate_ = amount_ <= 0.f ? 0.f : 0.2f + 4.8f * amount_;
    pEvent_ = float(rate_ / sr_);
    maxDepthDb_ = 6.f + 18.f * amount_;
  }
  // Current dip weight 0..1 (for tests).
  float lastWeight() const { return lastW_; }
  long events() const { return nEvents_; }

  void process(float& l, float& r) {
    const float g = latch_.next();
    if (g <= 0.f && pos_ == 0) {
      // fully off: the filters still need to follow the input so re-enabling does not click
      lpL_ += lpCoef_ * (l + kAntiDenormal - lpL_);
      lpR_ += lpCoef_ * (r + kAntiDenormal - lpR_);
      lastW_ = 0.f;
      return;
    }
    if (pos_ == 0 && pEvent_ > 0.f && g > 0.f && rng_.uniform() < pEvent_) {
      len_ = int(sr_ * 0.001 * (6.0 + 64.0 * double(rng_.uniform() * rng_.uniform())));
      pos_ = 1;
      depthLin_ = 1.f - dbToLin(-(2.f + (maxDepthDb_ - 2.f) * rng_.uniform()));  // fraction removed at the bottom
      ++nEvents_;
    }
    float w = 0.f;
    if (pos_ > 0) {
      const float s = float(pos_) / float(len_);
      const float tri = 1.f - std::fabs(2.f * s - 1.f);
      w = smoothWeight(tri);
      if (++pos_ >= len_) pos_ = 0;
    }
    lastW_ = w;
    lpL_ += lpCoef_ * (l + kAntiDenormal - lpL_);
    lpR_ += lpCoef_ * (r + kAntiDenormal - lpR_);
    const float gain = 1.f - w * depthLin_;
    const float hf = 0.9f * w * depthLin_;  // deeper dip = more spacing loss = more HF loss
    const float wl = gain * (l + hf * (lpL_ - l)), wr = gain * (r + hf * (lpR_ - r));
    l += g * (wl - l);
    r += g * (wr - r);
  }

 private:
  double sr_ = 48000;
  uint64_t seed_ = 1;
  Latch latch_;
  Rng rng_{1};
  float lpCoef_ = 0.5f, lpL_ = 0, lpR_ = 0;
  float amount_ = 0, rate_ = 0, pEvent_ = 0, maxDepthDb_ = 6, depthLin_ = 0, lastW_ = 0;
  int pos_ = 0, len_ = 0;
  long nEvents_ = 0;
};

// ---------------------------------------------------------------------------------------------
// NoiseBed: procedural noise under the signal.
//  type  Hiss (white, high-passed at ~800 Hz), Tape (pink, low-passed at ~9 kHz), Dust (sparse crackle)
//  mode  Static (constant), Follow (noise rises with the signal), Duck (noise fills in when the signal is quiet)
// Hiss and Tape: amount sets the RMS level from -78 dBFS to -40 dBFS (Static).
// Dust: amount sets both the pop rate (2 to 30 per second) and the pop peak (-50 to -14 dBFS).
class NoiseBed {
 public:
  enum Type { Hiss = 0, Tape = 1, Dust = 2 };
  enum Mode { Static = 0, Follow = 1, Duck = 2 };

  void prepare(double sr, uint64_t seed = 1) {
    sr_ = sr;
    seed_ = seed;
    latch_.prepare(sr);
    envA_ = float(1.0 - std::exp(-1.0 / (0.003 * sr)));
    envR_ = float(1.0 - std::exp(-1.0 / (0.080 * sr)));
    hpCoef_ = float(1.0 - std::exp(-2.0 * M_PI * 800.0 / sr));
    lpCoef_ = float(1.0 - std::exp(-2.0 * M_PI * 9000.0 / sr));
    popDecay_ = float(std::exp(-1.0 / (0.0003 * sr)));
    reset();
    calibrate();
    reset();
  }
  void reset() {
    for (int c = 0; c < 2; ++c) {
      ch_[c] = Ch();
      ch_[c].rng = Rng(seed_ + 1000 * (c + 1));
    }
    env_ = 0.f;
    latch_.snap(latch_.wanted());
  }
  void setEnabled(bool on) { latch_.set(on); }
  void setType(int t) { type_ = t < 0 ? 0 : (t > 2 ? 2 : t); }
  void setMode(int m) { mode_ = m < 0 ? 0 : (m > 2 ? 2 : m); }
  void setAmount(float a) {
    amount_ = clamp01(a);
    level_ = dbToLin(-78.f + 38.f * amount_) * 1.f;
    popRate_ = 2.f + 28.f * amount_;
    popP_ = float(popRate_ / sr_);
    popPeak_ = dbToLin(-50.f + 36.f * amount_);
  }
  float lastGain() const { return lastGain_; }

  void process(float& l, float& r) {
    const float g = latch_.next();
    // envelope is tracked even when off so that enabling mid-note does not start from zero
    const float pk = std::max(std::fabs(l), std::fabs(r));
    env_ += (pk > env_ ? envA_ : envR_) * (pk - env_);
    if (env_ < 1e-20f) env_ = 0.f;
    if (g <= 0.f) return;
    float e = env_ * 3.f;
    e = e > 1.f ? 1.f : e;
    e = std::sqrt(e);
    float follow = 1.f;
    if (mode_ == Follow) follow = 0.15f + 0.85f * e;
    else if (mode_ == Duck) follow = 1.f - 0.85f * e;
    lastGain_ = follow;
    const float nl = gen(ch_[0]) * follow * g, nr = gen(ch_[1]) * follow * g;
    l += nl;
    r += nr;
  }

 private:
  struct Ch {
    Rng rng{1};
    float hp = 0, lp = 0, pop = 0;
    uint32_t counter = 0;
    float rows[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    float sum = 0;
  };
  float white(Ch& c) { return (c.rng.uniform() * 2.f - 1.f) * 1.7320508f; }  // unit variance
  float gen(Ch& c) {
    switch (type_) {
      case Hiss: {
        const float x = white(c);
        c.hp += hpCoef_ * (x - c.hp);
        return (x - c.hp) * level_ * hissNorm_;
      }
      case Tape: {
        // Voss-McCartney: 8 rows; row k is refreshed when bit k of the counter is the lowest set bit.
        ++c.counter;
        int k = 0;
        uint32_t v = c.counter;
        while (k < 7 && !(v & 1u)) {
          v >>= 1;
          ++k;
        }
        c.sum -= c.rows[k];
        c.rows[k] = white(c);
        c.sum += c.rows[k];
        const float x = (c.sum + white(c)) * (1.f / 3.0f);
        c.lp += lpCoef_ * (x - c.lp);
        return c.lp * level_ * tapeNorm_;
      }
      default: {
        c.pop = flush(c.pop * popDecay_);
        if (c.rng.uniform() < popP_) {
          const float u = c.rng.uniform();
          c.pop += (c.rng.uniform() < 0.5f ? -1.f : 1.f) * popPeak_ * (0.25f + 0.75f * u * u);
        }
        return c.pop;
      }
    }
  }
  // Measure the unit-level RMS of Hiss and Tape once so that "level" really is RMS.
  void calibrate() {
    const int n = int(sr_ * 5);
    const int savedType = type_;
    const float savedLevel = level_;
    level_ = 1.f;
    for (int t = 0; t < 2; ++t) {
      type_ = t;
      ch_[0] = Ch();
      ch_[0].rng = Rng(4242 + t);
      (t == 0 ? hissNorm_ : tapeNorm_) = 1.f;
      double s2 = 0;
      int cnt = 0;
      for (int i = 0; i < n; ++i) {
        const float y = gen(ch_[0]);
        if (i > int(sr_)) {
          s2 += double(y) * y;
          ++cnt;
        }
      }
      const float norm = float(1.0 / std::sqrt(s2 / cnt));
      (t == 0 ? hissNorm_ : tapeNorm_) = norm;
    }
    type_ = savedType;
    level_ = savedLevel;
  }

  double sr_ = 48000;
  uint64_t seed_ = 1;
  Latch latch_;
  Ch ch_[2];
  int type_ = Hiss, mode_ = Static;
  float envA_ = 0.1f, envR_ = 0.001f, env_ = 0, hpCoef_ = 0.1f, lpCoef_ = 0.5f, popDecay_ = 0.9f;
  float amount_ = 0, level_ = 0, popRate_ = 2, popP_ = 0, popPeak_ = 0, lastGain_ = 1;
  float hissNorm_ = 1, tapeNorm_ = 1;
};

// ---------------------------------------------------------------------------------------------
// Worn: a tired playback chain. amount 0 is nearly transparent; amount 1 is dull, thin and slightly lopsided.
//   * two-pole high-frequency roll-off, corner 18 kHz -> 3.5 kHz (exponential in amount)
//   * the corner wanders slowly (about 0.3 Hz, 6 % RMS at full amount, so peaks near +-20 %), like a head that is not quite square
//   * low-cut 20 Hz -> 55 Hz
//   * a little 2nd harmonic (asymmetric curve), up to 12 % x^2 at full amount; the low-cut removes its DC
// Everything is level-neutral at mid frequencies. The corner coefficient is refreshed every 32 samples.
class Worn {
 public:
  void prepare(double sr, uint64_t seed = 1) {
    sr_ = sr;
    seed_ = seed;
    latch_.prepare(sr);
    float dps = 1.f;
    // the drift generator runs once per 32 samples, so its poles are set for sr/32
    driftPole_ = float(1.0 - std::exp(-2.0 * M_PI * 0.3 / (sr / 32.0)));
    detail::genStats(driftPole_, 0.0, driftNorm_, dps);
    setAmount(amount_);
    reset();
  }
  void reset() {
    drift_.reset(seed_);
    for (int c = 0; c < 2; ++c) a1_[c] = a2_[c] = hp_[c] = 0.f;
    cnt_ = 0;
    refresh();
    latch_.snap(latch_.wanted());
  }
  void setEnabled(bool on) { latch_.set(on); }
  void setAmount(float a) {
    amount_ = clamp01(a);
    fc0_ = 18000.0 * std::pow(3500.0 / 18000.0, double(amount_));
    const double hp = 20.0 + 35.0 * double(amount_);
    hpCoef_ = float(1.0 - std::exp(-2.0 * M_PI * hp / sr_));
    k2_ = 0.12f * amount_;
    driftDepth_ = 0.06f * amount_;
    refresh();
  }
  float corner() const { return float(fcNow_); }

  void process(float& l, float& r) {
    const float g = latch_.next();
    if (g <= 0.f) return;
    if (++cnt_ >= 32) {
      cnt_ = 0;
      refresh();
    }
    float y[2] = {l, r};
    for (int c = 0; c < 2; ++c) {
      float x = y[c] + kAntiDenormal;
      x += k2_ * x * x;
      hp_[c] += hpCoef_ * (x - hp_[c]);
      x -= hp_[c];
      a1_[c] += lpCoef_ * (x - a1_[c]);
      a2_[c] += lpCoef_ * (a1_[c] - a2_[c]);
      y[c] = a2_[c];
    }
    l += g * (y[0] - l);
    r += g * (y[1] - r);
  }

 private:
  void refresh() {
    const float d = drift_.step(driftPole_, 0.f, driftNorm_);
    double f = fc0_ * (1.0 + double(driftDepth_) * double(d));
    f = f < 800.0 ? 800.0 : (f > 20000.0 ? 20000.0 : f);
    fcNow_ = f;
    // two identical poles: -3 dB at 0.644 x pole frequency, so put the poles at 1.553 x corner
    const double fp = std::min(f * 1.553, 0.45 * sr_);
    lpCoef_ = float(1.0 - std::exp(-2.0 * M_PI * fp / sr_));
  }
  double sr_ = 48000, fc0_ = 18000, fcNow_ = 18000;
  uint64_t seed_ = 1;
  Latch latch_;
  detail::Gen drift_;
  float driftNorm_ = 1, driftPole_ = 0.0001f, driftDepth_ = 0, amount_ = 0, k2_ = 0, hpCoef_ = 0.01f, lpCoef_ = 0.5f;
  float a1_[2] = {0, 0}, a2_[2] = {0, 0}, hp_[2] = {0, 0};
  int cnt_ = 0;
};

// ---------------------------------------------------------------------------------------------
// Vinyl: surface noise as a worn record plays it.
//   * hiss        broadband, softened at the top by the stylus (10 kHz), -80 -> -50 dBFS RMS
//   * crackle     dense small clicks, independent per channel, 20 -> 400 per second, peaks follow a log-normal spread
//   * pops        a few big clicks stored on one revolution (1.8 s at 33 1/3 rpm, 1.33 s at 45 rpm); they come back at
//                 the same place every turn, with a little level change from turn to turn
//   * rumble      motor/platter noise below 25 Hz, mono, -70 -> -46 dBFS
// Amount is "age": it raises every layer together. Click shape: a fast rise and a short decay (about 0.25 ms).
class Vinyl {
 public:
  enum Rpm { R33 = 0, R45 = 1 };
  void prepare(double sr, uint64_t seed = 1) {
    sr_ = sr;
    seed_ = seed;
    latch_.prepare(sr);
    d1_ = float(std::exp(-1.0 / (0.00025 * sr)));
    d2_ = float(std::exp(-1.0 / (0.00008 * sr)));
    pd1_ = float(std::exp(-1.0 / (0.0020 * sr)));
    pd2_ = float(std::exp(-1.0 / (0.00020 * sr)));
    const double a = 1.0 - std::exp(-2.0 * M_PI * 10000.0 / sr);
    hissLp_ = float(a);
    hissNorm_ = float(1.0 / std::sqrt(a / (2.0 - a)));  // exact RMS of a one-pole low-passed unit white noise
    float dps = 1.f;
    rumblePole_ = float(1.0 - std::exp(-2.0 * M_PI * 25.0 / sr));
    detail::genStats(rumblePole_, 0.0, rumbleNorm_, dps);
    events_.reserve(32);
    sched_.reserve(32);
    setRpm(rpm_);
    setAmount(amount_);
    reset();
  }
  void reset() {
    for (int c = 0; c < 2; ++c) {
      ch_[c] = Ch();
      ch_[c].rng = Rng(seed_ + 7000 * (c + 1));
    }
    rumble_.reset(seed_ ^ 0x77ull);
    revRng_ = Rng(seed_ ^ 0x1234ull);
    pos_ = 0;
    next_ = 0;
    popA_ = popB_ = 0.f;
    for (auto& e : events_) e.jit = 1.f;
    latch_.snap(latch_.wanted());
  }
  void setEnabled(bool on) { latch_.set(on); }
  void setRpm(int r) {
    rpm_ = r ? R45 : R33;
    period_ = size_t(std::lround(sr_ * 60.0 / (rpm_ == R45 ? 45.0 : 100.0 / 3.0)));
    buildDisc();
    pos_ = 0;
    schedule();
  }
  size_t revolution() const { return period_; }
  void setAmount(float a) {
    amount_ = clamp01(a);
    hiss_ = dbToLin(-80.f + 30.f * amount_);
    crackRate_ = amount_ <= 0.f ? 0.f : 20.f + 380.f * amount_;
    crackP_ = float(crackRate_ / sr_);
    crackPk_ = dbToLin(-64.f + 30.f * amount_);
    rumble_lvl_ = dbToLin(-70.f + 24.f * amount_);
    popPeak_ = dbToLin(-30.f + 18.f * amount_);
    nPops_ = amount_ <= 0.f ? 0 : 1 + int(std::lround(5.0 * amount_));
    schedule();
  }

  void process(float& l, float& r) {
    const float g = latch_.next();
    if (g <= 0.f && popA_ == 0.f) {
      return;
    }
    // revolution clock: pops come from the stored disc
    float popL = 0.f, popR = 0.f;
    while (next_ < sched_.size() && events_[sched_[next_]].pos == pos_) {
      const Event& e = events_[sched_[next_]];
      const float amp = popPeak_ * e.amp * e.jit;
      popA_ += amp;
      popB_ += amp;
      ++next_;
    }
    popA_ = flush(popA_ * pd1_);
    popB_ = flush(popB_ * pd2_);
    popL = popA_ - popB_;
    popR = 0.85f * popL;
    if (++pos_ >= period_) {
      pos_ = 0;
      next_ = 0;
      for (auto& e : events_) e.jit = 0.7f + 0.3f * revRng_.uniform();
    }
    const float rum = rumble_.step(rumblePole_, 0.f, rumbleNorm_) * rumble_lvl_;
    float n[2];
    for (int c = 0; c < 2; ++c) {
      Ch& k = ch_[c];
      const float w = (k.rng.uniform() * 2.f - 1.f) * 1.7320508f;
      k.lp += hissLp_ * (w - k.lp);
      float x = k.lp * hissNorm_ * hiss_;
      k.a = flush(k.a * d1_);
      k.b = flush(k.b * d2_);
      if (k.rng.uniform() < crackP_) {
        const float amp = crackPk_ * std::exp(0.9f * k.rng.gauss()) * (k.rng.uniform() < 0.5f ? -1.f : 1.f) * 0.5f;
        k.a += amp;
        k.b += amp;
      }
      x += k.a - k.b + rum;
      n[c] = x;
    }
    l += g * (n[0] + popL);
    r += g * (n[1] + popR);
  }

 private:
  struct Event {
    size_t pos;
    float amp, jit;
  };
  struct Ch {
    Rng rng{1};
    float lp = 0, a = 0, b = 0;
  };
  void buildDisc() {
    Rng d(seed_ ^ 0xD15Cull);
    events_.clear();
    for (int i = 0; i < 24; ++i) {
      Event e;
      e.pos = size_t(d.uniform() * float(period_ - 1));
      const float u = d.uniform();
      e.amp = (d.uniform() < 0.5f ? -1.f : 1.f) * (0.3f + 0.7f * u * u);
      e.jit = 1.f;
      events_.push_back(e);
    }
  }
  // The first nPops_ events (in creation order, so positions stay put as the amount changes), sorted by position.
  void schedule() {
    sched_.clear();
    for (int i = 0; i < nPops_ && i < int(events_.size()); ++i) sched_.push_back(size_t(i));
    std::sort(sched_.begin(), sched_.end(), [&](size_t a, size_t b) { return events_[a].pos < events_[b].pos; });
    next_ = 0;
    while (next_ < sched_.size() && events_[sched_[next_]].pos < pos_) ++next_;
  }

  double sr_ = 48000;
  uint64_t seed_ = 1;
  Latch latch_;
  Ch ch_[2];
  detail::Gen rumble_;
  Rng revRng_{1};
  std::vector<Event> events_;
  std::vector<size_t> sched_;
  size_t period_ = 86400, pos_ = 0, next_ = 0;
  int rpm_ = R33, nPops_ = 0;
  float d1_ = 0, d2_ = 0, pd1_ = 0, pd2_ = 0, hissLp_ = 0.5f, hissNorm_ = 1, rumblePole_ = 0, rumbleNorm_ = 1;
  float amount_ = 0, hiss_ = 0, crackRate_ = 0, crackP_ = 0, crackPk_ = 0, rumble_lvl_ = 0, popPeak_ = 0;
  float popA_ = 0, popB_ = 0;
};

// ---------------------------------------------------------------------------------------------
// GrainStutter: captures the last 40 / 80 / 160 ms and repeats it 2..6 times, replacing the input while it plays.
//  * chance: amount 0 = never, 1 = about 4 stutters a second (they cannot overlap)
//  * the slice repeats with two overlapped Hann windows (hop = half a slice), so there are no seams
//  * one stutter in four plays the slice backwards
//  * zero latency: it only ever reads what has already gone by. trigger() starts one by hand (for a clock or a pad)
class GrainStutter {
 public:
  void prepare(double sr, uint64_t seed = 1) {
    sr_ = sr;
    seed_ = seed;
    latch_.prepare(sr);
    size_t n = 1;
    while (n < size_t(sr * 0.5)) n <<= 1;
    ring_[0].assign(n, 0.f);
    ring_[1].assign(n, 0.f);
    mask_ = n - 1;
    const size_t maxL = size_t(sr * 0.165) + 4;
    slice_[0].assign(maxL, 0.f);
    slice_[1].assign(maxL, 0.f);
    win_.assign(maxL, 0.f);
    fadeIn_ = std::max(1, int(sr * 0.004));
    fadeOut_ = std::max(1, int(sr * 0.008));
    setSize(size_);
    setAmount(amount_);
    reset();
  }
  void reset() {
    std::fill(ring_[0].begin(), ring_[0].end(), 0.f);
    std::fill(ring_[1].begin(), ring_[1].end(), 0.f);
    rng_ = Rng(seed_);
    w_ = 0;
    active_ = false;
    latch_.snap(latch_.wanted());
  }
  void setEnabled(bool on) { latch_.set(on); }
  void setAmount(float a) {
    amount_ = clamp01(a);
    pStart_ = float((amount_ <= 0.f ? 0.0 : 0.25 + 3.75 * double(amount_)) / sr_);
  }
  void setSize(int s) {
    size_ = s < 0 ? 0 : (s > 2 ? 2 : s);
    static const double ms[3] = {40.0, 80.0, 160.0};
    len_ = std::max<size_t>(8, size_t(sr_ * ms[size_] * 0.001)) & ~size_t(1);  // even, so the half-hop is exact
    if (len_ + 2 > slice_[0].size()) len_ = (slice_[0].size() - 2) & ~size_t(1);
    for (size_t i = 0; i < len_; ++i) win_[i] = 0.5f - 0.5f * std::cos(2.f * float(M_PI) * float(i) / float(len_));
  }
  size_t sliceLength() const { return len_; }
  long stutters() const { return nStutters_; }
  bool playing() const { return active_; }
  // Start a stutter now (ignored while one is playing).
  void trigger() {
    if (active_ || w_ < len_) return;
    const size_t base = w_ - len_;  // oldest sample of the slice
    for (size_t i = 0; i < len_; ++i) {
      slice_[0][i] = ring_[0][(base + i) & mask_];
      slice_[1][i] = ring_[1][(base + i) & mask_];
    }
    reps_ = 2 + int(rng_.uniform() * 5.f);
    if (reps_ > 6) reps_ = 6;
    reverse_ = rng_.uniform() < 0.25f;
    total_ = size_t(reps_) * len_;
    t_ = 0;
    active_ = true;
    ++nStutters_;
  }

  void process(float& l, float& r) {
    const size_t wi = w_ & mask_;
    ring_[0][wi] = l;
    ring_[1][wi] = r;
    ++w_;
    const float g = latch_.next();
    if (!active_) {
      if (g > 0.f && pStart_ > 0.f && w_ > len_ && rng_.uniform() < pStart_) trigger();
      if (!active_) return;
    }
    // two overlapped Hann taps, half a slice apart
    const size_t p = t_ % len_, q = (p + len_ / 2) % len_;
    const size_t ip = reverse_ ? len_ - 1 - p : p, iq = reverse_ ? len_ - 1 - q : q;
    const float gl = win_[p] * slice_[0][ip] + win_[q] * slice_[0][iq];
    const float gr = win_[p] * slice_[1][ip] + win_[q] * slice_[1][iq];
    float m = 1.f;
    if (t_ < size_t(fadeIn_)) m = float(t_) / float(fadeIn_);
    const size_t left = total_ - t_;
    if (left < size_t(fadeOut_)) m = std::min(m, float(left) / float(fadeOut_));
    m = smoothWeight(m) * g;
    l += m * (gl - l);
    r += m * (gr - r);
    if (++t_ >= total_) active_ = false;
  }

 private:
  double sr_ = 48000;
  uint64_t seed_ = 1;
  Latch latch_;
  Rng rng_{1};
  std::vector<float> ring_[2], slice_[2], win_;
  size_t mask_ = 0, w_ = 0, len_ = 3840, total_ = 0, t_ = 0;
  int size_ = 1, reps_ = 2, fadeIn_ = 192, fadeOut_ = 384;
  float amount_ = 0, pStart_ = 0;
  bool active_ = false, reverse_ = false;
  long nStutters_ = 0;
};

// ---------------------------------------------------------------------------------------------
// Rack: Stutter -> Wobble -> Worn -> Dropout -> Vinyl -> Noise Bed, each with its own enable and amount.
// Latency is Wobble's centre delay, always, whether or not Wobble is enabled.
// Slot numbers 0..2 are unchanged from v0.4 (Wobble, Dropout, Noise); 3..5 are new.
class Rack {
 public:
  enum Slot { SlotWobble = 0, SlotDropout = 1, SlotNoise = 2, SlotWorn = 3, SlotVinyl = 4, SlotStutter = 5, kSlots = 6 };
  void prepare(double sr, uint64_t seed = 1) {
    wobble.prepare(sr, seed);
    dropout.prepare(sr, seed + 11);
    noise.prepare(sr, seed + 23);
    worn.prepare(sr, seed + 31);
    vinyl.prepare(sr, seed + 43);
    stutter.prepare(sr, seed + 59);
  }
  void reset() {
    wobble.reset();
    dropout.reset();
    noise.reset();
    worn.reset();
    vinyl.reset();
    stutter.reset();
  }
  int latency() const { return wobble.latency(); }
  void enable(int slot, bool on) {
    switch (slot) {
      case SlotWobble: wobble.setEnabled(on); break;
      case SlotDropout: dropout.setEnabled(on); break;
      case SlotNoise: noise.setEnabled(on); break;
      case SlotWorn: worn.setEnabled(on); break;
      case SlotVinyl: vinyl.setEnabled(on); break;
      default: stutter.setEnabled(on); break;
    }
  }
  void amount(int slot, float a) {
    switch (slot) {
      case SlotWobble: wobble.setAmount(a); break;
      case SlotDropout: dropout.setAmount(a); break;
      case SlotNoise: noise.setAmount(a); break;
      case SlotWorn: worn.setAmount(a); break;
      case SlotVinyl: vinyl.setAmount(a); break;
      default: stutter.setAmount(a); break;
    }
  }
  void process(float& l, float& r) {
    stutter.process(l, r);
    wobble.process(l, r);
    worn.process(l, r);
    dropout.process(l, r);
    vinyl.process(l, r);
    noise.process(l, r);
  }
  Wobble wobble;
  Dropout dropout;
  NoiseBed noise;
  Worn worn;
  Vinyl vinyl;
  GrainStutter stutter;
};

}  // namespace tex
}  // namespace zerog
