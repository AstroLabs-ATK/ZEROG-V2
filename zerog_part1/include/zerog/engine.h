#pragma once
// ZERO-G engine skeleton (milestone M1). Platform-free: no clock, no file, no thread calls in here. The caller times each block and
// reports it with endBlock(); the Vita app (vita/m1_audio) and the PC tests both drive it that way.
//
// Chain per sample: test voice -> texture rack -> character rack -> master gain -> lookahead limiter.
// Parts: SpscQueue (control thread -> audio thread), CostBank (what each module costs, in % of one core at 444 MHz),
// Governor (sheds modules when blocks take too long, restores them when there is room), Engine (ties them together).
//
// Rules the audio thread keeps: no allocation, no locks, no I/O, no logging. Everything is sized in prepare().
#include <atomic>
#include <cstdint>
#include <cstring>
#include "common.h"
#include "dsp.h"
#include "texture.h"
#include "charrack.h"

namespace zerog {
namespace eng {

// ------------------------------------------------------------------------------------------------ parameter queue
enum Param : uint16_t {
  P_VOICE_MODE = 1,   // value: VoiceMode
  P_VOICE_LEVEL,      // value 0..1
  P_TEX_ON,           // aux = tex::Rack slot, value 0/1 (what the player wants; the governor may still hold it off)
  P_TEX_AMOUNT,       // aux = slot, value 0..1
  P_CHR_ON,           // aux = chr::CharRack slot
  P_CHR_AMOUNT,
  P_TUBE_COLOR,       // value 0..4
  P_TUBE_MODE,        // value: TubeMode
  P_TUBE_RISK,        // value: risk0 (aux 0), risk1 (aux 1), harmonic weight (aux 2) of the dynamic crossover
  P_GOV_ON,           // value 0/1
  P_MASTER,           // value 0..2 linear gain
  P_BUDGET,           // value 0..1: the load the governor tries to stay under (default 0.85)
};
struct ParamEvent {
  uint16_t id = 0, aux = 0;
  float value = 0.f;
};

// Single producer, single consumer, fixed capacity (power of two). push() fails when full; nothing is overwritten.
template <size_t N>
class SpscQueue {
  static_assert((N & (N - 1)) == 0, "capacity must be a power of two");

 public:
  bool push(const ParamEvent& e) {
    const size_t h = head_.load(std::memory_order_relaxed), t = tail_.load(std::memory_order_acquire);
    if (h - t >= N) return false;
    buf_[h & (N - 1)] = e;
    head_.store(h + 1, std::memory_order_release);
    return true;
  }
  bool pop(ParamEvent& e) {
    const size_t t = tail_.load(std::memory_order_relaxed), h = head_.load(std::memory_order_acquire);
    if (t == h) return false;
    e = buf_[t & (N - 1)];
    tail_.store(t + 1, std::memory_order_release);
    return true;
  }
  size_t size() const { return head_.load(std::memory_order_acquire) - tail_.load(std::memory_order_acquire); }

 private:
  ParamEvent buf_[N];
  std::atomic<size_t> head_{0}, tail_{0};
};

// ------------------------------------------------------------------------------------------------ test voice
enum VoiceMode : int { VoiceOff = 0, VoiceSine, VoiceToneNoise, VoiceBright, VoiceBursts, kVoiceModes };
class TestVoice {
 public:
  void prepare(double sr) { sr_ = sr; reset(); }
  void reset() { ph1_ = ph2_ = 0; rng_ = Rng(7); n_ = 0; }
  void setMode(int m) { mode_ = m < 0 ? 0 : (m >= kVoiceModes ? kVoiceModes - 1 : m); }
  void setLevel(float v) { level_ = clamp01(v); }
  int mode() const { return mode_; }
  float next() {
    float y = 0.f;
    switch (mode_) {
      case VoiceSine: y = 0.5f * sinf2(ph1_); step(ph1_, 220.0); break;
      case VoiceToneNoise: y = 0.5f * sinf2(ph1_) + 0.2f * (rng_.uniform() * 2.f - 1.f); step(ph1_, 220.0); break;
      case VoiceBright:  // 150 Hz bass plus a 9.1 kHz tone: the case that makes saturation alias
        y = 0.5f * sinf2(ph1_) + 0.3f * sinf2(ph2_);
        step(ph1_, 150.0);
        step(ph2_, 9100.0);
        break;
      case VoiceBursts: {  // 80 ms noise bursts, 4 per second
        const int pos = int(n_ % uint64_t(sr_ * 0.25));
        y = pos < int(sr_ * 0.08) ? 0.7f * (rng_.uniform() * 2.f - 1.f) : 0.f;
        break;
      }
      default: break;
    }
    ++n_;
    return y * level_;
  }

