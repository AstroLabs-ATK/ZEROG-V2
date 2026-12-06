// ZERO-G SUMMER signal chain: stems in, one stereo bus out. Order (spec "Signal chain"):
//   stem strip: calibration -> clip gain stage (never transparent) -> trim -> polarity -> balance/pan -> mono-below -> mute/solo
//   summing network (Digital | Voltage | VirtualEarth) -> console feel (Iron, Tube) -> passive EQ -> voicing curve -> 3-band dynamics
//   -> bus compressor -> tape -> width (mid-band, with mono below) -> master mono-below -> Amount blend -> gain -> adaptive true-peak limiter.
// Reference: no colour anywhere (no clip stage, no summing model, no stages, no limiter); the strip keeps only mix decisions (trim, polarity,
// pan, mono-below, mute/solo) and the output is the plain double-precision sum. The reference output is delayed by the same latency as the processed
// output so the two are time-aligned for A/B and the null file.
// Amount (0..1): out = reference + Amount * (coloured - reference), taken before gain and limiter, so Amount 0 is the reference sum exactly.
// Per-stem delay (-2048..+2048 samples) is applied where the stem is READ (fetchDelayed), not inside the chain, so the chain stays zero-latency
// apart from the limiter; the chain's latency() is constant. Stages that are nonlinear run at the project rate with ADAA (clip stage) or the
// character-rack oversampling (Tube); there is no extra oversampling of the clip stage.
// set() applies every stage (it rebuilds the passive EQ), so call it when a control changes, from the thread that calls process() or while idle.
// Platform-free; no allocation in process(). Tests: tests/test_summer_chain.cpp.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include "charrack.h"
#include "clipstage.h"
#include "dsp.h"
#include "eqasync.h"
#include "resample.h"
#include "summingbus.h"
#include "voicing.h"

