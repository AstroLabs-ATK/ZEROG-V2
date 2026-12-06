#pragma once
// DSP building blocks: crusher, oversampler, lookahead summing limiter, varispeed reader, tape stop.
// Plain C++, no allocation in process(), deterministic.
#include "common.h"

namespace zerog {

// ---------------------------------------------------------------- crusher
class Crusher {
 public:
  float bits = 12.f;      // >= 24 bypasses quantising
  float rateDiv = 1.f;    // sample-and-hold divider (fractional ok)
  bool dither = true;     // TPDF, 1 LSB peak each side
  explicit Crusher(uint64_t seed = 1) : rng_(seed) { reset(); }
  void reset() {
    phase_ = rateDiv - 1.f;
    held_ = 0.f;
  }
  float process(float x) {
    phase_ += 1.f;
    if (phase_ >= rateDiv) {
      phase_ -= rateDiv;
      held_ = quant(x);
    }
    return held_;
  }

 private:
  float quant(float x) {
    if (bits >= 24.f) return x;
    const float step = std::ldexp(2.f, -int(bits));  // 2 / 2^bits
    if (dither) x += (rng_.uniform() - rng_.uniform()) * step;
    return std::round(x / step) * step;
  }
  Rng rng_;
  float phase_ = 0.f, held_ = 0.f;
};

// ---------------------------------------------------------------- oversampler (L = 2 or 4)
// Kaiser-windowed sinc, odd length 32*L+1, cutoff 0.9 x input Nyquist. Polyphase up, decimating down.
// Total latency is 32 input samples for any L.
template <int L>
class Oversampler {
 public:
  static constexpr int kTaps = 32 * L + 1;
  static constexpr int kPadded = ((kTaps + L - 1) / L) * L;
  static constexpr int kM = kPadded / L;
  static constexpr int kLatency = 32;

  Oversampler() {
    designFilter();
    reset();
  }
  void reset() {
    std::fill(up_.begin(), up_.end(), 0.f);
    std::fill(down_.begin(), down_.end(), 0.f);
    upPos_ = 0;
    downPos_ = 0;
  }
  template <class F>
  float process(float x, F&& nonlinear) {
    upPos_ = upPos_ == 0 ? kM - 1 : upPos_ - 1;
    up_[size_t(upPos_)] = up_[size_t(upPos_ + kM)] = x;
    float y = 0.f;
    for (int p = 0; p < L; ++p) {
      float s = 0.f;
      const float* h = &hp_[size_t(p) * kM];
      const float* xs = &up_[size_t(upPos_)];
      for (int m = 0; m < kM; ++m) s += h[m] * xs[m];
      s = nonlinear(s * float(L));
      downPos_ = downPos_ == 0 ? kTaps - 1 : downPos_ - 1;
      down_[size_t(downPos_)] = down_[size_t(downPos_ + kTaps)] = s;
      if (p == 0) {
        const float* z = &down_[size_t(downPos_)];
        float acc = 0.f;
        for (int i = 0; i < kTaps; ++i) acc += h_[size_t(i)] * z[i];
        y = acc;
      }
    }
    return y;
  }
  float process(float x) {
    return process(x, [](float v) { return v; });
  }
  // multiply-accumulates per input sample (for cost estimates)
  static constexpr int macsPerSample() { return L * kM + kTaps; }