 private:
  static float sinf2(double ph) { return float(std::sin(ph)); }
  void step(double& ph, double hz) {
    ph += 2.0 * kPiD * hz / sr_;
    if (ph > 2.0 * kPiD) ph -= 2.0 * kPiD;
  }
  double sr_ = 48000, ph1_ = 0, ph2_ = 0;
  Rng rng_{7};
  uint64_t n_ = 0;
  int mode_ = VoiceOff;
  float level_ = 0.5f;
};

// ------------------------------------------------------------------------------------------------ Tube modes
enum TubeMode : int { TmPlain1x = 0, TmAdaa, TmAdaaSplit, TmAdaaDynamic, TmOs2, TmOs4, kTubeModes };
inline const char* tubeModeName(int m) {
  static const char* n[kTubeModes] = {"1x plain", "ADAA1", "ADAA1 + split 6k", "ADAA1 + dynamic split", "2x oversampled", "4x oversampled"};
  return n[m < 0 ? 0 : (m >= kTubeModes ? kTubeModes - 1 : m)];
}

// ------------------------------------------------------------------------------------------------ cost bank
// Cost of each module in percent of ONE core at 444 MHz, 48 kHz, from the Vita B5 v4 run (out/vita_B5v4_2026-11-29.csv),
// noise input, O2 build, and repeated in the 2026-11-30 rerun (differences under 1.2 %). Cost scales as 1 / clock (measured:
// the 333 MHz rows are 1.33x the 444 MHz rows). Module costs are measured one at a time, so their sum slightly over-counts
// the loop overhead. Entries marked ESTIMATE have not been measured on the Vita yet; the M1 app measures them at boot.
struct ModuleCost {
  const char* name;
  float pct444;
  bool measured;
};
namespace cost {
constexpr ModuleCost kTex[tex::Rack::kSlots] = {
    {"Wobble", 5.0f, true},   {"Dropout", 2.3f, true}, {"NoiseBed", 4.8f, true},
    {"Worn", 2.5f, true},     {"Vinyl", 6.6f, true},   {"GrainStutter", 2.3f, true}};
constexpr ModuleCost kChr[chr::CharRack::kSlots] = {
    {"Leveler", 5.0f, true}, {"Tube", 3.2f, true}, {"Iron", 4.0f, true}, {"Tape", 7.1f, true}, {"Comp", 6.1f, true}};
// Tube cost by mode. 1x, 2x, 4x are measured; the ADAA and split costs are ESTIMATES (1x plus a lookup and a divide, plus two
// one-pole filters and detectors) until the M1 boot self-test measures them.
constexpr ModuleCost kTube[kTubeModes] = {{"1x plain", 3.2f, true},     {"ADAA1", 4.5f, false},
                                          {"ADAA1 + split", 5.5f, false}, {"ADAA1 + dynamic", 7.0f, false},
                                          {"2x", 10.0f, true},          {"4x", 18.4f, true}};
constexpr float kBaseTex = 2.2f;     // "Texture rack (all off)" silence row
constexpr float kBaseChr = 1.5f;     // "Character rack (all off)" silence row
constexpr float kLimiterAndVoice = 1.0f;  // ESTIMATE: lookahead limiter, test voice, conversion; not measured
}  // namespace cost

class CostBank {
 public:
  CostBank() { for (int m = 0; m < kTubeModes; ++m) tube_[m] = cost::kTube[m].pct444; }
  void setTubeCost(int mode, float pct444) { if (mode >= 0 && mode < kTubeModes) { tube_[mode] = pct444; measured_[mode] = true; } }
  float tubeCost(int mode) const { return tube_[mode]; }
  bool tubeMeasured(int mode) const { return measured_[mode] || cost::kTube[mode].measured; }
  // percent of one core at the given clock for this configuration
  float predictPct(const bool* texOn, const bool* chrOn, int tubeMode, int clockMHz) const {
    float p = cost::kBaseTex + cost::kBaseChr + cost::kLimiterAndVoice;
    for (int s = 0; s < tex::Rack::kSlots; ++s) if (texOn[s]) p += cost::kTex[s].pct444;
    for (int s = 0; s < chr::CharRack::kSlots; ++s) {
      if (!chrOn[s]) continue;
      p += s == chr::CharRack::SlotTube ? tube_[tubeMode] : cost::kChr[s].pct444;
    }
    return p * 444.f / float(clockMHz > 0 ? clockMHz : 444);
  }
  float scaleToClock(float pct444, int clockMHz) const { return pct444 * 444.f / float(clockMHz > 0 ? clockMHz : 444); }

