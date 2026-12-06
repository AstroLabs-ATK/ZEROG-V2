// Audio analysis for the visualizer and the sound check overlay: 32 log-spaced spectrum bands (2048-point Hann FFT),
// peak / RMS / peak-hold in dBFS, stereo correlation and width. Feed it the audio being played with push(), call update(dt) once per
// drawn frame; the ballistics depend on dt, not on the frame rate. Header-only, platform-free, tested on PC.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace zerog {
namespace analyze {

constexpr int kBands = 32, kFft = 2048;
constexpr float kFloorDb = -120.0f;

struct Readout {
  float bands[kBands] = {0};        // 0..1, maps -80 dBFS..0 dBFS, with fast attack and slow release
  float peakDb = kFloorDb;          // recent sample peak, dBFS, falls at 20 dB/s
  float peakHoldDb = kFloorDb;      // holds the highest peak for 1.5 s, then falls at 20 dB/s
  float rmsDb = kFloorDb;           // 300 ms running RMS of both channels, dBFS
  float correlation = 1.0f;         // +1 mono, 0 unrelated, -1 inverted (1 for silence)
  float width = 0.0f;               // side / (mid + side) energy, as an amplitude ratio: 0 mono .. 1 fully out of phase
};

class Analyzer {
 public:
  void init(float sampleRate = 48000.f) {
    sr_ = sampleRate > 1000.f ? sampleRate : 48000.f; mono_.assign(kFft, 0.f); wpos_ = 0; r_ = Readout(); resetBlock(); ms_ = ll_ = rr_ = lr_ = ss_ = mm_ = 0; peakLin_ = 0; holdLin_ = 0; holdAge_ = 0;
    for (int i = 0; i < kFft; ++i) win_[i] = 0.5 * (1.0 - std::cos(2.0 * 3.14159265358979323846 * double(i) / double(kFft)));
    for (int b = 0; b <= kBands; ++b) edge_[b] = bandEdge(b);
  }
  static double bandEdge(int i) { return 40.0 * std::pow(16000.0 / 40.0, double(i) / double(kBands)); }   // Hz; band b spans [edge(b), edge(b+1))
  void push(const float* stereo, size_t frames) {
    if (!stereo) return;
    for (size_t i = 0; i < frames; ++i) {
      float l = stereo[2 * i], r = stereo[2 * i + 1]; l = (l == l && std::fabs(l) < 8.f) ? l : 0.f; r = (r == r && std::fabs(r) < 8.f) ? r : 0.f;
      mono_[wpos_] = 0.5f * (l + r); wpos_ = (wpos_ + 1) & (kFft - 1);
      bl_ += double(l) * l; br_ += double(r) * r; blr_ += double(l) * r; const double m = 0.5 * (double(l) + r), s = 0.5 * (double(l) - r); bm_ += m * m; bs_ += s * s; ++bn_;
      blockPeak_ = std::max(blockPeak_, std::max(std::fabs(l), std::fabs(r)));
    }
  }
  void update(float dt) {
    dt = (dt > 0.f && dt < 1.f) ? dt : (dt >= 1.f ? 1.f : 0.f);
    // levels
    if (bn_) {
      const double a = 1.0 - std::exp(-double(dt) / 0.3), n = double(bn_);
      ll_ += (bl_ / n - ll_) * a; rr_ += (br_ / n - rr_) * a; lr_ += (blr_ / n - lr_) * a; mm_ += (bm_ / n - mm_) * a; ss_ += (bs_ / n - ss_) * a;
    }
    const double energy = 0.5 * (ll_ + rr_); r_.rmsDb = toDb(std::sqrt(std::max(0.0, energy)));
    const double den = std::sqrt(ll_ * rr_); r_.correlation = den > 1e-12 ? float(std::max(-1.0, std::min(1.0, lr_ / den))) : 1.0f;
    const double tot = mm_ + ss_; r_.width = tot > 1e-12 ? float(std::sqrt(ss_ / tot)) : 0.f;
    const float fall = std::pow(10.0f, -20.0f * dt / 20.0f);   // 20 dB per second
    peakLin_ = std::max(blockPeak_, peakLin_ * fall); r_.peakDb = toDb(peakLin_);
    if (blockPeak_ >= holdLin_) { holdLin_ = blockPeak_; holdAge_ = 0.f; } else { holdAge_ += dt; if (holdAge_ > 1.5f) holdLin_ *= fall; }
    r_.peakHoldDb = toDb(holdLin_);
    resetBlock();
    // spectrum
    for (int i = 0; i < kFft; ++i) { re_[i] = double(mono_[(wpos_ + size_t(i)) & (kFft - 1)]) * win_[i]; im_[i] = 0.0; }
    fft();
    const double binHz = double(sr_) / double(kFft); const float atk = 1.0f - std::exp(-dt / 0.02f), rel = 1.0f - std::exp(-dt / 0.25f);
    for (int b = 0; b < kBands; ++b) {
      int k0 = int(std::ceil(edge_[b] / binHz)), k1 = int(std::ceil(edge_[b + 1] / binHz)) - 1; if (k1 < k0) { k0 = k1 = int(std::lround(0.5 * (edge_[b] + edge_[b + 1]) / binHz)); }
      k0 = std::max(1, k0); k1 = std::min(kFft / 2 - 1, std::max(k0, k1)); double mx = 0;
      for (int k = k0; k <= k1; ++k) mx = std::max(mx, std::sqrt(re_[k] * re_[k] + im_[k] * im_[k]));
      const double amp = 4.0 * mx / double(kFft);   // Hann coherent gain 0.5: a sine of amplitude A gives A
      const float db = amp > 1e-6 ? float(20.0 * std::log10(amp)) : -120.f; const float t = std::max(0.f, std::min(1.f, (db + 80.f) / 80.f));
      r_.bands[b] += (t - r_.bands[b]) * (t > r_.bands[b] ? atk : rel);
    }
  }
  const Readout& read() const { return r_; }