 private:
  static double bessel0(double x) {
    double s = 1, t = 1;
    for (int k = 1; k < 40; ++k) {
      t *= (x / (2.0 * k)) * (x / (2.0 * k));
      s += t;
    }
    return s;
  }
  void designFilter() {
    const double beta = 8.0, fc = 0.45 / double(L);  // cycles per high-rate sample
    const int mid = (kTaps - 1) / 2;
    double sum = 0;
    std::vector<double> h(static_cast<size_t>(kTaps));
    for (int i = 0; i < kTaps; ++i) {
      double n = i - mid;
      double sinc = n == 0 ? 2.0 * fc : std::sin(2.0 * kPiD * fc * n) / (kPiD * n);
      double r = double(i) / double(kTaps - 1) * 2.0 - 1.0;
      double w = bessel0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / bessel0(beta);
      h[size_t(i)] = sinc * w;
      sum += h[size_t(i)];
    }
    h_.assign(size_t(kTaps), 0.f);
    for (int i = 0; i < kTaps; ++i) h_[size_t(i)] = float(h[size_t(i)] / sum);
    hp_.assign(size_t(kPadded), 0.f);  // polyphase: hp_[p*kM + m] = h[p + m*L]
    for (int p = 0; p < L; ++p)
      for (int m = 0; m < kM; ++m) {
        int idx = p + m * L;
        hp_[size_t(p) * kM + m] = idx < kTaps ? h_[size_t(idx)] : 0.f;
      }
    up_.assign(size_t(2 * kM), 0.f);
    down_.assign(size_t(2 * kTaps), 0.f);
  }
  std::vector<float> h_, hp_, up_, down_;
  int upPos_ = 0, downPos_ = 0;
};

// ---------------------------------------------------------------- all-pass half-band 4x oversampler
// Structure and coefficients taken from plugins/OlliEQ/src/tube.h in the user's own MPC SDK project (MIT). The file gives
// no source for the coefficients, so every property used here is measured by tests/test_dsp.cpp (Q-series), not assumed.
// Two cascaded polyphase all-pass half-band filters (6 + 3 coefficients). Up then down is an all-pass: flat magnitude,
// the phase turns. No linear phase, so use it for saturators, not for anything that needs matched timing.
namespace halfband {
constexpr double kFirst[6] = {0.0602973910, 0.2159714446, 0.4125907204, 0.6043586265, 0.7727156537, 0.9238861387};
constexpr double kSecond[3] = {0.0702240593, 0.2850862804, 0.6845413589};
template <int N>
struct Path {
  double x[N] = {}, y[N] = {};
  double run(double in, const double* c) {
    for (int i = 0; i < N; ++i) {
      const double out = (in - y[i]) * c[2 * i] + x[i];
      x[i] = in;
      y[i] = out;
      in = out;
    }
    return in;
  }
};
struct Stage1 {
  Path<3> a, b;
  void up(double x, double& o0, double& o1) { o0 = a.run(x, kFirst); o1 = b.run(x, kFirst + 1); }
  double down(double v0, double v1) { return 0.5 * (a.run(v1, kFirst) + b.run(v0, kFirst + 1)); }
};
struct Stage2 {
  Path<2> a;
  Path<1> b;
  void up(double x, double& o0, double& o1) { o0 = a.run(x, kSecond); o1 = b.run(x, kSecond + 1); }
  double down(double v0, double v1) { return 0.5 * (a.run(v1, kSecond) + b.run(v0, kSecond + 1)); }
};
}  // namespace halfband

class HalfbandOversampler4 {
 public:
  // nonlinear(u) is applied to every 4x sample.
  template <class F>
  float process(float x, F&& nonlinear) {
    double half[2], out[2];
    up1_.up(double(x), half[0], half[1]);
    for (int i = 0; i < 2; ++i) {
      double u0, u1;
      up2_.up(half[i], u0, u1);
      out[i] = down2_.down(double(nonlinear(float(u0))), double(nonlinear(float(u1))));
    }
    return float(down1_.down(out[0], out[1]));
  }
  float process(float x) { return process(x, [](float v) { return v; }); }
  void reset() { *this = HalfbandOversampler4(); }

 private:
  halfband::Stage1 up1_, down1_;
  halfband::Stage2 up2_, down2_;
};

// ---------------------------------------------------------------- true-peak detector (4x interpolation)
// Same idea as ITU-R BS.1770 true-peak: 4x polyphase interpolation, take the largest magnitude. Own Kaiser design
// (129 taps), not the Annex 2 coefficients. Output is the largest |value| of the 4 phases around input sample n-16.
template <int L_>
class TruePeakT {
 public:
  static constexpr int L = L_, kTaps = 32 * L_ + 1, kM = 33, kLatency = 16;
  TruePeakT() {
    const double beta = 8.0, fc = 0.49 / double(L);
    const int mid = (kTaps - 1) / 2;
    double sum = 0;
    std::vector<double> h(static_cast<size_t>(kTaps));
    for (int i = 0; i < kTaps; ++i) {
      double n = i - mid;
      double sinc = n == 0 ? 2.0 * fc : std::sin(2.0 * kPiD * fc * n) / (kPiD * n);
      double r = double(i) / double(kTaps - 1) * 2.0 - 1.0;
      double w = bessel0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / bessel0(beta);
      h[size_t(i)] = sinc * w;
      sum += h[size_t(i)];
    }
    hp_.assign(size_t(L * kM), 0.f);
    for (int p = 0; p < L; ++p)
      for (int m = 0; m < kM; ++m) {
        int idx = p + m * L;
        hp_[size_t(p * kM + m)] = idx < kTaps ? float(h[size_t(idx)] / sum * L) : 0.f;
      }
    hist_.assign(size_t(2 * kM), 0.f);
    gain_ = 0.f;
    for (int p = 0; p < L; ++p) {
      float a = 0.f;
      for (int m = 0; m < kM; ++m) a += std::fabs(hp_[size_t(p * kM + m)]);
      gain_ = std::max(gain_, a);
    }
    reset();
  }
  float gain() const { return gain_; }
  void reset() {
    std::fill(hist_.begin(), hist_.end(), 0.f);
    pos_ = 0;
  }
  // gateAbove > 0: skip the 4x interpolation when it provably cannot exceed gateAbove. Every interpolated value is a
  // weighted sum of the last 33 samples, so |value| <= maxAbs(last 33) * gain_ (gain_ = largest sum of |weights|).
  // When skipped, the sample peak is returned (it is below gateAbove, so the caller sees "no overshoot").
  float process(float x, float gateAbove = 0.f) {
    pos_ = pos_ == 0 ? kM - 1 : pos_ - 1;
    hist_[size_t(pos_)] = hist_[size_t(pos_ + kM)] = x;
    const float* xs = &hist_[size_t(pos_)];
    if (gateAbove > 0.f) {
      float mx = 0.f;
      for (int m = 0; m < kM; ++m) mx = std::max(mx, std::fabs(xs[m]));
      if (mx * gain_ <= gateAbove) return std::fabs(xs[kM / 2]);
    }
    float peak = 0.f;
    for (int p = 0; p < L; ++p) {
      const float* h = &hp_[size_t(p * kM)];
      float acc = 0.f;
      for (int m = 0; m < kM; ++m) acc += h[m] * xs[m];
      peak = std::max(peak, std::fabs(acc));
    }
    return peak;
  }