 private:
  float tube_[kTubeModes];
  bool measured_[kTubeModes] = {};
};

// ------------------------------------------------------------------------------------------------ governor
// Sheds one module at a time when blocks run close to their deadline and restores them, one at a time, when the measured
// load plus the module's predicted cost fits again. "Load" is block processing time divided by the block's duration.
// Defaults (all can be changed): shed when the worst of the last 64 blocks passes 0.85 and at least 1 s has passed since the
// last action; shed at once (0.25 s apart) after a block over 1.0; restore after 5 s of room.
struct ShedStep {
  bool texRack;   // true: tex::Rack slot, false: chr::CharRack slot
  int slot;
};
constexpr int kMaxShed = 12;
struct GovEvent {
  uint32_t block = 0;
  int16_t step = 0;     // index in the shed ladder
  int8_t dir = 0;       // +1 shed, -1 restore
  float load = 0.f;     // worst recent load that triggered it
};

class Governor {
 public:
  void prepare(double blockSeconds) {
    blockSec_ = blockSeconds;
    for (auto& v : ring_) v = 0.f;
    pos_ = 0;
    sinceAction_ = 1e9;
    level_ = 0;
  }
  void setLadder(const ShedStep* s, const float* pct444, int n) {
    n_ = n > kMaxShed ? kMaxShed : n;
    for (int i = 0; i < n_; ++i) { step_[i] = s[i]; stepCost_[i] = pct444[i]; }
  }
  void setBudget(float b) { budget_ = clampf(b, 0.3f, 1.2f); }
  void setEnabled(bool on) { on_ = on; }
  bool enabled() const { return on_; }
  int level() const { return level_; }
  int ladderSize() const { return n_; }
  const ShedStep& step(int i) const { return step_[i]; }
  // Feed one block's load. Returns +1 when a module should be shed (apply step(level()-1)), -1 when one should be restored
  // (apply step(level()) after the call has already lowered level()), 0 for nothing.
  int update(float load, int clockMHz, float* worstOut = nullptr) {
    ring_[pos_ & (kRing - 1)] = load;
    ++pos_;
    sinceAction_ += blockSec_;
    float w64 = 0.f, w512 = 0.f;
    const int have = pos_ < kRing ? int(pos_) : kRing;
    for (int i = 0; i < have; ++i) {
      const float v = ring_[(pos_ - 1 - i) & (kRing - 1)];
      if (i < 64 && v > w64) w64 = v;
      if (v > w512) w512 = v;
    }
    if (worstOut) *worstOut = w64;
    if (!on_ || n_ == 0) return 0;
    if (load > 1.0f && level_ < n_ && sinceAction_ >= 0.25) {
      ++level_;
      sinceAction_ = 0;
      return +1;
    }
    if (w64 > budget_ && level_ < n_ && sinceAction_ >= 1.0) {
      ++level_;
      sinceAction_ = 0;
      return +1;
    }
    if (level_ > 0 && sinceAction_ >= 5.0 && pos_ >= uint32_t(kRing)) {
      // the module to restore is the one shed last; its cost, scaled to the clock, must fit under the restore line
      const float add = stepCost_[level_ - 1] * 444.f / float(clockMHz > 0 ? clockMHz : 444) * 0.01f;
      if (w512 + add < budget_ - 0.10f) {
        --level_;
        sinceAction_ = 0;
        return -1;
      }
    }
    return 0;
  }

