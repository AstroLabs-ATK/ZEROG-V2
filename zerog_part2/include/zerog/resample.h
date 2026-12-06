// Streaming polyphase windowed-sinc resampler (interleaved stereo float), any rate to 48 kHz.
// Kaiser window (beta 8.6). Exact rational stepping (44.1 kHz -> 48 kHz is 160/147). For awkward rates the phase table is
// capped at 512 phases and linearly interpolated. Signal delay is taps/2 input frames; call flush() at the end of a track.
// Down-conversion uses more taps (64 * in/out) so the filter keeps its steepness. Header-only, tested on PC.
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace zerog {
namespace resample {

class Polyphase {
 public:
  void init(uint32_t inRate, uint32_t outRate = 48000, int tapsPerPhase = 64) {
    in_ = inRate ? inRate : outRate; out_ = outRate; pass_ = (in_ == out_);
    uint64_t a = in_, b = out_; while (b) { const uint64_t t = a % b; a = b; b = t; }
    L_ = out_ / uint32_t(a); M_ = in_ / uint32_t(a);
    T_ = tapsPerPhase; if (in_ > out_) T_ = int(double(tapsPerPhase) * double(in_) / double(out_) + 0.5); if (T_ < 8) T_ = 8; if (T_ > 1024) T_ = 1024;
    reset();
    if (pass_) { table_.clear(); return; }
    P_ = L_ <= 512 ? int(L_) : 512; interp_ = L_ > 512;
    table_.assign(size_t(P_ + 1) * size_t(T_), 0.f);
    const double wc = 0.97 * std::min(1.0, double(out_) / double(in_));   // cutoff in input-Nyquist units
    const double half = double(T_) * 0.5, beta = 8.6, i0b = bessel0(beta);
    for (int r = 0; r <= P_; ++r) {
      const double frac = double(r) / double(P_); double sum = 0;
      for (int j = 0; j < T_; ++j) {
        const double t = frac + double(j) - half;                       // distance from the represented time, in input samples
        const double x = std::fabs(t) / half; const double w = x >= 1.0 ? 0.0 : bessel0(beta * std::sqrt(1.0 - x * x)) / i0b;
        const double arg = 3.14159265358979323846 * wc * t; const double s = std::fabs(arg) < 1e-12 ? 1.0 : std::sin(arg) / arg;
        const double c = wc * s * w; table_[size_t(r) * size_t(T_) + size_t(j)] = float(c); sum += c;
      }
      if (sum != 0) for (int j = 0; j < T_; ++j) table_[size_t(r) * size_t(T_) + size_t(j)] = float(double(table_[size_t(r) * size_t(T_) + size_t(j)]) / sum);
    }
  }
  void reset() { pos_ = 0; hist_.assign(size_t(T_ > 0 ? T_ - 1 : 0) * 2, 0.f); }
  bool passthrough() const { return pass_; }
  int taps() const { return T_; }
  size_t outCapacityFor(size_t inFrames) const { return pass_ ? inFrames : size_t(double(inFrames) * double(L_) / double(M_)) + 4; }
  // Consumes all inFrames, writes up to outCap frames. Returns frames written (if outCap is too small, input beyond it is still consumed:
  // size out with outCapacityFor()).
  size_t process(const float* in, size_t inFrames, float* out, size_t outCap) {
    if (!in || !out) return 0;
    if (pass_) { const size_t n = inFrames < outCap ? inFrames : outCap; std::memcpy(out, in, n * 2 * sizeof(float)); return n; }
    const size_t H = size_t(T_ - 1);
    work_.resize((H + inFrames) * 2); std::memcpy(work_.data(), hist_.data(), H * 2 * sizeof(float)); if (inFrames) std::memcpy(work_.data() + H * 2, in, inFrames * 2 * sizeof(float));
    size_t k = 0; const int64_t N = int64_t(inFrames);
    while (pos_ / int64_t(L_) < N) {
      const int64_t i0 = pos_ / int64_t(L_); const uint32_t phase = uint32_t(pos_ % int64_t(L_));
      if (k >= outCap) { pos_ += int64_t(M_); continue; }
      const float* base = work_.data() + (size_t(i0) + H) * 2;   // newest sample; older ones are at lower addresses
      float a0, a1;
      if (!interp_) { acc(table_.data() + size_t(phase) * size_t(T_), base, a0, a1); }
      else {
        const double s = double(phase) * double(P_) / double(L_); const int r = int(s); const float f = float(s - double(r));
        float b0, b1; acc(table_.data() + size_t(r) * size_t(T_), base, a0, a1); acc(table_.data() + size_t(r + 1) * size_t(T_), base, b0, b1);
        a0 += (b0 - a0) * f; a1 += (b1 - a1) * f;
      }
      out[2 * k] = a0; out[2 * k + 1] = a1; ++k; pos_ += int64_t(M_);
    }
    pos_ -= N * int64_t(L_);
    std::memcpy(hist_.data(), work_.data() + inFrames * 2, H * 2 * sizeof(float));
    return k;
  }
  // Feeds taps/2 frames of silence so the tail of a track comes out.
  size_t flush(float* out, size_t outCap) {
    if (pass_) return 0;
    std::vector<float> z(size_t(T_ / 2) * 2, 0.f); return process(z.data(), size_t(T_ / 2), out, outCap);
  }

 private:
  void acc(const float* c, const float* base, float& l, float& r) const {
    double sl = 0, sr = 0; for (int j = 0; j < T_; ++j) { const float* x = base - size_t(j) * 2; sl += double(c[j]) * double(x[0]); sr += double(c[j]) * double(x[1]); }
    l = float(sl); r = float(sr);
  }
  static double bessel0(double x) { double s = 1, t = 1; const double q = x * x * 0.25; for (int k = 1; k < 60; ++k) { t *= q / (double(k) * double(k)); s += t; if (t < 1e-14 * s) break; } return s; }
  uint32_t in_ = 48000, out_ = 48000, L_ = 1, M_ = 1; int T_ = 64, P_ = 1; bool pass_ = true, interp_ = false; int64_t pos_ = 0;
  std::vector<float> table_, hist_, work_;
};

}  // namespace resample
}  // namespace zerog