namespace zerog {
namespace chain {

constexpr int kMaxStems = bus::kMaxStems;
constexpr int kMaxDelay = 2048;
constexpr int kNoOffset = 1 << 30;
constexpr size_t kBlock = 256;
enum class OutFmt { Pcm16, Pcm24, Float32 };

struct StemSettings {
  stage::Flavour flavour = stage::Flavour::OpAmp;
  stage::Depth depth = stage::Depth::Subtle;
  float clipGainDb = 0.f, trimDb = 0.f, pan = 0.f;      // pan -1..+1 (mono source: constant-power pan, centre -3 dB; stereo source: balance)
  bool polarity = false, mute = false, solo = false, monoSource = false;
  float monoBelowHz = 0.f;                              // 0 = off; the side signal is high-passed here
  int delaySamples = 0;                                 // used by fetchDelayed()
};

struct Settings {
  bool reference = false;
  double calLevelDbfs = -18.0;                          // the level of your stems that should drive the clip stage like -18 dBFS does
  float amount = 1.f;
  bus::Mode busMode = bus::Mode::Digital; bus::Params busParams;
  bool iron = false; int ironCorner = 1; float ironAmount = 0.5f;
  bool tube = false; int tubeColor = 0; float tubeAmount = 0.5f;
  bool eqOn = false; eq::Settings eq;
  bool voicingOn = false; voice::Settings voicing;
  bool dynOn = false; float dynAmount = 0.3f;
  bool compOn = false; int compCharacter = 0; float compAmount = 0.4f;
  bool tapeOn = false; int tapeSpeed = 0; float tapeAmount = 0.4f;
  bool widthOn = false; float width = 1.f; float widthLoHz = 250.f, widthHiHz = 6000.f; float masterMonoBelowHz = 0.f;
  bool limiterOn = true; float ceilingDb = -1.f; bool truePeak = true;   // truePeak is informational: the limiter is always true-peak
  double targetLufs = -14.0; bool dither = true; OutFmt format = OutFmt::Pcm16;   // used by the renderer
};

// ---------------------------------------------------------------- stem preparation and alignment
struct Stem { std::vector<float> l, r; bool mono = false; size_t frames() const { return l.size(); } };

// interleaved (channels 1 or 2) at `rate` -> Stem at projectRate (polyphase). Mono input fills both channels and sets Stem::mono.
inline bool prepareStem(const float* data, size_t frames, int channels, uint32_t rate, uint32_t projectRate, Stem& out) {
  if (!data || frames == 0 || channels < 1 || channels > 2 || rate == 0 || projectRate == 0) return false;
  std::vector<float> st(frames * 2);
  for (size_t i = 0; i < frames; ++i) { st[2 * i] = data[i * size_t(channels)]; st[2 * i + 1] = data[i * size_t(channels) + size_t(channels - 1)]; }
  resample::Polyphase rs; rs.init(rate, projectRate);
  std::vector<float> o(rs.outCapacityFor(frames) * 2 + 2 * size_t(rs.taps()) + 16);
  size_t k = rs.process(st.data(), frames, o.data(), o.size() / 2);
  if (!rs.passthrough()) k += rs.flush(o.data() + 2 * k, o.size() / 2 - k);
  // the polyphase filter delays by taps/2 input frames; drop that so events keep their time
  size_t skip = rs.passthrough() ? 0 : size_t(double(rs.taps() / 2) * double(projectRate) / double(rate) + 0.5);
  const size_t want = rs.passthrough() ? frames : size_t(double(frames) * double(projectRate) / double(rate) + 0.5);
  if (skip > k) skip = k;
  out.l.assign(want, 0.f); out.r.assign(want, 0.f);
  for (size_t i = 0; i < want && skip + i < k; ++i) { out.l[i] = o[2 * (skip + i)]; out.r[i] = o[2 * (skip + i) + 1]; }
  out.mono = channels == 1; return true;
}

// Block [start, start+n) of the stem as if it were delayed by delay samples (zeros outside).
inline void fetchDelayed(const Stem& s, int delay, size_t start, size_t n, float* outL, float* outR) {
  for (size_t i = 0; i < n; ++i) {
    const int64_t p = int64_t(start + i) - int64_t(delay);
    const bool in = p >= 0 && size_t(p) < s.l.size();
    outL[i] = in ? s.l[size_t(p)] : 0.f; outR[i] = in ? s.r[size_t(p)] : 0.f;
  }
}

// Output length of a project: the longest stem including its delay (a negative delay shortens that stem, never below zero).
inline size_t projectLength(const std::vector<size_t>& lens, const std::vector<int>& delays) {
  size_t best = 0;
  for (size_t i = 0; i < lens.size(); ++i) { const int64_t e = int64_t(lens[i]) + (i < delays.size() ? int64_t(delays[i]) : 0); if (e > int64_t(best)) best = size_t(e); }
  return best;
}

// Cross-correlation lag d (|d| <= maxLag) such that b[i] ~ a[i-d] (b is a delayed by d). confidence = peak / sqrt(energy product), 0..1.
// Returns kNoOffset when the best normalised peak is below minConf or the signals are silent.
inline int estimateOffset(const float* a, const float* b, size_t n, int maxLag, double* confidence = nullptr, double minConf = 0.5) {
  if (confidence) *confidence = 0.0;
  if (!a || !b || n < 16 || maxLag < 0) return kNoOffset;
  double ea = 0, eb = 0; for (size_t i = 0; i < n; ++i) { ea += double(a[i]) * a[i]; eb += double(b[i]) * b[i]; }
  if (!(ea > 1e-18) || !(eb > 1e-18)) return kNoOffset;
  double best = -2.0; int bestLag = 0; const double nrm = std::sqrt(ea * eb);
  for (int d = -maxLag; d <= maxLag; ++d) {
    double s = 0; const int64_t i0 = d > 0 ? d : 0, i1 = d < 0 ? int64_t(n) + d : int64_t(n);
    for (int64_t i = i0; i < i1; ++i) s += double(b[size_t(i)]) * double(a[size_t(i - d)]);
    const double c = s / nrm; if (c > best) { best = c; bestLag = d; }
  }
  if (confidence) *confidence = best;
  return best >= minConf ? bestLag : kNoOffset;
}

// ---------------------------------------------------------------- small building blocks
namespace detail {
struct Bq {
  double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
  void hp(double sr, double f, double q = 0.7071067811865476) { design(sr, f, q, true); }
  void lp(double sr, double f, double q = 0.7071067811865476) { design(sr, f, q, false); }
  void design(double sr, double f, double q, bool high) {
    const double w = 6.283185307179586 * std::min(f, 0.45 * sr) / sr, c = std::cos(w), a = std::sin(w) / (2.0 * q), a0 = 1.0 + a;
    if (high) { b0 = (1 + c) / 2 / a0; b1 = -(1 + c) / a0; b2 = b0; } else { b0 = (1 - c) / 2 / a0; b1 = (1 - c) / a0; b2 = b0; }
    a1 = -2 * c / a0; a2 = (1 - a) / a0;
  }
  void reset() { z1 = z2 = 0; }
  double run(double x) {
    const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y;
    if (std::fabs(z1) < 1e-30) { z1 = 0; }
    if (std::fabs(z2) < 1e-30) { z2 = 0; }
    return y;
  }
};
inline double dbToLin(double db) { return std::pow(10.0, db / 20.0); }
}  // namespace detail

// Mid/side high-pass: the side signal is high-passed (mono below f). Off when f <= 0 (exact pass-through).
class MonoBelow {
 public:
  void prepare(double sr) { sr_ = sr; set(0.0); }
  void set(double hz) { hz_ = hz; if (hz > 0.0) { h_.hp(sr_, hz); } }
  void reset() { h_.reset(); }
  bool active() const { return hz_ > 0.0; }
  void process(double& l, double& r) {
    if (hz_ <= 0.0) return;
    const double m = 0.5 * (l + r), s = h_.run(0.5 * (l - r)); l = m + s; r = m - s;
  }
 private:
  double sr_ = 48000.0, hz_ = 0.0; detail::Bq h_;
};

// Three-band gentle dynamics. Linkwitz-Riley (2x2nd-order Butterworth) crossovers at 150 Hz and 3 kHz; band sum is allpass-flat
// (the high band also goes through the low crossover's allpass). Stereo-linked feed-forward compressors per band, threshold -24 dBFS,
// ratio 1 + amount (max 2:1), 10 ms attack, 150 ms release; amount 0 or off = exact bypass.
class Dyn3 {
 public:
  void prepare(double sr) {
    sr_ = sr; const double f1 = 150.0, f2 = 3000.0;
    for (int c = 0; c < 2; ++c) {
      for (int k = 0; k < 2; ++k) { lp2_[c][k].lp(sr, f2); hp2_[c][k].hp(sr, f2); lp1_[c][k].lp(sr, f1); hp1_[c][k].hp(sr, f1); lp1b_[c][k].lp(sr, f1); hp1b_[c][k].hp(sr, f1); }
    }
    aA_ = 1.0 - std::exp(-1.0 / (0.010 * sr)); aR_ = 1.0 - std::exp(-1.0 / (0.150 * sr)); reset(); set(false, 0.0f);
  }
  void set(bool on, float amount) { on_ = on && amount > 0.f; ratio_ = 1.0 + double(amount < 0.f ? 0.f : (amount > 1.f ? 1.f : amount)); }
  void reset() { for (int c = 0; c < 2; ++c) for (int k = 0; k < 2; ++k) { lp2_[c][k].reset(); hp2_[c][k].reset(); lp1_[c][k].reset(); hp1_[c][k].reset(); lp1b_[c][k].reset(); hp1b_[c][k].reset(); } for (double& e : env_) e = 0; for (double& g : gdb_) g = 0; }
  double reductionDb(int band) const { return -gdb_[band]; }
  void process(float& l, float& r) {
    if (!on_) return;
    double x[2] = {double(l), double(r)}, band[3][2];
    for (int c = 0; c < 2; ++c) {
      const double lo2 = lp2_[c][1].run(lp2_[c][0].run(x[c])), hi = hp2_[c][1].run(hp2_[c][0].run(x[c]));
      band[0][c] = lp1_[c][1].run(lp1_[c][0].run(lo2)); band[1][c] = hp1_[c][1].run(hp1_[c][0].run(lo2));
      band[2][c] = lp1b_[c][1].run(lp1b_[c][0].run(hi)) + hp1b_[c][1].run(hp1b_[c][0].run(hi));
    }
    double out[2] = {0, 0};
    for (int b = 0; b < 3; ++b) {
      const double pk = std::max(std::fabs(band[b][0]), std::fabs(band[b][1]));
      env_[b] += (pk > env_[b] ? aA_ : aR_) * (pk - env_[b]); if (env_[b] < 1e-30) env_[b] = 0;
      const double lv = 20.0 * std::log10(env_[b] + 1e-12); double g = 0;
      if (lv > -24.0) g = (lv - -24.0) * (1.0 / ratio_ - 1.0);
      gdb_[b] = g; const double gl = std::pow(10.0, g / 20.0);
      out[0] += band[b][0] * gl; out[1] += band[b][1] * gl;
    }
    l = float(out[0]); r = float(out[1]);
  }
 private:
  double sr_ = 48000, ratio_ = 1.0, aA_ = 0.01, aR_ = 0.001, env_[3] = {0, 0, 0}, gdb_[3] = {0, 0, 0}; bool on_ = false;
  detail::Bq lp2_[2][2], hp2_[2][2], lp1_[2][2], hp1_[2][2], lp1b_[2][2], hp1b_[2][2];
};

// Mid-band width: the side signal is scaled by `width` inside [loHz, hiHz] only (S' = S + (width-1) * bandpass(S)); the mid signal is untouched,
// so the mono sum never changes. width 1 or off = exact bypass.
class MidWidth {
 public:
  void prepare(double sr) { sr_ = sr; set(false, 1.f, 250.f, 6000.f); }
  void set(bool on, float width, float lo, float hi) {
    on_ = on && std::fabs(width - 1.f) > 1e-6f; w_ = double(width < 0.f ? 0.f : (width > 2.f ? 2.f : width));
    h_.hp(sr_, std::max(20.0, double(lo))); l_.lp(sr_, std::max(double(lo) * 1.5, double(hi)));
  }
  void reset() { h_.reset(); l_.reset(); }
  void process(float& l, float& r) {
    if (!on_) return;
    const double m = 0.5 * (double(l) + double(r)), s = 0.5 * (double(l) - double(r)), bp = l_.run(h_.run(s)), s2 = s + (w_ - 1.0) * bp;
    l = float(m + s2); r = float(m - s2);
  }
 private:
  double sr_ = 48000, w_ = 1.0; bool on_ = false; detail::Bq h_, l_;
};

// True-peak limiter whose release adapts to the material: sparse peaks recover quickly (30 ms), dense, constantly limited material
// recovers slowly (260 ms). The density is a smoothed fraction of samples with reduction.
class AdaptiveLimiter {
 public:
  void prepare(double sr, float ceilingDb, bool truePeak, int factor) {
    sr_ = float(sr); lim_.configure(float(sr), ceilingDb, 30.f, 1.5f); lim_.setTruePeak(truePeak, factor == 2 ? 2 : 4);
    dens_ = 0.f; prev_ = 1.f; cnt_ = 0; dA_ = 1.f - std::exp(-1.f / (0.5f * float(sr)));
  }
  void reset() { lim_.reset(); lim_.setReleaseMs(30.f, sr_); dens_ = 0.f; prev_ = 1.f; cnt_ = 0; }
  int latency() const { return lim_.latency(); }
  float lastGain() const { return lim_.lastGain(); }
  float currentReleaseMs() const { return 30.f + 230.f * std::min(1.f, dens_ * 4.f); }   // 25 % of the time attacking = full slow release
  float density() const { return dens_; }
  int clampHits() const { return lim_.clampHits(); }
  void process(float& l, float& r) {
    lim_.process(l, r);
    // density = fraction of time the limiter is actively pulling the gain down (not merely recovering, which would feed back on itself)
    const float g = lim_.lastGain(); dens_ += dA_ * ((g < prev_ - 1e-6f ? 1.f : 0.f) - dens_); prev_ = g;
    if (++cnt_ >= 32) { cnt_ = 0; lim_.setReleaseMs(currentReleaseMs(), sr_); }
  }
 private:
  Limiter lim_; float sr_ = 48000.f, dens_ = 0.f, dA_ = 0.f, prev_ = 1.f; int cnt_ = 0;
};

// ---------------------------------------------------------------- report
struct StemReport { double peak = 0, dc = 0; uint64_t clips = 0, nonFinite = 0, frames = 0; };
struct Report {
  StemReport stem[kMaxStems];
  double masterPeak = 0, corrSum = 0, corrNum = 0; uint64_t frames = 0;
  double pairCorr[kMaxStems][kMaxStems] = {};            // filled by finishReport()
  double minPairCorr = 1.0; int pairA = -1, pairB = -1;
  double masterCorrelation = 1.0; double maxReductionDb = 0;
};

// ---------------------------------------------------------------- the chain
class Chain {
 public:
  // oversample: 1, 2 or 4 (Tube oversampling and limiter true-peak factor); offline use 4.
  void prepare(double sr, int stems, bool offline, int oversample) {
    sr_ = sr > 8000.0 ? sr : 48000.0; n_ = stems < 1 ? 1 : (stems > kMaxStems ? kMaxStems : stems); offline_ = offline;
    os_ = oversample >= 4 ? 4 : (oversample >= 2 ? 2 : 1);
    for (int i = 0; i < kMaxStems; ++i) { clip_[i].prepare(sr_); for (int p = 0; p < 2; ++p) mb_[i][p].prepare(sr_); }
    bus_.prepare(n_); iron_.prepare(sr_); tube_.prepare(sr_); tube_.setOversample(os_); eq_.prepare(sr_); if (!offline_) { aeq_.prepare(sr_, s_.eq); } else { aeq_.stop(); } voice_.prepare(sr_);
    dyn_.prepare(sr_); comp_.prepare(sr_); tape_.prepare(sr_); width_.prepare(sr_); mbm_.prepare(sr_);
    scratch_.assign(size_t(kMaxStems) * 4 * kBlock + 8 * kBlock, 0.f); dscratch_.assign(4 * kBlock, 0.0);
    report_ = Report(); Settings d; set(d); gainTarget_ = gain_ = 1.0;
    lim_.prepare(sr_, d.ceilingDb, true, os_); lat_ = lim_.latency(); limDb_ = d.ceilingDb;
    dl_.assign(size_t(lat_) * 2 + 2, 0.f); dpos_ = 0;
  }
  void setStem(int i, const StemSettings& s) {
    if (i < 0 || i >= kMaxStems) return;
    st_[i] = s; clip_[i].set(s.flavour, s.depth, s.clipGainDb);
    for (int p = 0; p < 2; ++p) mb_[i][p].set(double(s.monoBelowHz));
    anySolo_ = false; for (int k = 0; k < n_; ++k) anySolo_ = anySolo_ || st_[k].solo;
  }
  const StemSettings& stem(int i) const { return st_[i < 0 ? 0 : (i >= kMaxStems ? kMaxStems - 1 : i)]; }
  void set(const Settings& s) {
    s_ = s; cal_ = detail::dbToLin(-18.0 - s.calLevelDbfs); amount_ = double(s.amount < 0.f ? 0.f : (s.amount > 1.f ? 1.f : s.amount));
    bus_.set(s.busMode, s.busParams);
    iron_.setCorner(s.ironCorner); iron_.setAmount(s.ironAmount); iron_.setEnabled(s.iron);
    tube_.setColor(s.tubeColor); tube_.setAmount(s.tubeAmount); tube_.setEnabled(s.tube);
    if (offline_) { eq_.set(s.eq); } else { aeq_.request(s.eq); }   // live: the audio thread never designs a circuit (eqasync.h)
    eqOn_ = s.eqOn; voice_.set(s.voicing); voiceOn_ = s.voicingOn;
    dyn_.set(s.dynOn, s.dynAmount);
    comp_.setCharacter(s.compCharacter); comp_.setAmount(s.compAmount); comp_.setEnabled(s.compOn);
    tape_.setSpeed(s.tapeSpeed); tape_.setAmount(s.tapeAmount); tape_.setEnabled(s.tapeOn);
    width_.set(s.widthOn, s.width, s.widthLoHz, s.widthHiHz); mbm_.set(double(s.masterMonoBelowHz));
    limOn_ = s.limiterOn;
    if (s.ceilingDb != limDb_) { limDb_ = s.ceilingDb; lim_.prepare(sr_, s.ceilingDb, true, os_); }   // the limiter is always true-peak (Settings.truePeak is not used)
  }
  // Exact gain applied before the limiter (the renderer's pass-2 loudness gain). immediate skips the 20 ms ramp.
  void setGainDb(double db, bool immediate = false) { gainTarget_ = std::pow(10.0, db / 20.0); if (immediate) gain_ = gainTarget_; }
  // Live (non-offline) chains design EQ changes off the audio thread. Where std::thread is unavailable (Vita, ZEROG_NO_STD_THREAD) call this every ~3 ms from one helper thread.
  void pumpEq() { aeq_.workOnce(); }
  int latency() const { return lat_; }
  void reset() {
    for (int i = 0; i < kMaxStems; ++i) { clip_[i].prepare(sr_); clip_[i].set(st_[i].flavour, st_[i].depth, st_[i].clipGainDb); for (int p = 0; p < 2; ++p) { mb_[i][p].reset(); } }
    if (offline_) { eq_.prepare(sr_); eq_.set(s_.eq); }   // live: the EQ keeps running through a restart (it cannot be redesigned on the audio thread)
    iron_.reset(); tube_.reset(); voice_.prepare(sr_); voice_.set(s_.voicing); dyn_.reset(); comp_.reset(); tape_.reset(); width_.reset(); mbm_.reset(); lim_.reset();
    std::fill(dl_.begin(), dl_.end(), 0.f); dpos_ = 0; report_ = Report(); gain_ = gainTarget_;
  }
  const Report& report() const { return report_; }
  Report finishReport() const {
    Report r = report_;
    for (int i = 0; i < n_; ++i) for (int j = i + 1; j < n_; ++j) {
      const double d = std::sqrt(cxx_[i] * cxx_[j]); const double c = d > 1e-18 ? cxy_[i][j] / d : 0.0; r.pairCorr[i][j] = r.pairCorr[j][i] = c;
      if (d > 1e-18 && c < r.minPairCorr) { r.minPairCorr = c; r.pairA = i; r.pairB = j; }
    }
    r.masterCorrelation = (mLL_ > 1e-18 && mRR_ > 1e-18) ? mLR_ / std::sqrt(mLL_ * mRR_) : 1.0; r.maxReductionDb = maxRed_;
    return r;
  }
  double limiterGain() const { return lastLimGain_; }
  double limiterReleaseMs() const { return lim_.currentReleaseMs(); }