 private:
  static constexpr int kRing = 512;
  float ring_[kRing];
  uint32_t pos_ = 0;
  double blockSec_ = 256.0 / 48000.0, sinceAction_ = 1e9;
  float budget_ = 0.85f;
  bool on_ = true;
  int level_ = 0, n_ = 0;
  ShedStep step_[kMaxShed];
  float stepCost_[kMaxShed] = {};
};

// ------------------------------------------------------------------------------------------------ engine
struct Stats {
  std::atomic<uint32_t> blocks{0}, late{0}, shedLevel{0}, events{0};
  std::atomic<float> worst{0.f}, ema{0.f}, worstEver{0.f}, predictedPct{0.f};
};

class Engine {
 public:
  static constexpr int kMaxBlock = 1024;

  void prepare(double sr, int blockFrames, int clockMHz = 444) {
    sr_ = sr;
    block_ = blockFrames;
    clock_ = clockMHz;
    tex_.prepare(sr);
    chr_.prepare(sr);
    voice_.prepare(sr);
    lim_.configure(float(sr), -2.3f, 80.f, 1.5f);
    gov_.prepare(double(blockFrames) / sr);
    static const ShedStep ladder[] = {{true, tex::Rack::SlotVinyl},    {false, chr::CharRack::SlotTape},
                                      {true, tex::Rack::SlotNoise},    {true, tex::Rack::SlotWobble},
                                      {false, chr::CharRack::SlotComp}, {false, chr::CharRack::SlotLeveler},
                                      {true, tex::Rack::SlotStutter},  {true, tex::Rack::SlotDropout},
                                      {true, tex::Rack::SlotWorn},     {false, chr::CharRack::SlotIron}};
    float cst[kMaxShed];
    const int n = int(sizeof ladder / sizeof ladder[0]);
    for (int i = 0; i < n; ++i) cst[i] = ladder[i].texRack ? cost::kTex[ladder[i].slot].pct444 : cost::kChr[ladder[i].slot].pct444;
    gov_.setLadder(ladder, cst, n);
    for (auto& b : texOn_) b = false;
    for (auto& b : chrOn_) b = false;
    for (int i = 0; i < tex::Rack::kSlots; ++i) tex_.amount(i, 0.5f);
    for (int i = 0; i < chr::CharRack::kSlots; ++i) chr_.amount(i, 0.5f);
    applyTubeMode(TmAdaa);
    master_ = 1.f;
    dither_ = true;
    ditherRng_ = Rng(99);
    reapply();
  }
  void reset() { tex_.reset(); chr_.reset(); voice_.reset(); lim_.reset(); }
  int latencyFrames() const { return lim_.latency(); }
  int blockFrames() const { return block_; }

  // ---- control thread
  bool post(uint16_t id, float value, uint16_t aux = 0) { return q_.push(ParamEvent{id, aux, value}); }