 private:
  static double bessel0(double x) {
    double s = 1, t = 1;
    for (int k = 1; k < 40; ++k) {
      t *= (x / (2.0 * k)) * (x / (2.0 * k));
      s += t;
    }
    return s;
  }
  std::vector<float> hp_, hist_;
  float gain_ = 1.f;
  int pos_ = 0;
};

using TruePeak = TruePeakT<4>;

// ---------------------------------------------------------------- lookahead summing limiter
// gain(n) = boxcar( slidingMin(required gain) ) with release, delay = lookahead. By construction the
// gain applied to a sample never exceeds the gain that sample needs. Sample-peak by default; setTruePeak(true) adds a 4x detector.
class Limiter {
 public:
  explicit Limiter(float fs = 48000.f, float ceilingDb = -2.3f, float releaseMs = 80.f, float lookaheadMs = 1.5f) {
    configure(fs, ceilingDb, releaseMs, lookaheadMs);
  }
  // True-peak mode: the detector looks between the samples (4x), at the cost of kLatency+2 extra samples of delay.
  // factor 2 or 4: how many points are interpolated between samples. 2x under-reads by up to -20log10(cos(pi f/2)) dB
  // (0.7 dB at 0.25 fs, 1.8 dB at 0.4 fs); 4x by up to -20log10(cos(pi f/4)).
  void setTruePeak(bool on, int factor = 4) {
    tpOn_ = on;
    tp2x_ = factor == 2;
    reset();
  }
  void configure(float fs, float ceilingDb, float releaseMs, float lookaheadMs) {
    ceil_ = std::pow(10.f, ceilingDb / 20.f);
    dl_ = std::max(1, int(lookaheadMs * 0.001f * fs + 0.5f));
    relA_ = 1.f - std::exp(-1.f / (releaseMs * 0.001f * fs));
    reset();
  }
  // Changes the release time without touching any state (used by the adaptive limiter in summerchain.h).
  void setReleaseMs(float releaseMs, float fs) { relA_ = 1.f - std::exp(-1.f / (std::max(1.f, releaseMs) * 0.001f * fs)); }
  void reset() {
    const int W = dl_ + 1;
    dqIdx_.assign(size_t(W + 1), 0);
    dqVal_.assign(size_t(W + 1), 1.f);
    dqHead_ = 0;
    dqCount_ = 0;
    n_ = 0;
    mn_.assign(size_t(W), 1.f);
    dlyN_ = dl_ + (tpOn_ ? TruePeak::kLatency + 2 : 0);
    dlyL_.assign(size_t(dlyN_), 0.f);
    dlyR_.assign(size_t(dlyN_), 0.f);
    tpL_.reset();
    tpR_.reset();
    tp2L_.reset();
    tp2R_.reset();
    tp1_ = tp2_ = 0.f;
    pos_ = 0;
    dpos_ = 0;
    boxSum_ = double(W);
    rel_ = 1.f;
    clampHits_ = 0;
  }
  int latency() const { return dlyN_; }
  float ceiling() const { return ceil_; }
  int clampHits() const { return clampHits_; }
  float lastGain() const { return gain_; }
  void process(float& l, float& r) {
    const int W = dl_ + 1;
    float peak = std::max(std::fabs(l), std::fabs(r));
    if (tpOn_) {
      float t0 = tp2x_ ? std::max(tp2L_.process(l, ceil_), tp2R_.process(r, ceil_))
                       : std::max(tpL_.process(l, ceil_), tpR_.process(r, ceil_));
      peak = std::max(t0, std::max(tp1_, tp2_));  // 3 neighbours: covers both sides of every gap
      tp2_ = tp1_;
      tp1_ = t0;
    }
    float req = peak > ceil_ ? ceil_ / peak : 1.f;
    // sliding minimum over the last W requests, O(1) amortised (monotonic deque in a fixed ring)
    while (dqCount_ > 0 && dqVal_[size_t((dqHead_ + dqCount_ - 1) % (W + 1))] >= req) --dqCount_;
    dqIdx_[size_t((dqHead_ + dqCount_) % (W + 1))] = n_;
    dqVal_[size_t((dqHead_ + dqCount_) % (W + 1))] = req;
    ++dqCount_;
    while (dqIdx_[size_t(dqHead_)] + uint64_t(W) <= n_) {
      dqHead_ = (dqHead_ + 1) % (W + 1);
      --dqCount_;
    }
    const float m = dqVal_[size_t(dqHead_)];
    ++n_;
    boxSum_ += double(m) - double(mn_[size_t(pos_)]);
    mn_[size_t(pos_)] = m;
    float G = float(boxSum_ / W);
    rel_ = std::min(G, rel_ + (1.f - rel_) * relA_);
    gain_ = rel_;
    float outL = dlyL_[size_t(dpos_)] * rel_, outR = dlyR_[size_t(dpos_)] * rel_;
    dlyL_[size_t(dpos_)] = l;
    dlyR_[size_t(dpos_)] = r;
    dpos_ = (dpos_ + 1) % dlyN_;
    pos_ = (pos_ + 1) % W;
    l = guard(outL);
    r = guard(outR);
  }

