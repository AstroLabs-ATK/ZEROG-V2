// ZERO-G SUMMER offline renderer: streams the stems through the chain, measures loudness, applies the exact gain to the target before the
// limiter, writes one WAV (and optionally a null file), and produces a text report. Platform-free: the app supplies Source and Sink on files,
// the tests supply them in memory. One step() call does a bounded amount of work so the UI can draw progress and honour cancel.
//
// Passes (each streams every stem from the start; Source::rewind() is used between passes):
//   MeasureRef   (only when a null file or compareGainDb is wanted) Reference chain -> integrated LUFS of the plain sum
//   MeasureProc  the processed chain with the limiter off and gain 0 -> integrated LUFS before the limiter
//   Write        gain = target - measured (0 for silence), limiter on; writes the WAV; measures final LUFS, sample peak and true peak (8x)
//   WriteNull    (only with a null sink) Reference minus the processed output, loudness matched; always 32-bit float
// Loudness is BS.1770-style (loudness.h). If the limiter holds the result below the target the report says so; a third measuring pass is not done.
// Tests: tests/test_summer_render.cpp.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>
#include "dither.h"
#include "dsp.h"
#include "loudness.h"
#include "resample.h"
#include "summerchain.h"
#include "wavwrite.h"

namespace zerog {
namespace render {

class Source {
 public:
  virtual ~Source() {}
  virtual size_t read(float* interleaved, size_t frames) = 0;   // returns frames delivered (may be fewer than asked); 0 = end
  virtual bool rewind() = 0;
  virtual uint32_t rate() const = 0;
  virtual int channels() const = 0;                             // 1 or 2
  virtual uint64_t frames() const = 0;                          // total frames in the file
  virtual std::string name() const { return std::string(); }
};
class Sink {
 public:
  virtual ~Sink() {}
  virtual bool write(const uint8_t* data, size_t n) = 0;
  virtual bool commit() = 0;
  virtual void abort() = 0;
};

// In-memory helpers (tests, and anything that wants a quick source).
class MemorySource : public Source {
 public:
  MemorySource(std::vector<float> interleaved, uint32_t rate, int ch, size_t maxChunk = 0, std::string name = std::string()) : d_(std::move(interleaved)), rate_(rate), ch_(ch < 1 ? 1 : (ch > 2 ? 2 : ch)), chunk_(maxChunk), name_(std::move(name)) {}
  size_t read(float* out, size_t frames) override {
    const size_t total = d_.size() / size_t(ch_), left = total - pos_; size_t n = frames < left ? frames : left; if (chunk_ && n > chunk_) n = chunk_;
    std::memcpy(out, d_.data() + pos_ * size_t(ch_), n * size_t(ch_) * sizeof(float)); pos_ += n; return n;
  }
  bool rewind() override { pos_ = 0; return true; }
  uint32_t rate() const override { return rate_; }
  int channels() const override { return ch_; }
  uint64_t frames() const override { return d_.size() / size_t(ch_); }
  std::string name() const override { return name_; }
 private:
  std::vector<float> d_; uint32_t rate_; int ch_; size_t chunk_; std::string name_; size_t pos_ = 0;
};
class MemorySink : public Sink {
 public:
  bool write(const uint8_t* p, size_t n) override { if (failAfter >= 0 && writes++ >= failAfter) return false; data.insert(data.end(), p, p + n); return true; }
  bool commit() override { committed = !aborted; return committed; }
  void abort() override { aborted = true; committed = false; data.clear(); }
  std::vector<uint8_t> data; bool committed = false, aborted = false; int failAfter = -1; int writes = 0;
};

inline uint32_t chooseProjectRate(const std::vector<uint32_t>& rates) { uint32_t r = 48000; for (uint32_t x : rates) if (x > r) r = x; return r > 192000 ? 192000 : r; }

// ---------------------------------------------------------------- one stem as a stream at the project rate, with its delay applied
class StemReader {
 public:
  bool init(Source* s, uint32_t projectRate, int delay, size_t blockMax) {
    src_ = s; proj_ = projectRate; delay_ = delay; if (!s || s->rate() == 0 || projectRate == 0) return false;
    rs_.init(s->rate(), projectRate); const uint64_t n = s->frames();
    want_ = rs_.passthrough() ? size_t(n) : size_t(double(n) * double(projectRate) / double(s->rate()) + 0.5);
    inBuf_.assign(4096 * 2, 0.f); tmp_.assign(4096 * 2, 0.f);
    skipInit_ = rs_.passthrough() ? 0 : size_t(double(rs_.taps() / 2) * double(projectRate) / double(s->rate()) + 0.5);
    out_.assign((size_t(double(4096) * double(projectRate) / double(s->rate())) + 2 * size_t(rs_.taps()) + blockMax + 64) * 2, 0.f);
    return rewind();
  }
  bool rewind() {
    if (!src_ || !src_->rewind()) return false;
    rs_.reset(); fifo_.clear(); head_ = 0; skip_ = skipInit_; emitted_ = 0; exhausted_ = false; flushed_ = false;
    zero_ = delay_ > 0 ? size_t(delay_) : 0; drop_ = delay_ < 0 ? size_t(-delay_) : 0; return true;
  }
  size_t length() const { const int64_t e = int64_t(want_) + int64_t(delay_); return e > 0 ? size_t(e) : 0; }
  void read(float* l, float* r, size_t n) {
    size_t k = 0;
    while (k < n && zero_ > 0) { l[k] = 0.f; r[k] = 0.f; ++k; --zero_; }
    while (k < n) {
      if (avail() == 0) { if (!refill()) break; continue; }
      if (drop_ > 0) { const size_t d = std::min(drop_, avail()); head_ += d; drop_ -= d; continue; }
      l[k] = fifo_[2 * head_]; r[k] = fifo_[2 * head_ + 1]; ++head_; ++k;
    }
    for (; k < n; ++k) { l[k] = 0.f; r[k] = 0.f; }
    if (head_ > 65536) { fifo_.erase(fifo_.begin(), fifo_.begin() + long(head_ * 2)); head_ = 0; }
  }
 private:
  size_t avail() const { return fifo_.size() / 2 - head_; }
  void push(const float* st, size_t frames) {
    for (size_t i = 0; i < frames; ++i) {
      if (skip_ > 0) { --skip_; continue; }
      if (emitted_ >= want_) return;
      fifo_.push_back(st[2 * i]); fifo_.push_back(st[2 * i + 1]); ++emitted_;
    }
  }
  bool refill() {
    if (flushed_) return false;
    if (!exhausted_) {
      const size_t got = src_->read(tmp_.data(), 4096);   // native layout: channels() interleaved
      if (got == 0) exhausted_ = true;
      else {
        const int ch = src_->channels();
        for (size_t i = 0; i < got; ++i) { inBuf_[2 * i] = tmp_[i * size_t(ch)]; inBuf_[2 * i + 1] = tmp_[i * size_t(ch) + size_t(ch - 1)]; }
        const size_t m = rs_.process(inBuf_.data(), got, out_.data(), out_.size() / 2); push(out_.data(), m); return true;
      }
    }
    const size_t m = rs_.flush(out_.data(), out_.size() / 2); push(out_.data(), m); flushed_ = true;
    // short files: anything still missing up to `want_` is silence (zeros are produced by read())
    return avail() > 0;
  }
  Source* src_ = nullptr; uint32_t proj_ = 48000; int delay_ = 0; resample::Polyphase rs_; size_t want_ = 0, skipInit_ = 0, skip_ = 0, emitted_ = 0, zero_ = 0, drop_ = 0, head_ = 0;
  bool exhausted_ = false, flushed_ = false; std::vector<float> inBuf_, tmp_, out_, fifo_;
};

// ---------------------------------------------------------------- settings text (save / recall)
namespace detail {
template <class F> inline void visitSettings(chain::Settings& s, F& f) {
  f.b("reference", s.reference); f.d("calLevelDbfs", s.calLevelDbfs); f.f("amount", s.amount);
  f.e("busMode", s.busMode, 2); f.i("bus.sourceZ", s.busParams.sourceZ); f.i("bus.sumR", s.busParams.sumR); f.i("bus.load", s.busParams.load); f.i("bus.tolerance", s.busParams.tolerance); f.i("bus.couple", s.busParams.couple);
  f.u("bus.seed", s.busParams.seed);
  for (int i = 0; i < bus::kMaxStems; ++i) { char k[24]; std::snprintf(k, sizeof k, "bus.extraZ%d", i); f.f(k, s.busParams.extraZ[i]); }
  f.b("iron", s.iron); f.i("ironCorner", s.ironCorner); f.f("ironAmount", s.ironAmount);
  f.b("tube", s.tube); f.i("tubeColor", s.tubeColor); f.f("tubeAmount", s.tubeAmount);
  f.b("eqOn", s.eqOn); f.b("eq.midSide", s.eq.midSide); f.e("eq.makeup", s.eq.makeup, 1);
  eq::Set* sets[2] = {&s.eq.a, &s.eq.b}; const char* pre[2] = {"eq.a.", "eq.b."};
  for (int k = 0; k < 2; ++k) {
    eq::Set& e = *sets[k]; char n[40];
#define ZG_EQ(field) std::snprintf(n, sizeof n, "%s" #field, pre[k]); f.i(n, e.field);
    ZG_EQ(lowBoost) ZG_EQ(lowAtten) ZG_EQ(lowCorner) ZG_EQ(aFreq) ZG_EQ(aBw) ZG_EQ(aBoost) ZG_EQ(aCut) ZG_EQ(bFreq) ZG_EQ(bBw) ZG_EQ(bBoost) ZG_EQ(bCut)
    ZG_EQ(hiBoost) ZG_EQ(hiBoostCorner) ZG_EQ(hiAtten) ZG_EQ(hiAttenCorner) ZG_EQ(hpf) ZG_EQ(lpf)
#undef ZG_EQ
  }
  f.b("voicingOn", s.voicingOn); f.f("voicing.amount", s.voicing.amount); f.f("voicing.lowDb", s.voicing.lowDb); f.f("voicing.midDb", s.voicing.midDb); f.f("voicing.highDb", s.voicing.highDb); f.b("voicing.onMid", s.voicing.onMid); f.b("voicing.onSide", s.voicing.onSide);
  f.b("dynOn", s.dynOn); f.f("dynAmount", s.dynAmount); f.b("compOn", s.compOn); f.i("compCharacter", s.compCharacter); f.f("compAmount", s.compAmount);
  f.b("tapeOn", s.tapeOn); f.i("tapeSpeed", s.tapeSpeed); f.f("tapeAmount", s.tapeAmount);
  f.b("widthOn", s.widthOn); f.f("width", s.width); f.f("widthLoHz", s.widthLoHz); f.f("widthHiHz", s.widthHiHz); f.f("masterMonoBelowHz", s.masterMonoBelowHz);
  f.b("limiterOn", s.limiterOn); f.f("ceilingDb", s.ceilingDb); f.b("truePeak", s.truePeak); f.d("targetLufs", s.targetLufs); f.b("dither", s.dither); f.e("format", s.format, 2);
}
template <class F> inline void visitStem(int idx, chain::StemSettings& s, F& f) {
  char n[40];
#define ZG_ST_I(field) std::snprintf(n, sizeof n, "stem%d." #field, idx); f.i(n, s.field);
#define ZG_ST_F(field) std::snprintf(n, sizeof n, "stem%d." #field, idx); f.f(n, s.field);
#define ZG_ST_B(field) std::snprintf(n, sizeof n, "stem%d." #field, idx); f.b(n, s.field);
  std::snprintf(n, sizeof n, "stem%d.flavour", idx); f.e(n, s.flavour, 2); std::snprintf(n, sizeof n, "stem%d.depth", idx); f.e(n, s.depth, 2);
  ZG_ST_F(clipGainDb) ZG_ST_F(trimDb) ZG_ST_F(pan) ZG_ST_B(polarity) ZG_ST_B(mute) ZG_ST_B(solo) ZG_ST_B(monoSource) ZG_ST_F(monoBelowHz) ZG_ST_I(delaySamples)
#undef ZG_ST_I
#undef ZG_ST_F
#undef ZG_ST_B
}
struct Writer {
  std::string out;
  void line(const char* k, const char* v) { out += k; out += '='; out += v; out += '\n'; }
  void b(const char* k, bool& v) { line(k, v ? "1" : "0"); }
  void i(const char* k, int& v) { char t[32]; std::snprintf(t, sizeof t, "%d", v); line(k, t); }
  void u(const char* k, uint32_t& v) { char t[32]; std::snprintf(t, sizeof t, "%u", unsigned(v)); line(k, t); }
  void f(const char* k, float& v) { char t[40]; std::snprintf(t, sizeof t, "%.9g", double(v)); line(k, t); }
  void d(const char* k, double& v) { char t[40]; std::snprintf(t, sizeof t, "%.17g", v); line(k, t); }
  template <class E> void e(const char* k, E& v, int) { int t = int(v); i(k, t); }
};
struct Reader {
  const std::string* key = nullptr; const std::string* val = nullptr; bool matched = false, bad = false;
  bool num(const char* k, double& x) const { if (*key != k) return false; char* end = nullptr; x = std::strtod(val->c_str(), &end); return end && *end == 0 && !val->empty(); }
  void b(const char* k, bool& v) { double x; if (*key == k) { matched = true; if (num(k, x) && (x == 0 || x == 1)) v = x != 0; else bad = true; } }
  void i(const char* k, int& v) { double x; if (*key == k) { matched = true; if (num(k, x) && std::isfinite(x) && std::fabs(x) < 1e9 && x == std::floor(x)) v = int(x); else bad = true; } }
  void u(const char* k, uint32_t& v) { double x; if (*key == k) { matched = true; if (num(k, x) && x >= 0 && x < 4294967296.0 && x == std::floor(x)) v = uint32_t(x); else bad = true; } }
  void f(const char* k, float& v) { double x; if (*key == k) { matched = true; if (num(k, x) && std::isfinite(x) && std::fabs(x) < 1e9) v = float(x); else bad = true; } }
  void d(const char* k, double& v) { double x; if (*key == k) { matched = true; if (num(k, x) && std::isfinite(x) && std::fabs(x) < 1e9) v = x; else bad = true; } }
  template <class E> void e(const char* k, E& v, int maxv) { double x; if (*key == k) { matched = true; if (num(k, x) && x >= 0 && x <= maxv && x == std::floor(x)) v = E(int(x)); else bad = true; } }
};
}  // namespace detail

inline std::string saveSettings(const chain::Settings& s, const std::vector<chain::StemSettings>& stems) {
  detail::Writer w; w.out = "zerog-summer-settings 1\n"; chain::Settings c = s; detail::visitSettings(c, w);
  char n[24]; std::snprintf(n, sizeof n, "%d", int(stems.size())); w.line("stems", n);
  for (size_t i = 0; i < stems.size(); ++i) { chain::StemSettings t = stems[i]; detail::visitStem(int(i), t, w); }
  return w.out;
}
// Leaves `s` and `stems` untouched and returns false if the text is not a valid settings file. Unknown keys are ignored (newer files stay readable).
inline bool loadSettings(const std::string& text, chain::Settings& s, std::vector<chain::StemSettings>& stems) {
  size_t pos = text.find('\n'); if (pos == std::string::npos || text.compare(0, pos, "zerog-summer-settings 1") != 0) return false;
  chain::Settings c = s; std::vector<chain::StemSettings> st = stems; int count = -1;
  while (pos != std::string::npos && pos + 1 < text.size()) {
    const size_t a = pos + 1; size_t e = text.find('\n', a); if (e == std::string::npos) e = text.size();
    const std::string line = text.substr(a, e - a); pos = e < text.size() ? e : std::string::npos;
    const size_t eq = line.find('='); if (eq == std::string::npos) continue;
    const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
    detail::Reader r; r.key = &k; r.val = &v;
    if (k == "stems") { double x; char* end = nullptr; x = std::strtod(v.c_str(), &end); if (!end || *end || !(x >= 0 && x <= chain::kMaxStems)) return false; count = int(x); st.resize(size_t(count)); continue; }
    detail::visitSettings(c, r); if (r.bad) return false;
    if (!r.matched && k.compare(0, 4, "stem") == 0 && k.size() > 5) { const int idx = std::atoi(k.c_str() + 4); if (idx >= 0 && idx < chain::kMaxStems) { if (size_t(idx) >= st.size()) st.resize(size_t(idx) + 1); detail::visitStem(idx, st[size_t(idx)], r); if (r.bad) return false; } }
  }
  if (count < 0) return false;
  s = c; stems = st; return true;
}

// ---------------------------------------------------------------- the renderer
struct Options {
  uint32_t projectRate = 48000; int oversample = 4;
  bool applyTarget = true;                 // two-pass loudness gain to Settings::targetLufs
  bool measureReference = false;           // measure the Reference sum even without a null file (for compareGainDb)
  std::string title;                       // used in the report
};
enum class State { Idle, Running, Done, Failed, Cancelled };

class Renderer {
 public:
  static constexpr size_t kStepFrames = 8192;
  ~Renderer() {}
  bool begin(const std::vector<Source*>& stems, std::vector<chain::StemSettings> ss, const chain::Settings& s, Sink* out, Sink* nullOut, const Options& o) {
    state_ = State::Idle; error_.clear(); report_.clear();
    if (stems.empty() || stems.size() > size_t(chain::kMaxStems) || !out) return fail("need 1..8 stems and an output");
    for (Source* p : stems) if (!p || p->rate() == 0 || p->channels() < 1 || p->channels() > 2) return fail("a stem is not usable");
    opt_ = o; cs_ = s; out_ = out; null_ = nullOut; src_ = stems; ss_ = ss; ss_.resize(stems.size());
    proj_ = o.projectRate >= 8000 ? o.projectRate : 48000; n_ = int(stems.size()); len_ = 0; readers_.assign(stems.size(), StemReader());
    for (size_t i = 0; i < stems.size(); ++i) {
      ss_[i].monoSource = stems[i]->channels() == 1;
      if (ss_[i].delaySamples > chain::kMaxDelay) { ss_[i].delaySamples = chain::kMaxDelay; }
      if (ss_[i].delaySamples < -chain::kMaxDelay) { ss_[i].delaySamples = -chain::kMaxDelay; }
      if (!readers_[i].init(stems[i], proj_, ss_[i].delaySamples, kStepFrames)) return fail("could not start reading a stem");
      len_ = std::max(len_, readers_[i].length());
    }
    if (len_ == 0) return fail("the stems contain no audio");
    chain_.prepare(double(proj_), n_, true, o.oversample); ref_.prepare(double(proj_), n_, true, o.oversample); lat_ = chain_.latency();
    for (int i = 0; i < n_; ++i) { chain_.setStem(i, ss_[size_t(i)]); ref_.setStem(i, ss_[size_t(i)]); }
    bl_.assign(size_t(n_) * kStepFrames, 0.f); br_ = bl_; oL_.assign(kStepFrames, 0.f); oR_ = oL_; rL_ = oL_; rR_ = oL_; inter_.assign(kStepFrames * 2, 0.f); bytes_.assign(kStepFrames * 2 * 4, 0);
    phases_.clear(); const bool needRef = null_ || o.measureReference;
    if (needRef) phases_.push_back(Phase::MeasureRef);
    if (o.applyTarget && !cs_.reference) phases_.push_back(Phase::MeasureProc);
    phases_.push_back(Phase::Write); if (null_) phases_.push_back(Phase::WriteNull);
    phaseIdx_ = 0; refLufs_ = procLufs_ = finalLufs_ = -INFINITY; gainDb_ = 0.0; gainClamped_ = false; tp_ = 0; sp_ = 0; clippedOut_ = 0;
    state_ = State::Running; startPhase(); return state_ == State::Running;
  }
  // One bounded chunk of work. Returns true while more work remains; false when Done, Failed or Cancelled.
  bool step() {
    if (state_ != State::Running) return false;
    const size_t m = std::min(kStepFrames, total_ - pos_);
    for (int i = 0; i < n_; ++i) readers_[size_t(i)].read(bl_.data() + size_t(i) * kStepFrames, br_.data() + size_t(i) * kStepFrames, m);
    const float* pl[chain::kMaxStems]; const float* pr[chain::kMaxStems];
    for (int i = 0; i < n_; ++i) { pl[i] = bl_.data() + size_t(i) * kStepFrames; pr[i] = br_.data() + size_t(i) * kStepFrames; }
    const Phase ph = phases_[phaseIdx_];
    const bool useRef = ph == Phase::MeasureRef || ph == Phase::WriteNull, useProc = ph != Phase::MeasureRef;
    if (useRef) ref_.process(pl, pr, m, rL_.data(), rR_.data());
    if (useProc) chain_.process(pl, pr, m, oL_.data(), oR_.data());
    // frames before `lat_` are the chain's start-up delay and are discarded
    const size_t first = pos_ >= size_t(lat_) ? 0 : size_t(lat_) - pos_;
    if (first < m) {
      const size_t k = m - first; const float* aL = (ph == Phase::MeasureRef ? rL_ : oL_).data() + first; const float* aR = (ph == Phase::MeasureRef ? rR_ : oR_).data() + first;
      if (ph == Phase::MeasureRef || ph == Phase::MeasureProc) meter_.feed(aL, aR, k);
      else if (ph == Phase::Write) { if (!writeBlock(aL, aR, k)) return false; }
      else if (!writeNull(aL, aR, rL_.data() + first, rR_.data() + first, k)) return false;
    }
    pos_ += m;
    if (pos_ >= total_) { if (!endPhase()) return false; }
    return state_ == State::Running;
  }
  float progress() const { if (state_ == State::Done) return 1.f; if (phases_.empty()) return 0.f; return (float(phaseIdx_) + float(pos_) / float(std::max<size_t>(1, total_))) / float(phases_.size()); }
  void cancel() { if (state_ == State::Running || state_ == State::Idle) { abortSinks(); state_ = State::Cancelled; error_ = "cancelled"; } }
  State state() const { return state_; }
  bool done() const { return state_ == State::Done; }
  const std::string& error() const { return error_; }
  const std::string& report() const { return report_; }
  size_t frames() const { return len_; }
  uint32_t projectRate() const { return proj_; }
  double gainAppliedDb() const { return gainDb_; }
  double finalLufs() const { return finalLufs_; }
  double referenceLufs() const { return refLufs_; }
  double truePeakDb() const { return tp_ > 0 ? 20.0 * std::log10(double(tp_)) : -INFINITY; }
  // Gain to apply to the processed result so its integrated loudness equals the Reference sum's (A/B at equal loudness). 0 when either is unknown.
  double compareGainDb() const { return (std::isfinite(refLufs_) && std::isfinite(finalLufs_)) ? refLufs_ - finalLufs_ : 0.0; }
  bool compareAvailable() const { return std::isfinite(refLufs_) && std::isfinite(finalLufs_); }

