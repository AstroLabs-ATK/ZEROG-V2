// Loudness meter in the style of ITU-R BS.1770 (K-weighting, 400 ms blocks, absolute gate -70 LUFS, relative gate -10 LU)
// for ZERO-G SUMMER, plus momentary (400 ms), short-term (3 s) and a loudness range (percentile 10..95 of short-term values).
// Stereo only; channel weights are 1.0. Platform-free; tests: tests/test_summer_loud.cpp.
//
// Sources: the 48 kHz K-weighting coefficients are the ones printed in Rec. ITU-R BS.1770 (pre-filter Table 1, RLB Table 2; read from
// the ITU text on 2026-12-05). For other sample rates the standard only says to keep the same response; this file designs the same
// two filters from f0/G/Q values used by common open implementations and test LU1 checks they reproduce the published 48 kHz
// coefficients. Loudness range follows the idea of EBU Tech 3342 but its hop (100 ms here) and exact gating are NOT verified against
// that document: treat range() as approximate. Integrated loudness of material shorter than 400 ms uses all of it (documented choice).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace zerog {
namespace loud {

struct Biquad { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };

// Stage 1 (head-related high shelf) and stage 2 (RLB high-pass), designed for any rate.
inline Biquad preFilter(double sr) {
  const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
  const double K = std::tan(3.14159265358979323846 * f0 / sr), Vh = std::pow(10.0, G / 20.0), Vb = std::pow(Vh, 0.4996667741545416);
  const double a0 = 1.0 + K / Q + K * K; Biquad b;
  b.b0 = (Vh + Vb * K / Q + K * K) / a0; b.b1 = 2.0 * (K * K - Vh) / a0; b.b2 = (Vh - Vb * K / Q + K * K) / a0;
  b.a1 = 2.0 * (K * K - 1.0) / a0; b.a2 = (1.0 - K / Q + K * K) / a0; return b;
}
inline Biquad rlbFilter(double sr) {
  const double f0 = 38.13547087602444, Q = 0.5003270373238773;
  const double K = std::tan(3.14159265358979323846 * f0 / sr); const double a0 = 1.0 + K / Q + K * K; Biquad b;
  b.b0 = 1.0; b.b1 = -2.0; b.b2 = 1.0; b.a1 = 2.0 * (K * K - 1.0) / a0; b.a2 = (1.0 - K / Q + K * K) / a0; return b;
}

constexpr double kSilence = -std::numeric_limits<double>::infinity();

class Meter {
 public:
  void prepare(double sr) { sr_ = sr > 1000.0 ? sr : 48000.0; pre_ = preFilter(sr_); rlb_ = rlbFilter(sr_); sub_ = size_t(std::floor(sr_ * 0.1 + 0.5)); reset(); }
  void reset() { for (auto& c : st_) for (auto& s : c) s[0] = s[1] = 0.0; acc_ = 0.0; cnt_ = 0; blocks_.clear(); }
  void feed(const float* l, const float* r, size_t n) {
    if (sub_ == 0) prepare(48000.0);
    for (size_t i = 0; i < n; ++i) {
      double x[2] = {l ? double(l[i]) : 0.0, r ? double(r[i]) : 0.0};
      for (int c = 0; c < 2; ++c) {
        if (!(x[c] == x[c]) || std::fabs(x[c]) > 1e6) x[c] = 0.0;
        double y = run(pre_, st_[c][0], x[c]); y = run(rlb_, st_[c][1], y); acc_ += y * y;
      }
      if (++cnt_ == sub_) { blocks_.push_back(acc_ / double(sub_)); acc_ = 0.0; cnt_ = 0; }
    }
  }
  // Pushes a final partial 100 ms block (normalised by its own length) so short material and tails are counted.
  void flush() { if (cnt_ > 0) { blocks_.push_back(acc_ / double(cnt_)); acc_ = 0.0; cnt_ = 0; } }
  double momentary() const { return windowLufs(4); }
  double shortTerm() const { return windowLufs(30); }
  double integrated() const {
    const size_t n = blocks_.size(); if (n == 0) return kSilence;
    std::vector<double> e;
    if (n < 4) e.push_back(mean(0, n)); else for (size_t j = 0; j + 4 <= n; ++j) e.push_back(mean(j, j + 4));
    return gatedLufs(e, 10.0);
  }
  double range() const {
    const size_t n = blocks_.size(); if (n < 30) return 0.0;
    std::vector<double> e; for (size_t j = 0; j + 30 <= n; ++j) e.push_back(mean(j, j + 30));
    std::vector<double> keep; double sum = 0.0; size_t k = 0;
    for (double v : e) if (lufs(v) > -70.0) { sum += v; ++k; }
    if (k == 0) return 0.0;
    const double thr = lufs(sum / double(k)) - 20.0;
    for (double v : e) if (lufs(v) > -70.0 && lufs(v) > thr) keep.push_back(lufs(v));
    if (keep.size() < 2) return 0.0;
    std::sort(keep.begin(), keep.end());
    return pct(keep, 0.95) - pct(keep, 0.10);
  }
  size_t blockCount() const { return blocks_.size(); }
  // Gain in dB that moves `current` LUFS to `target` LUFS; 0 for silence or non-finite input.
  static double gainToReach(double current, double target) { return (std::isfinite(current) && std::isfinite(target)) ? target - current : 0.0; }
 private:
  static double lufs(double ms) { return ms > 0.0 ? -0.691 + 10.0 * std::log10(ms) : kSilence; }
  static double pct(const std::vector<double>& s, double p) { const double pos = p * double(s.size() - 1); const size_t i = size_t(pos); const double f = pos - double(i); return i + 1 < s.size() ? s[i] * (1.0 - f) + s[i + 1] * f : s[i]; }
  double mean(size_t a, size_t b) const { double s = 0.0; for (size_t i = a; i < b; ++i) s += blocks_[i]; return s / double(b - a); }
  double windowLufs(size_t w) const { const size_t n = blocks_.size(); if (n == 0) return kSilence; const size_t k = std::min(n, w); return lufs(mean(n - k, n)); }
  static double gatedLufs(const std::vector<double>& e, double relDb) {
    double sum = 0.0; size_t k = 0;
    for (double v : e) if (lufs(v) > -70.0) { sum += v; ++k; }
    if (k == 0) return kSilence;
    const double thr = lufs(sum / double(k)) - relDb; sum = 0.0; k = 0;
    for (double v : e) if (lufs(v) > -70.0 && lufs(v) > thr) { sum += v; ++k; }
    return k ? lufs(sum / double(k)) : kSilence;
  }
  static double run(const Biquad& q, double* s, double x) { const double y = q.b0 * x + s[0]; s[0] = q.b1 * x - q.a1 * y + s[1]; s[1] = q.b2 * x - q.a2 * y; return y; }
  double sr_ = 48000.0; size_t sub_ = 4800, cnt_ = 0; double acc_ = 0.0;
  Biquad pre_, rlb_; double st_[2][2][2] = {};
  std::vector<double> blocks_;
};

}  // namespace loud
}  // namespace zerog
