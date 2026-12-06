// Tests for include/zerog/engine.h: parameter queue, engine determinism and safety, governor behaviour, cost bank.
// The governor is driven with synthetic block times (no real clock), so these tests are exact and repeatable.
#include <atomic>
#include <cstdio>
#include <thread>
#include "harness.h"
#include "zerog/engine.h"

using namespace zerog;
using namespace zerog::eng;

namespace {
const double FS = 48000.0;
std::vector<float> render(Engine& e, int total, int block) {
  std::vector<float> out;
  out.reserve(size_t(total) * 2);
  std::vector<float> l(static_cast<size_t>(block), 0.f), r(static_cast<size_t>(block), 0.f);
  for (int done = 0; done < total;) {
    const int n = std::min(block, total - done);
    e.process(l.data(), r.data(), n);
    for (int i = 0; i < n; ++i) { out.push_back(l[size_t(i)]); out.push_back(r[size_t(i)]); }
    done += n;
  }
  return out;
}
void setAll(Engine& e, int voice, bool allOn, int tubeMode) {
  e.post(P_VOICE_MODE, float(voice));
  e.post(P_GOV_ON, 0.f);
  e.post(P_TUBE_MODE, float(tubeMode));
  for (int s = 0; s < tex::Rack::kSlots; ++s) { e.post(P_TEX_ON, allOn ? 1.f : 0.f, uint16_t(s)); e.post(P_TEX_AMOUNT, 0.7f, uint16_t(s)); }
  for (int s = 0; s < chr::CharRack::kSlots; ++s) { e.post(P_CHR_ON, allOn ? 1.f : 0.f, uint16_t(s)); e.post(P_CHR_AMOUNT, 0.7f, uint16_t(s)); }
}
// drive the governor with a fixed load for `seconds`; returns the number of actions; records the last level
struct Run { int sheds = 0, restores = 0, level = 0; double firstShedAt = -1; };
Run driveLoad(Engine& e, float load, double seconds, double start = 0) {
  Run r;
  const double bs = double(e.blockFrames()) / FS;
  const int nb = int(seconds / bs);
  uint32_t seen = e.stats().events.load();
  for (int i = 0; i < nb; ++i) {
    e.endBlock(double(load) * bs);
    const uint32_t ev = e.stats().events.load();
    if (ev != seen) {
      GovEvent g;
      while (e.popGovEvent(g)) { if (g.dir > 0) { ++r.sheds; if (r.firstShedAt < 0) r.firstShedAt = start + i * bs; } else ++r.restores; }
      seen = ev;
    }
  }
  r.level = int(e.stats().shedLevel.load());
  return r;
}
}  // namespace