  // ---- audio thread
  void process(float* l, float* r, int n) {
    drain();
    if (n > kMaxBlock) n = kMaxBlock;
    for (int i = 0; i < n; ++i) {
      float a = voice_.next(), b = a;
      tex_.process(a, b);
      chr_.process(a, b);
      a *= master_;
      b *= master_;
      lim_.process(a, b);
      l[i] = a;
      r[i] = b;
    }
  }
  // Report how long the block took (seconds). Runs the governor.
  void endBlock(double seconds) {
    const double deadline = double(block_) / sr_;
    const float load = float(seconds / deadline);
    stats_.blocks.fetch_add(1, std::memory_order_relaxed);
    if (load > 1.0f) stats_.late.fetch_add(1, std::memory_order_relaxed);
    if (load > stats_.worstEver.load(std::memory_order_relaxed)) stats_.worstEver.store(load, std::memory_order_relaxed);
    stats_.ema.store(stats_.ema.load(std::memory_order_relaxed) * 0.98f + load * 0.02f, std::memory_order_relaxed);
    float w = 0.f;
    const int act = gov_.update(load, clock_, &w);
    stats_.worst.store(w, std::memory_order_relaxed);
    if (act != 0) {
      GovEvent e;
      e.block = stats_.blocks.load(std::memory_order_relaxed);
      e.dir = int8_t(act);
      e.step = int16_t(act > 0 ? gov_.level() - 1 : gov_.level());
      e.load = w;
      pushEvent(e);
      reapply();
    }
    stats_.shedLevel.store(uint32_t(gov_.level()), std::memory_order_relaxed);
    stats_.predictedPct.store(bank_.predictPct(effTex_, effChr_, tubeMode_, clock_), std::memory_order_relaxed);
  }
  // ---- queries (any thread; values may be a block old)
  const Stats& stats() const { return stats_; }
  bool popGovEvent(GovEvent& e) {  // single consumer (the control thread)
    const uint32_t t = evTail_.load(std::memory_order_relaxed), h = evHead_.load(std::memory_order_acquire);
    if (t == h) return false;
    e = ev_[t & (kEv - 1)];
    evTail_.store(t + 1, std::memory_order_release);
    return true;
  }
  CostBank& bank() { return bank_; }
  const CostBank& bank() const { return bank_; }
  Governor& governor() { return gov_; }
  void setClock(int mhz) { clock_ = mhz; }
  int clock() const { return clock_; }
  int tubeMode() const { return tubeMode_; }
  bool texWanted(int s) const { return texOn_[s]; }
  bool chrWanted(int s) const { return chrOn_[s]; }
  bool texEffective(int s) const { return effTex_[s]; }
  bool chrEffective(int s) const { return effChr_[s]; }
  tex::Rack& texRack() { return tex_; }
  chr::CharRack& chrRack() { return chr_; }

  // Float stereo -> interleaved int16 with optional TPDF dither (audio thread).
  void toS16(const float* l, const float* r, int n, int16_t* out) {
    for (int i = 0; i < n; ++i) {
      float a = l[i] * 32767.f, b = r[i] * 32767.f;
      if (dither_) {
        a += ditherRng_.uniform() - ditherRng_.uniform();
        b += ditherRng_.uniform() - ditherRng_.uniform();
      }
      out[2 * i] = clip16(a);
      out[2 * i + 1] = clip16(b);
    }
  }
  void setDither(bool on) { dither_ = on; }

