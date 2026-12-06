// Insights for ZERO-G AUDIO's input listener (the Vita's mic or a headset mic): level, clipping, DC offset, noise floor, pitch with note name, possible
// mains hum. Platform-free, tested on the PC. The Vita has no line input, so this hears whatever the microphone hears.
// The numbers describe the signal that reached the input; they are not a calibrated measurement (the mic gain is not known).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <cstdio>

namespace zerog {
namespace insight {

constexpr float kFloorDb = -120.f;
inline float toDb(double lin) { return lin > 1e-6 ? float(20.0 * std::log10(lin)) : kFloorDb; }

struct Stats {
  float peakDb = kFloorDb, rmsDb = kFloorDb, crestDb = 0.f, dcPct = 0.f, noiseFloorDb = kFloorDb;
  long clips = 0; bool floorKnown = false;
  bool pitched = false; float hz = 0.f; int midi = 0, cents = 0; char note[8] = "";
  int humHz = 0; float humDb = 0.f;   // 0 = none heard, otherwise 50 or 60
  double seconds = 0;
};

inline void noteName(float hz, int& midi, int& cents, char* out, size_t cap) {
  static const char* nm[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  const double m = 69.0 + 12.0 * std::log2(double(hz) / 440.0); const int n = int(std::lround(m));
  midi = n; cents = int(std::lround((m - n) * 100.0)); const int oct = n / 12 - 1; const int pc = ((n % 12) + 12) % 12;
  if (cap) { std::string s = std::string(nm[pc]) + std::to_string(n >= 0 ? oct : -2); size_t k = std::min(cap - 1, s.size()); for (size_t i = 0; i < k; ++i) out[i] = s[i]; out[k] = 0; }
}

class Meter {
 public:
  void init(float sampleRate) { sr_ = sampleRate > 4000.f ? sampleRate : 48000.f; reset(); }
  void reset() { s_ = Stats(); ring_.assign(2048, 0.f); wpos_ = 0; sinceP_ = 0; sumSq_ = 0; sumDc_ = 0; nAll_ = 0; peak_ = 0; blocks_.assign(kBlocks, 1e9f); bpos_ = 0; bfill_ = 0; hum_.clear(); }
  // One block of mono int16 samples (any size >= 1). Cheap enough to call for each 768-sample grain.
  void feed(const int16_t* x, size_t n) {
    if (!x || !n) return;
    double sq = 0, dc = 0; double pk = 0;
    for (size_t i = 0; i < n; ++i) {
      const double v = double(x[i]) / 32768.0; sq += v * v; dc += v; pk = std::max(pk, std::fabs(v));
      if (x[i] >= 32700 || x[i] <= -32700) ++s_.clips;
      ring_[wpos_] = float(v); wpos_ = (wpos_ + 1) & 2047; hum_.push_back(float(v));
    }
    sumSq_ += sq; sumDc_ += dc; nAll_ += n; peak_ = std::max(peak_, pk); s_.seconds += double(n) / sr_;
    const float blockRms = float(std::sqrt(sq / double(n)));
    blocks_[bpos_] = blockRms; bpos_ = (bpos_ + 1) % kBlocks; if (bfill_ < kBlocks) ++bfill_;
    // levels: running over the last ~second so a change shows up quickly
    const double a = std::min(1.0, double(n) / sr_ / 0.5);
    runSq_ += (sq / double(n) - runSq_) * a; runDc_ += (dc / double(n) - runDc_) * a;
    s_.rmsDb = toDb(std::sqrt(std::max(0.0, runSq_))); s_.peakDb = toDb(std::max(pk, peakRun_ * 0.9)); peakRun_ = std::max(pk, peakRun_ * 0.9);
    s_.crestDb = (s_.rmsDb > kFloorDb + 1.f && s_.peakDb > kFloorDb) ? std::max(0.f, s_.peakDb - s_.rmsDb) : 0.f;
    s_.dcPct = float(runDc_ * 100.0);
    if (bfill_ >= 40) { float mn = 1e9f; for (int i = 0; i < bfill_; ++i) mn = std::min(mn, blocks_[size_t(i)]); s_.noiseFloorDb = toDb(mn); s_.floorKnown = true; }
    sinceP_ += n; if (sinceP_ >= 2048) { sinceP_ = 0; pitch(); }
    if (hum_.size() >= size_t(sr_)) { humCheck(); hum_.clear(); }
  }
  const Stats& stats() const { return s_; }
 private:
  static constexpr int kBlocks = 320;
  void pitch() {
    if (s_.rmsDb < -50.f) { s_.pitched = false; return; }
    float w[2048]; for (int i = 0; i < 2048; ++i) w[i] = ring_[(wpos_ + size_t(i)) & 2047];
    double mean = 0; for (float v : w) mean += v; mean /= 2048.0; for (float& v : w) v = float(v - mean);
    const int lo = std::max(2, int(sr_ / 1000.f)), hi = std::min(1000, int(sr_ / 60.f)); if (hi <= lo + 2) { s_.pitched = false; return; }
    const int span = 2048 - hi - 2; double e0 = 0; for (int i = 0; i < span; ++i) e0 += double(w[i]) * w[i]; if (e0 < 1e-9) { s_.pitched = false; return; }
    std::vector<double> r(size_t(hi + 2), 0.0); double best = 0;
    for (int lag = lo - 1; lag <= hi + 1; ++lag) { double c = 0, e1 = 0; for (int i = 0; i < span; ++i) { c += double(w[i]) * w[i + lag]; e1 += double(w[i + lag]) * w[i + lag]; }
      r[size_t(lag)] = c / std::sqrt(e0 * e1 + 1e-12); }
    for (int lag = lo; lag <= hi; ++lag) best = std::max(best, r[size_t(lag)]);
    if (best < 0.6) { s_.pitched = false; return; }
    int pick = -1;   // the first (shortest) local maximum near the best, to avoid reporting an octave too low
    for (int lag = lo; lag <= hi; ++lag) if (r[size_t(lag)] >= 0.9 * best && r[size_t(lag)] >= r[size_t(lag - 1)] && r[size_t(lag)] >= r[size_t(lag + 1)]) { pick = lag; break; }
    if (pick < 0) { s_.pitched = false; return; }
    const double a = r[size_t(pick - 1)], b = r[size_t(pick)], c = r[size_t(pick + 1)]; const double den = a - 2 * b + c; const double off = std::fabs(den) > 1e-12 ? 0.5 * (a - c) / den : 0.0;
    const double lag = double(pick) + std::max(-1.0, std::min(1.0, off)); s_.hz = float(double(sr_) / lag); s_.pitched = true; noteName(s_.hz, s_.midi, s_.cents, s_.note, sizeof s_.note);
  }
  double goertzel(const std::vector<float>& x, double f) const {
    const double w = 2.0 * 3.14159265358979323846 * f / double(sr_), co = 2.0 * std::cos(w); double s1 = 0, s2 = 0;
    for (float v : x) { const double s0 = double(v) + co * s1 - s2; s2 = s1; s1 = s0; }
    return (s1 * s1 + s2 * s2 - co * s1 * s2) / double(x.size()) / double(x.size()) * 4.0;   // amplitude squared
  }
  double humScore(double f0) const {   // dB above the neighbouring frequencies, for the first two harmonics (the weaker of the two)
    double worst = 1e9;
    for (int h = 1; h <= 2; ++h) { const double f = f0 * h; const double p = goertzel(hum_, f), q = 0.5 * (goertzel(hum_, f - 6.0) + goertzel(hum_, f + 6.0)); worst = std::min(worst, 10.0 * std::log10((p + 1e-14) / (q + 1e-14))); }
    return worst;
  }
  void humCheck() {
    const double s50 = humScore(50.0), s60 = humScore(60.0), top = std::max(s50, s60);
    const double f0 = s50 >= s60 ? 50.0 : 60.0; const double amp = std::sqrt(goertzel(hum_, f0));
    if (top >= 10.0 && toDb(amp) > -70.f) { s_.humHz = int(f0); s_.humDb = toDb(amp); } else { s_.humHz = 0; s_.humDb = 0.f; }
  }
  float sr_ = 48000.f; Stats s_; std::vector<float> ring_; size_t wpos_ = 0, sinceP_ = 0; double sumSq_ = 0, sumDc_ = 0, peak_ = 0, runSq_ = 0, runDc_ = 0, peakRun_ = 0; size_t nAll_ = 0;
  std::vector<float> blocks_; int bpos_ = 0, bfill_ = 0; std::vector<float> hum_;
};

// Plain-language lines for the screen, most important first. Words only, no verdict on the user's gear.
inline std::vector<std::string> lines(const Stats& s) {
  std::vector<std::string> v; char b[160];
  if (s.rmsDb < -70.f && s.peakDb < -60.f) { v.push_back("No signal: the mic is muted, covered or the source is very quiet."); }
  if (s.clips > 0) { snprintf(b, sizeof b, "Clipping: %ld samples hit full scale. The source is too loud for this input.", s.clips); v.push_back(b); }
  else if (s.peakDb > -3.f) v.push_back("Peaks within 3 dB of full scale: little headroom.");
  else if (s.rmsDb > -70.f && s.peakDb < -40.f) v.push_back("Very quiet: the level is more than 40 dB below full scale.");
  if (std::fabs(s.dcPct) >= 1.f) { snprintf(b, sizeof b, "DC offset %+.1f%%: the input sits off centre (a DC-coupled or faulty input).", s.dcPct); v.push_back(b); }
  if (s.humHz) { snprintf(b, sizeof b, "Possible %d Hz mains hum at %.0f dBFS: check the cable and charger, move away from power supplies.", s.humHz, s.humDb); v.push_back(b); }
  if (s.floorKnown) { snprintf(b, sizeof b, "Noise floor %.0f dBFS (the quietest moment of the last 5 s)%s", s.noiseFloorDb, s.noiseFloorDb > -50.f ? ": noisy for a quiet room." : "."); v.push_back(b); }
  if (s.pitched) { snprintf(b, sizeof b, "Pitch %.1f Hz = %s, %+d cents.", s.hz, s.note, s.cents); v.push_back(b); }
  if (s.crestDb > 0.f && s.rmsDb > -60.f) { snprintf(b, sizeof b, "Crest factor %.1f dB (a sine is 3 dB; speech and drums are higher).", s.crestDb); v.push_back(b); }
  return v;
}

}  // namespace insight
}  // namespace zerog