  // l[i], r[i]: block of stem i at the project rate (r[i] may equal l[i] or be null for a mono source; null l[i] = silence).
  void process(const float* const* l, const float* const* r, size_t n, float* outL, float* outR) {
    size_t done = 0;
    while (done < n) {
      const size_t m = std::min(kBlock, n - done);
      const float* pl[kMaxStems]; const float* pr[kMaxStems];
      for (int i = 0; i < n_; ++i) { pl[i] = l && l[i] ? l[i] + done : nullptr; pr[i] = r && r[i] ? r[i] + done : (pl[i]); }
      block(pl, pr, m, outL + done, outR + done); done += m;
    }
  }

 private:
  static double balanceL(double p) { return p > 0.0 ? std::cos(p * 1.5707963267948966) : 1.0; }
  static double balanceR(double p) { return p < 0.0 ? std::cos(-p * 1.5707963267948966) : 1.0; }
  void block(const float* const* pl, const float* const* pr, size_t m, float* outL, float* outR) {
    float* const colL = scratch_.data(); float* const colR = colL + kBlock; float* const stL = colR + kBlock; float* const stR = stL + kBlock;
    float* const cs = stR + kBlock;                              // per-stem coloured blocks follow: n_ * 2 * kBlock
    double* const refL = dscratch_.data(); double* const refR = refL + kBlock;
    for (size_t k = 0; k < m; ++k) { refL[k] = 0; refR[k] = 0; }
    const bool needColour = !s_.reference, needRef = s_.reference || amount_ < 1.0;
    for (int i = 0; i < n_; ++i) {
      const StemSettings& ss = st_[i]; StemReport& rep = report_.stem[i];
      const bool audible = !ss.mute && (!anySolo_ || ss.solo);
      float* const cl = cs + size_t(i) * 2 * kBlock; float* const cr = cl + kBlock;
      const double pan = double(ss.pan < -1.f ? -1.f : (ss.pan > 1.f ? 1.f : ss.pan)), trim = detail::dbToLin(double(ss.trimDb)), pol = ss.polarity ? -1.0 : 1.0;
      double gl, gr; const double ang = (pan + 1.0) * 0.7853981633974483;
      if (ss.monoSource) { gl = std::cos(ang); gr = std::sin(ang); } else { gl = balanceL(pan); gr = balanceR(pan); }
      gl *= trim * pol; gr *= trim * pol;
      for (size_t k = 0; k < m; ++k) {
        double a = pl[i] ? double(pl[i][k]) : 0.0, b = pr[i] ? double(pr[i][k]) : 0.0;
        if (ss.monoSource) b = a;
        if (!(a == a) || std::fabs(a) > 1e9 || !(b == b) || std::fabs(b) > 1e9) { ++rep.nonFinite; if (!(a == a) || std::fabs(a) > 1e9) a = 0.0; if (!(b == b) || std::fabs(b) > 1e9) b = 0.0; }
        const double pk = std::max(std::fabs(a), std::fabs(b)); if (pk > rep.peak) rep.peak = pk; if (pk >= 1.0) ++rep.clips; rep.dc += 0.5 * (a + b); ++rep.frames;
        if (!audible) { a = 0; b = 0; }
        stL[k] = float(a); stR[k] = float(b);
        if (needRef) {
          double ra = a, rb = b; mb_[i][1].process(ra, rb);
          ra *= gl; rb *= gr; refL[k] += ra; refR[k] += rb;
        }
      }
      // pair correlation on the pre-stage mono sums (audible stems only)
      for (size_t k = 0; k < m; ++k) mono_[size_t(i) * kBlock + k] = 0.5 * (double(stL[k]) + double(stR[k]));
      if (needColour) {
        for (size_t k = 0; k < m; ++k) { cl[k] = float(double(stL[k]) * cal_); cr[k] = float(double(stR[k]) * cal_); }
        clip_[i].process(cl, cr, m);
        const double back = 1.0 / cal_;
        for (size_t k = 0; k < m; ++k) {
          double a = double(cl[k]) * back, b = double(cr[k]) * back; mb_[i][0].process(a, b);
          cl[k] = float(a * gl); cr[k] = float(b * gr);
        }
      }
    }
    for (int i = 0; i < n_; ++i) for (size_t k = 0; k < m; ++k) {
      const double x = mono_[size_t(i) * kBlock + k]; cxx_[i] += x * x;
      for (int j = i + 1; j < n_; ++j) cxy_[i][j] += x * mono_[size_t(j) * kBlock + k];
    }
    // coloured path
    if (needColour) {
      const float* cl[kMaxStems]; const float* cr[kMaxStems];
      for (int i = 0; i < n_; ++i) { cl[i] = cs + size_t(i) * 2 * kBlock; cr[i] = cl[i] + kBlock; }
      bus_.process(cl, cr, m, colL, colR);
      for (size_t k = 0; k < m; ++k) { iron_.process(colL[k], colR[k]); tube_.process(colL[k], colR[k]); }
      if (eqOn_) { if (offline_) { eq_.process(colL, colR, m); } else { aeq_.process(colL, colR, m); } }
      if (voiceOn_) voice_.process(colL, colR, m);
      for (size_t k = 0; k < m; ++k) {
        dyn_.process(colL[k], colR[k]); comp_.process(colL[k], colR[k]); tape_.process(colL[k], colR[k]); width_.process(colL[k], colR[k]);
        if (mbm_.active()) { double a = colL[k], b = colR[k]; mbm_.process(a, b); colL[k] = float(a); colR[k] = float(b); }
      }
    }
    // reference / blend / master path
    for (size_t k = 0; k < m; ++k) {
      float l, r;
      if (s_.reference) { l = float(refL[k]); r = float(refR[k]); }
      else if (amount_ < 1.0) { l = float(refL[k] + amount_ * (double(colL[k]) - refL[k])); r = float(refR[k] + amount_ * (double(colR[k]) - refR[k])); }
      else { l = colL[k]; r = colR[k]; }
      if (!s_.reference) {
        gain_ += 0.001 * (gainTarget_ - gain_); if (std::fabs(gainTarget_ - gain_) < 1e-9) gain_ = gainTarget_;
        l = float(double(l) * gain_); r = float(double(r) * gain_);
        if (limOn_) { lim_.process(l, r); lastLimGain_ = lim_.lastGain(); const double red = -20.0 * std::log10(std::max(1e-6, lastLimGain_)); if (red > maxRed_) maxRed_ = red; }
        else { l = float(delayed(l, true)); r = float(delayed(r, false)); }
      } else { l = float(delayed(l, true)); r = float(delayed(r, false)); }
      if (!(l == l)) { l = 0.f; }
      if (!(r == r)) { r = 0.f; }
      outL[k] = l; outR[k] = r;
      const double pk = std::max(std::fabs(double(l)), std::fabs(double(r))); if (pk > report_.masterPeak) report_.masterPeak = pk;
      mLL_ += double(l) * l; mRR_ += double(r) * r; mLR_ += double(l) * r; ++report_.frames;
    }
  }
  // fixed delay line of lat_ frames shared by the reference and no-limiter paths so every path has identical latency (interleaved L,R slots)
  float delayed(float x, bool isLeft) {
    if (lat_ <= 0) return x;
    const size_t idx = size_t(dpos_) * 2 + (isLeft ? 0 : 1); const float o = dl_[idx]; dl_[idx] = x;
    if (!isLeft) dpos_ = (dpos_ + 1) % lat_;
    return o;
  }
  double sr_ = 48000.0; int n_ = 2, os_ = 1, lat_ = 0, dpos_ = 0; bool offline_ = false, anySolo_ = false, eqOn_ = false, voiceOn_ = false, limOn_ = true;
  double cal_ = 1.0, amount_ = 1.0, gain_ = 1.0, gainTarget_ = 1.0, lastLimGain_ = 1.0, maxRed_ = 0.0, limDb_ = -1.0;
  double cxx_[kMaxStems] = {}, cxy_[kMaxStems][kMaxStems] = {}, mLL_ = 0, mRR_ = 0, mLR_ = 0;
  double mono_[kMaxStems * kBlock] = {};
  Settings s_; StemSettings st_[kMaxStems]; stage::ClipStage clip_[kMaxStems]; MonoBelow mb_[kMaxStems][2];
  bus::SummingBus bus_; chr::Iron iron_; chr::Tube tube_; eq::PassiveEq eq_; eq::AsyncEq aeq_; voice::Voicing voice_; Dyn3 dyn_; chr::Comp comp_; chr::Tape tape_; MidWidth width_; MonoBelow mbm_;
  AdaptiveLimiter lim_; std::vector<float> scratch_, dl_; std::vector<double> dscratch_; Report report_;
};

}  // namespace chain
}  // namespace zerog