 private:
  static int16_t clip16(float v) {
    const long k = std::lround(v);
    return int16_t(k > 32767 ? 32767 : (k < -32768 ? -32768 : k));
  }
  void drain() {
    ParamEvent e;
    while (q_.pop(e)) apply(e);
  }
  void apply(const ParamEvent& e) {
    switch (e.id) {
      case P_VOICE_MODE: voice_.setMode(int(e.value)); break;
      case P_VOICE_LEVEL: voice_.setLevel(e.value); break;
      case P_TEX_ON: if (e.aux < tex::Rack::kSlots) { texOn_[e.aux] = e.value > 0.5f; reapply(); } break;
      case P_TEX_AMOUNT: if (e.aux < tex::Rack::kSlots) tex_.amount(e.aux, e.value); break;
      case P_CHR_ON: if (e.aux < chr::CharRack::kSlots) { chrOn_[e.aux] = e.value > 0.5f; reapply(); } break;
      case P_CHR_AMOUNT: if (e.aux < chr::CharRack::kSlots) chr_.amount(e.aux, e.value); break;
      case P_TUBE_COLOR: chr_.select(chr::CharRack::SlotTube, int(e.value)); break;
      case P_TUBE_MODE: applyTubeMode(int(e.value)); break;
      case P_TUBE_RISK:
        if (e.aux == 0) risk0_ = e.value; else if (e.aux == 1) risk1_ = e.value; else harmW_ = e.value;
        chr_.tube.setDynamicRisk(risk0_, risk1_, harmW_);
        break;
      case P_GOV_ON: gov_.setEnabled(e.value > 0.5f); if (e.value <= 0.5f) { gov_.prepare(double(block_) / sr_); reapply(); } break;
      case P_MASTER: master_ = clampf(e.value, 0.f, 2.f); break;
      case P_BUDGET: gov_.setBudget(e.value); break;
      default: break;
    }
  }
  void applyTubeMode(int m) {
    if (m < 0 || m >= kTubeModes) m = TmPlain1x;
    tubeMode_ = m;
    chr::Tube& t = chr_.tube;
    const bool os = m == TmOs2 || m == TmOs4;
    t.setOversample(m == TmOs2 ? 2 : (m == TmOs4 ? 4 : 1));
    t.setAdaa(!os && m != TmPlain1x);
    t.setSplitHz(m == TmAdaaSplit ? 6000.f : 0.f);
    t.setDynamicSplit(m == TmAdaaDynamic);
    t.setDynamicRisk(risk0_, risk1_, harmW_);
  }
  // Effective enables = wanted and not shed. The ladder's first `level` steps are shed.
  void reapply() {
    for (int s = 0; s < tex::Rack::kSlots; ++s) effTex_[s] = texOn_[s];
    for (int s = 0; s < chr::CharRack::kSlots; ++s) effChr_[s] = chrOn_[s];
    if (gov_.enabled()) {
      for (int i = 0; i < gov_.level(); ++i) {
        const ShedStep& st = gov_.step(i);
        if (st.texRack) effTex_[st.slot] = false; else effChr_[st.slot] = false;
      }
    }
    for (int s = 0; s < tex::Rack::kSlots; ++s) tex_.enable(s, effTex_[s]);
    for (int s = 0; s < chr::CharRack::kSlots; ++s) chr_.enable(s, effChr_[s]);
  }
  void pushEvent(const GovEvent& e) {
    const uint32_t h = evHead_.load(std::memory_order_relaxed);
    if (h - evTail_.load(std::memory_order_acquire) >= kEv) return;  // reader far behind: the newest event is dropped
    ev_[h & (kEv - 1)] = e;
    evHead_.store(h + 1, std::memory_order_release);
    stats_.events.fetch_add(1, std::memory_order_relaxed);
  }

  static constexpr uint32_t kEv = 64;
  double sr_ = 48000;
  int block_ = 256, clock_ = 444, tubeMode_ = TmAdaa;
  tex::Rack tex_;
  chr::CharRack chr_;
  TestVoice voice_;
  Limiter lim_;
  Governor gov_;
  CostBank bank_;
  SpscQueue<256> q_;
  Stats stats_;
  bool texOn_[tex::Rack::kSlots] = {}, chrOn_[chr::CharRack::kSlots] = {};
  bool effTex_[tex::Rack::kSlots] = {}, effChr_[chr::CharRack::kSlots] = {};
  float master_ = 1.f, risk0_ = 0.15f, risk1_ = 1.5f, harmW_ = 0.f;
  bool dither_ = true;
  Rng ditherRng_{99};
  GovEvent ev_[kEv];
  std::atomic<uint32_t> evHead_{0}, evTail_{0};
};

}  // namespace eng
}  // namespace zerog