 private:
  enum class Phase { MeasureRef, MeasureProc, Write, WriteNull };
  bool fail(const char* msg) { error_ = msg; state_ = State::Failed; abortSinks(); return false; }
  void abortSinks() { if (out_) out_->abort(); if (null_) null_->abort(); }
  void startPhase() {
    for (auto& r : readers_) r.rewind();
    pos_ = 0; written_ = 0; total_ = len_ + size_t(lat_); meter_.prepare(double(proj_)); const Phase ph = phases_[phaseIdx_];
    chain::Settings c = cs_; c.reference = ph == Phase::MeasureRef ? true : cs_.reference;
    if (ph == Phase::MeasureProc) c.limiterOn = false;
    ref_.reset(); chain_.reset();
    chain::Settings rs = cs_; rs.reference = true; ref_.set(rs); chain_.set(c);
    chain_.setGainDb(ph == Phase::MeasureProc || cs_.reference ? 0.0 : (ph == Phase::MeasureRef ? 0.0 : gainDb_), true);
    if (ph == Phase::Write || ph == Phase::WriteNull) {
      dith_ = dither::Tpdf(1u); tpL_ = TruePeakT<8>(); tpR_ = TruePeakT<8>();
      if (ph == Phase::Write) { const auto h = wav::makeHeader(fmt(), proj_, 2, len_); if (h.empty() || !out_->write(h.data(), h.size())) { fail("could not write the output header"); return; } }
      else { const auto h = wav::makeHeader(wav::Fmt::Float32, proj_, 2, len_); if (h.empty() || !null_->write(h.data(), h.size())) { fail("could not write the null file header"); return; } nullGain_ = std::pow(10.0, compareGainDb() / 20.0); }
    }
  }
  wav::Fmt fmt() const { return cs_.format == chain::OutFmt::Pcm24 ? wav::Fmt::Pcm24 : (cs_.format == chain::OutFmt::Float32 ? wav::Fmt::Float32 : wav::Fmt::Pcm16); }
  bool writeBlock(const float* l, const float* r, size_t k) {
    // never write more than the project length (the chain flush tail past len_ is not part of the file)
    const size_t room = len_ - written_; if (k > room) k = room; if (k == 0) return true;
    for (size_t i = 0; i < k; ++i) {
      inter_[2 * i] = l[i]; inter_[2 * i + 1] = r[i];
      sp_ = std::max(sp_, std::max(std::fabs(l[i]), std::fabs(r[i]))); if (std::fabs(l[i]) >= 1.f || std::fabs(r[i]) >= 1.f) ++clippedOut_;
      tp_ = std::max(tp_, std::max(tpL_.process(l[i]), tpR_.process(r[i])));
    }
    meter_.feed(l, r, k);
    const size_t nb = wav::encode(fmt(), inter_.data(), k, 2, bytes_.data(), bytes_.size(), cs_.dither && fmt() == wav::Fmt::Pcm16 ? &dith_ : nullptr);
    // digital silence stays silent: frames that are (almost) exactly zero get no dither noise
    if (cs_.dither && fmt() != wav::Fmt::Float32) { const size_t bps = wav::bytesPerSample(fmt()) * 2; for (size_t i = 0; i < k; ++i) if (std::fabs(l[i]) < 1e-9f && std::fabs(r[i]) < 1e-9f) std::memset(bytes_.data() + i * bps, 0, bps); }
    if (nb == 0 || !out_->write(bytes_.data(), nb)) { fail("the output could not be written (disk full?)"); return false; }
    written_ += k; return true;
  }
  bool writeNull(const float* pl, const float* pr, const float* rl, const float* rr, size_t k) {
    const size_t room = len_ - written_; if (k > room) k = room; if (k == 0) return true;
    for (size_t i = 0; i < k; ++i) { inter_[2 * i] = float(double(rl[i]) - double(pl[i]) * nullGain_); inter_[2 * i + 1] = float(double(rr[i]) - double(pr[i]) * nullGain_); }
    const size_t nb = wav::encode(wav::Fmt::Float32, inter_.data(), k, 2, bytes_.data(), bytes_.size(), nullptr);
    if (nb == 0 || !null_->write(bytes_.data(), nb)) { fail("the null file could not be written"); return false; }
    written_ += k; return true;
  }
  bool endPhase() {
    meter_.flush(); const Phase ph = phases_[phaseIdx_];
    if (ph == Phase::MeasureRef) refLufs_ = meter_.integrated();
    else if (ph == Phase::MeasureProc) {
      procLufs_ = meter_.integrated(); double g = std::isfinite(procLufs_) ? cs_.targetLufs - procLufs_ : 0.0;
      if (g > 30.0) { g = 30.0; gainClamped_ = true; } if (g < -60.0) { g = -60.0; gainClamped_ = true; } gainDb_ = g; rep_ = chain_.finishReport();
    } else if (ph == Phase::Write) {
      finalLufs_ = meter_.integrated(); lra_ = meter_.range(); repW_ = chain_.finishReport();
    }
    written_ = 0;
    if (++phaseIdx_ < phases_.size()) { startPhase(); return state_ == State::Running; }
    buildReport();
    if (!out_->commit()) { fail("the output could not be finalised"); return false; }
    if (null_ && !null_->commit()) { null_->abort(); fail("the null file could not be finalised"); return false; }
    state_ = State::Done; return true;
  }
  static const char* onoff(bool b) { return b ? "on" : "off"; }
  void buildReport() {
    char b[512]; std::string r; auto add = [&](const char* fmtstr, auto... a) { std::snprintf(b, sizeof b, fmtstr, a...); r += b; };
    const chain::Settings& c = cs_;
    add("ZERO-G SUMMER render report%s%s\n", opt_.title.empty() ? "" : ": ", opt_.title.c_str());
    add("Project: %u Hz, %zu frames (%.2f s), %d stems, output %s%s\n", unsigned(proj_), len_, double(len_) / double(proj_), n_, c.format == chain::OutFmt::Pcm16 ? "16-bit" : (c.format == chain::OutFmt::Pcm24 ? "24-bit" : "32-bit float"), c.format == chain::OutFmt::Pcm16 ? (c.dither ? " with TPDF dither" : " without dither") : "");
    add("Mode: %s; Amount %.2f; calibration level %.1f dBFS\n", c.reference ? "REFERENCE (plain sum, no colour, no limiter, no loudness target)" : "processed", double(c.amount), c.calLevelDbfs);
    const chain::Report& cr = repW_;
    const char* fl[3] = {"Op-amp", "Transformer", "Tube"}; const char* dp[3] = {"Subtle", "Medium", "Strong"};
    for (int i = 0; i < n_; ++i) {
      const chain::StemSettings& s = ss_[size_t(i)]; const std::string nm = src_[size_t(i)]->name().empty() ? "stem " + std::to_string(i + 1) : src_[size_t(i)]->name();
      const chain::StemReport& sr = cr.stem[i];
      add("Stem %d %s (%u Hz, %s): clip stage %s/%s %+.1f dB, trim %+.1f dB, pan %+.2f, mono-below %.0f Hz, delay %d, %s%s%s%s | peak %.1f dBFS, clipped frames %llu, non-finite %llu, DC %.5f\n",
          i + 1, nm.c_str(), unsigned(src_[size_t(i)]->rate()), src_[size_t(i)]->channels() == 1 ? "mono" : "stereo", fl[int(s.flavour)], dp[int(s.depth)], double(s.clipGainDb), double(s.trimDb), double(s.pan), double(s.monoBelowHz), s.delaySamples,
          s.polarity ? "polarity flipped " : "", s.mute ? "MUTED " : "", s.solo ? "SOLO " : "", "", sr.peak > 0 ? 20.0 * std::log10(sr.peak) : -INFINITY, (unsigned long long)sr.clips, (unsigned long long)sr.nonFinite, sr.frames ? sr.dc / double(sr.frames) : 0.0);
    }
    const char* bm[3] = {"Digital (ideal sum)", "Passive voltage sum", "Virtual-earth sum"};
    add("Summing model: %s (source Z index %d, sum R index %d, load index %d, tolerance index %d, seed %u)\n", bm[int(c.busMode)], c.busParams.sourceZ, c.busParams.sumR, c.busParams.load, c.busParams.tolerance, unsigned(c.busParams.seed));
    add("Console feel: iron %s (corner %d, amount %.2f), tube %s (colour %d, amount %.2f)\n", onoff(c.iron), c.ironCorner, double(c.ironAmount), onoff(c.tube), c.tubeColor, double(c.tubeAmount));
    add("Passive EQ: %s (%s, make-up %s); voicing curve: %s (amount %.2f, low %+.1f, mid %+.1f, high %+.1f dB)\n", onoff(c.eqOn), c.eq.midSide ? "mid/side" : "left/right", c.eq.makeup == eq::Makeup::Tube ? "tube" : "clean", onoff(c.voicingOn), double(c.voicing.amount), double(c.voicing.lowDb), double(c.voicing.midDb), double(c.voicing.highDb));
    add("3-band dynamics: %s (amount %.2f); bus compressor: %s (character %d, amount %.2f); tape: %s (speed %d, amount %.2f)\n", onoff(c.dynOn), double(c.dynAmount), onoff(c.compOn), c.compCharacter, double(c.compAmount), onoff(c.tapeOn), c.tapeSpeed, double(c.tapeAmount));
    add("Width: %s (%.2f between %.0f and %.0f Hz); master mono-below %.0f Hz\n", onoff(c.widthOn), double(c.width), double(c.widthLoHz), double(c.widthHiHz), double(c.masterMonoBelowHz));
    add("Limiter: %s, ceiling %.1f dBFS, true-peak (4x detector); largest reduction %.1f dB\n", onoff(c.limiterOn && !c.reference), double(c.ceilingDb), cr.maxReductionDb);
    if (std::isfinite(procLufs_)) add("Loudness before the limiter: %.2f LUFS; target %.1f LUFS; gain applied %+.2f dB%s\n", procLufs_, c.targetLufs, gainDb_, gainClamped_ ? " (clamped)" : "");
    else if (opt_.applyTarget && !c.reference) r += "Loudness: the project is silent (below the -70 LUFS gate); no gain was applied\n";
    else r += "Loudness target not applied\n";
    if (std::isfinite(finalLufs_)) add("Final: integrated %.2f LUFS, loudness range %.1f LU (approximate), sample peak %.2f dBFS, true peak %.2f dBTP (8x), output frames at or above full scale %llu\n", finalLufs_, lra_, sp_ > 0 ? 20.0 * std::log10(double(sp_)) : -INFINITY, truePeakDb(), (unsigned long long)clippedOut_);
    else add("Final: silence (integrated loudness is undefined), sample peak %.2f dBFS\n", sp_ > 0 ? 20.0 * std::log10(double(sp_)) : -INFINITY);
    if (opt_.applyTarget && !c.reference && std::isfinite(finalLufs_) && finalLufs_ < c.targetLufs - 0.5) add("NOTE: the ceiling/limiter held the result %.2f LU below the %.1f LUFS target.\n", c.targetLufs - finalLufs_, c.targetLufs);
    if (std::isfinite(refLufs_)) add("Reference sum: %.2f LUFS; matching gain for equal-loudness A/B: %+.2f dB\n", refLufs_, compareGainDb());
    add("Master: L/R correlation %.2f", cr.masterCorrelation); if (cr.pairA >= 0 && cr.minPairCorr < -0.8) add("; WARNING stems %d and %d look polarity-opposed (correlation %.2f)", cr.pairA + 1, cr.pairB + 1, cr.minPairCorr); r += "\n";
    r += "Not measured by this report: how any of it sounds. All component values are adjustable models, not measurements of any hardware.\n";
    report_ = r;
  }
  Options opt_; chain::Settings cs_; Sink* out_ = nullptr; Sink* null_ = nullptr; std::vector<Source*> src_; std::vector<chain::StemSettings> ss_; std::vector<StemReader> readers_;
  uint32_t proj_ = 48000; int n_ = 0, lat_ = 0; size_t len_ = 0, pos_ = 0, total_ = 0, written_ = 0, phaseIdx_ = 0; std::vector<Phase> phases_; State state_ = State::Idle; std::string error_, report_;
  chain::Chain chain_, ref_; loud::Meter meter_; std::vector<float> bl_, br_, oL_, oR_, rL_, rR_, inter_; std::vector<uint8_t> bytes_;
  dither::Tpdf dith_; TruePeakT<8> tpL_, tpR_; double refLufs_ = -INFINITY, procLufs_ = -INFINITY, finalLufs_ = -INFINITY, gainDb_ = 0, nullGain_ = 1.0, lra_ = 0; bool gainClamped_ = false;
  float tp_ = 0, sp_ = 0; uint64_t clippedOut_ = 0; chain::Report rep_, repW_;
};

}  // namespace render
}  // namespace zerog