 private:
  static float toDb(double lin) { return lin > 1e-6 ? float(20.0 * std::log10(lin)) : kFloorDb; }
  void resetBlock() { bl_ = br_ = blr_ = bm_ = bs_ = 0; bn_ = 0; blockPeak_ = 0.f; }
  void fft() {
    for (int i = 1, j = 0; i < kFft; ++i) { int bit = kFft >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) { std::swap(re_[i], re_[j]); std::swap(im_[i], im_[j]); } }
    for (int len = 2; len <= kFft; len <<= 1) {
      const double ang = -2.0 * 3.14159265358979323846 / double(len), wr = std::cos(ang), wi = std::sin(ang);
      for (int i = 0; i < kFft; i += len) { double cr = 1, ci = 0;
        for (int k = 0; k < len / 2; ++k) { const int a = i + k, b = i + k + len / 2; const double xr = re_[b] * cr - im_[b] * ci, xi = re_[b] * ci + im_[b] * cr; re_[b] = re_[a] - xr; im_[b] = im_[a] - xi; re_[a] += xr; im_[a] += xi; const double t = cr * wr - ci * wi; ci = cr * wi + ci * wr; cr = t; } }
    }
  }
  float sr_ = 48000.f; std::vector<float> mono_; size_t wpos_ = 0; Readout r_;
  double win_[kFft] = {0}, re_[kFft] = {0}, im_[kFft] = {0}, edge_[kBands + 1] = {0};
  double bl_ = 0, br_ = 0, blr_ = 0, bm_ = 0, bs_ = 0; size_t bn_ = 0; float blockPeak_ = 0.f;
  double ms_ = 0, ll_ = 0, rr_ = 0, lr_ = 0, mm_ = 0, ss_ = 0; float peakLin_ = 0.f, holdLin_ = 0.f, holdAge_ = 0.f;
};

}  // namespace analyze
}  // namespace zerog