void run_engine() {
  // EN1: queue order, capacity, wrap-around
  {
    SpscQueue<8> q;
    bool order = true, full = true, empty = true;
    for (int rep = 0; rep < 1000; ++rep) {
      int pushed = 0;
      while (q.push(ParamEvent{uint16_t(1), uint16_t(pushed), float(rep)})) ++pushed;
      full = full && pushed == 8;
      ParamEvent e;
      for (int i = 0; i < pushed; ++i) order = order && q.pop(e) && e.aux == i && e.value == float(rep);
      empty = empty && !q.pop(e);
    }
    TRUE_("EN1a", "engine", "queue: FIFO order across 1000 fill/drain cycles", order);
    TRUE_("EN1b", "engine", "queue: holds exactly its capacity, refuses more", full);
    TRUE_("EN1c", "engine", "queue: pop on empty fails", empty);
  }
  // EN2: two threads, nothing lost or reordered
  {
    SpscQueue<256> q;
    const int N = 400000;
    std::atomic<bool> ok{true};
    std::thread prod([&] { for (int i = 0; i < N;) if (q.push(ParamEvent{1, uint16_t(i & 0xffff), float(i)})) ++i; });
    std::thread cons([&] { int n = 0; ParamEvent e; while (n < N) if (q.pop(e)) { if (e.value != float(n)) ok = false; ++n; } });
    prod.join();
    cons.join();
    TRUE_("EN2", "engine", "queue: 400000 events across two threads arrive in order", ok.load());
  }
  // EN3: everything off and no voice: exact silence
  {
    Engine e;
    e.prepare(FS, 256);
    e.post(P_GOV_ON, 0.f);
    auto y = render(e, 48000, 256);
    bool zero = true;
    for (float v : y) zero = zero && v == 0.f;
    TRUE_("EN3", "engine", "voice off, racks off: exact silence", zero);
    NEAR_("EN3b", "engine", "latency is the limiter lookahead (1.5 ms)", e.latencyFrames(), 72, 0, "frames");
  }
  // EN4: block-size independence and determinism (governor off, all params posted before the first block)
  {
    Engine a, b, c;
    for (Engine* e : {&a, &b, &c}) { e->prepare(FS, 256); setAll(*e, VoiceToneNoise, true, TmAdaaDynamic); }
    auto ya = render(a, 96000, 256), yb = render(b, 96000, 57), yc = render(c, 96000, 256);
    TRUE_("EN4a", "engine", "block-size independent: 256 vs 57 frames, all modules on, bit-exact", ya == yb);
    TRUE_("EN4b", "engine", "deterministic: two instances, same input, bit-exact", ya == yc);
  }
  // EN5: finite and below the limiter ceiling for every voice and every Tube mode, everything on
  {
    bool fin = true;
    double peak = 0;
    for (int v = 1; v < kVoiceModes; ++v)
      for (int m = 0; m < kTubeModes; ++m) {
        Engine e;
        e.prepare(FS, 256);
        setAll(e, v, true, m);
        e.post(P_MASTER, 2.0f);
        e.post(P_VOICE_LEVEL, 1.0f);
        auto y = render(e, 48000, 256);
        for (float s : y) { fin = fin && std::isfinite(s); peak = std::max(peak, double(std::fabs(s))); }
      }
    const double ceil = std::pow(10.0, -2.3 / 20.0);
    TRUE_("EN5a", "engine", "all voices x all Tube modes, everything on, +6 dB master: finite", fin);
    MAX_("EN5b", "engine", "output peak vs limiter ceiling (-2.3 dBFS)", peak, ceil + 1e-6, "abs");
  }
  // EN6: int16 conversion clips and does not wrap
  {
    Engine e;
    e.prepare(FS, 256);
    e.setDither(false);
    float l[4] = {2.f, -2.f, 0.5f, -0.5f}, r[4] = {0.f, 1.f, -1.f, 0.f};
    int16_t o[8];
    e.toS16(l, r, 4, o);
    TRUE_("EN6a", "engine", "int16: +-2.0 clips to the rails, no wrap", o[0] == 32767 && o[2] == -32768);
    TRUE_("EN6b", "engine", "int16: 0.5 -> 16384 (rounded)", o[4] == 16384 && o[6] == -16384);
  }
  // GV1: sustained overload sheds step by step, starting within a second; stays bounded
  {
    Engine e;
    e.prepare(FS, 256);
    setAll(e, VoiceSine, true, TmAdaa);
    e.post(P_GOV_ON, 1.f);
    std::vector<float> l(256), r(256);
    e.process(l.data(), r.data(), 256);
    const Run run = driveLoad(e, 0.95f, 20.0);
    INFO_("GV1i", "engine", "load 0.95 for 20 s: modules shed", run.sheds, "steps");
    INFO_("GV1j", "engine", "first shed at", run.firstShedAt, "s");
    TRUE_("GV1a", "engine", "load 0.95: first shed within 1.1 s", run.firstShedAt >= 0 && run.firstShedAt <= 1.1);
    TRUE_("GV1b", "engine", "load 0.95: sheds at most one module per second (<= 21 in 20 s)", run.sheds <= 21);
    TRUE_("GV1c", "engine", "load 0.95: level never beyond the ladder", run.level <= e.governor().ladderSize());
    TRUE_("GV1d", "engine", "load 0.95: no restores while overloaded", run.restores == 0);
  }
  // GV2: a late block (load > 1) sheds within 0.25 s
  {
    Engine e;
    e.prepare(FS, 256);
    setAll(e, VoiceSine, true, TmAdaa);
    e.post(P_GOV_ON, 1.f);
    std::vector<float> l(256), r(256);
    e.process(l.data(), r.data(), 256);
    driveLoad(e, 0.30f, 6.0);
    const Run run = driveLoad(e, 1.2f, 0.3);
    TRUE_("GV2a", "engine", "late blocks: shed within 0.3 s", run.sheds >= 1);
    TRUE_("GV2b", "engine", "late blocks counted", e.stats().late.load() > 0);
    TRUE_("GV2c", "engine", "late blocks: at most one shed per 0.25 s", run.sheds <= 2);
  }
  // GV3: restore when there is room, one at a time, after 5 s; effective enables follow
  {
    Engine e;
    e.prepare(FS, 256);
    setAll(e, VoiceSine, true, TmAdaa);
    e.post(P_GOV_ON, 1.f);
    std::vector<float> l(256), r(256);
    e.process(l.data(), r.data(), 256);
    driveLoad(e, 0.95f, 8.0);
    const int shedLevel = int(e.stats().shedLevel.load());
    TRUE_("GV3a", "engine", "overload then: at least 3 modules shed after 8 s", shedLevel >= 3);
    const bool vinylOff = !e.texEffective(tex::Rack::SlotVinyl) && e.texWanted(tex::Rack::SlotVinyl);
    TRUE_("GV3b", "engine", "the first ladder step (Vinyl) is held off but still wanted", vinylOff);
    const Run run = driveLoad(e, 0.20f, 90.0);
    INFO_("GV3i", "engine", "load 0.20 for 90 s: restores", run.restores, "steps");
    TRUE_("GV3c", "engine", "room: everything restored within 90 s", run.level == 0);
    // the 64-block window still holds the old overload for 0.34 s after the load drops, so one more shed can land first
    TRUE_("GV3d", "engine", "room: every shed module (and any shed in the first 0.34 s) is restored, none more", run.restores == shedLevel + run.sheds);
    TRUE_("GV3f", "engine", "room: restores are at least 5 s apart (<= 18 in 90 s)", run.restores <= 18);
    TRUE_("GV3e", "engine", "restored: Vinyl effective again", e.texEffective(tex::Rack::SlotVinyl));
  }
  // GV4: no flapping at a steady load between the thresholds
  {
    Engine e;
    e.prepare(FS, 256);
    setAll(e, VoiceSine, true, TmAdaa);
    e.post(P_GOV_ON, 1.f);
    std::vector<float> l(256), r(256);
    e.process(l.data(), r.data(), 256);
    driveLoad(e, 0.95f, 3.0);                     // push a few steps off
    driveLoad(e, 0.70f, 3.0);                      // let the 0.95 samples leave the 64-block window first
    const int lvl = int(e.stats().shedLevel.load());
    const Run run = driveLoad(e, 0.70f, 120.0);    // between the 0.75 restore line and the 0.85 shed line
    INFO_("GV4i", "engine", "steady load 0.70 for 120 s after shedding: actions", run.sheds + run.restores, "events");
    TRUE_("GV4", "engine", "steady load inside the hysteresis band: no shed, and a restore only if the module's cost fits",
          run.sheds == 0 && int(e.stats().shedLevel.load()) <= lvl);
  }
  // GV5: governor off: no action at any load
  {
    Engine e;
    e.prepare(FS, 256);
    setAll(e, VoiceSine, true, TmAdaa);
    std::vector<float> l(256), r(256);
    e.process(l.data(), r.data(), 256);
    const Run run = driveLoad(e, 1.5f, 10.0);
    TRUE_("GV5", "engine", "governor off: no sheds even at load 1.5", run.sheds == 0 && e.stats().shedLevel.load() == 0);
  }
  // GV6: the same governor at 128-frame blocks sheds on the same wall-clock schedule
  {
    Engine e;
    e.prepare(FS, 128);
    setAll(e, VoiceSine, true, TmAdaa);
    e.post(P_GOV_ON, 1.f);
    std::vector<float> l(128), r(128);
    e.process(l.data(), r.data(), 128);
    const Run run = driveLoad(e, 0.95f, 5.0);
    TRUE_("GV6", "engine", "128-frame blocks: first shed within 1.1 s of wall clock", run.firstShedAt >= 0 && run.firstShedAt <= 1.1);
  }
  // CB1..CB3: cost bank
  {
    CostBank b;
    bool tOn[tex::Rack::kSlots], cOn[chr::CharRack::kSlots];
    for (auto& v : tOn) v = true;
    for (auto& v : cOn) v = true;
    const float full2x = b.predictPct(tOn, cOn, TmOs2, 444);
    INFO_("CB1i", "engine", "predicted load, both racks all on, Tube 2x, 444 MHz (sum of module costs)", full2x, "%");
    NEAR_("CB1", "engine", "prediction vs measured live audio (48.8 % at 444 MHz, both racks, Tube 2x)", full2x, 48.8, 48.8 * 0.5,
          "%");
    NEAR_("CB2", "engine", "333 MHz costs 444/333 times the 444 MHz figure", b.predictPct(tOn, cOn, TmOs2, 333) / full2x, 444.0 / 333.0, 1e-4, "x");
    TRUE_("CB3", "engine", "Tube 1x predicted below Tube 2x below Tube 4x", b.predictPct(tOn, cOn, TmPlain1x, 444) < full2x && full2x < b.predictPct(tOn, cOn, TmOs4, 444));
    INFO_("CB1j", "engine", "predicted load, both racks all on, ADAA1 Tube, 444 MHz (ADAA cost is an estimate)", b.predictPct(tOn, cOn, TmAdaa, 444), "%");
  }
}