 private:
  float guard(float v) {
    float hi = ceil_, lo = -ceil_;
    if (v > hi) {
      if (v > hi * 1.000001f) ++clampHits_;
      return hi;
    }
    if (v < lo) {
      if (v < lo * 1.000001f) ++clampHits_;
      return lo;
    }
    return v;
  }
  float ceil_ = 0.9f, relA_ = 0.001f, rel_ = 1.f, gain_ = 1.f;
  int dl_ = 72, dlyN_ = 72, pos_ = 0, dpos_ = 0, clampHits_ = 0;
  bool tpOn_ = false, tp2x_ = false;
  float tp1_ = 0.f, tp2_ = 0.f;
  TruePeakT<4> tpL_, tpR_;
  TruePeakT<2> tp2L_, tp2R_;
  double boxSum_ = 0;
  std::vector<float> dqVal_, mn_, dlyL_, dlyR_;
  std::vector<uint64_t> dqIdx_;
  int dqHead_ = 0, dqCount_ = 0;
  uint64_t n_ = 0;
};

// ---------------------------------------------------------------- varispeed reader (Catmull-Rom cubic)
inline float cubic(float ym1, float y0, float y1, float y2, float t) {
  float c1 = 0.5f * (y1 - ym1);
  float c2 = ym1 - 2.5f * y0 + 2.f * y1 - 0.5f * y2;
  float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
  return ((c3 * t + c2) * t + c1) * t + y0;
}

class VariSpeedReader {
 public:
  explicit VariSpeedReader(const std::vector<float>& buf) : buf_(&buf) {}
  void seek(double pos) { pos_ = pos; }
  double position() const { return pos_; }
  // returns the interpolated sample at the current position, then advances by speed (can be 0 or negative)
  float read(double speed) {
    const auto& b = *buf_;
    long i = long(std::floor(pos_));
    float t = float(pos_ - double(i));
    auto g = [&](long k) { return (k >= 0 && k < long(b.size())) ? b[size_t(k)] : 0.f; };
    float y = cubic(g(i - 1), g(i), g(i + 1), g(i + 2), t);
    pos_ += speed;
    return y;
  }

 private:
  const std::vector<float>* buf_;
  double pos_ = 0;
};

// tape-stop speed curve: 1 -> 0 over T seconds, (1 - t/T)^curve. integral = T / (curve + 1)
inline double tapeStopSpeed(double t, double T, double curve) {
  if (t >= T) return 0.0;
  return std::pow(1.0 - t / T, curve);
}

}  // namespace zerog
