// Included by suite_o2.cpp / suite_o3.cpp with SUITE_NS defined. Do not compile on its own.
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>
#include "platform.h"
namespace SUITE_NS {
#include "zerog/texture.h"
#include "zerog/charrack.h"
using namespace zerog;
using namespace zerog::tex;

void runRacksOnly();
static const double kFs = 48000.0;
static const int kBlock = 256;
static const double kSeconds = 2.0;

template <class M>
static void row(const char* name, M& m, bool silence, bool fz, const char* note = "") {
  setFZ(fz);
  Rng r(3);
  float acc = 0;
  auto feed = [&](int n, bool noise) {
    for (int i = 0; i < n; ++i) {
      float l = noise ? (r.uniform() - 0.5f) * 0.6f : 0.f, rr = l;
      m.process(l, rr);
      acc += l;
    }
  };
  feed(int(kFs), true);
  const int n = int(kFs * kSeconds);
  double worst = 0;
  const double t0 = nowSec();
  for (int b = 0; b < n / kBlock; ++b) {
    const double b0 = nowSec();
    feed(kBlock, !silence);
    worst = std::max(worst, nowSec() - b0);
  }
  const double s = nowSec() - t0;
  setFZ(false);
  logRow("B5", fz ? 1 : 0, name, silence ? "silence" : "noise", kSeconds, s, double(acc), worst * 1000.0, note);
}
template <class M, class Setup>
static void module(bool full, const char* name, Setup setup) {
  M m;
  m.prepare(kFs);
  setup(m);
  row(name, m, false, false);
  if (!full) return;
  row(name, m, true, false);
  row(name, m, true, true);
}

// GrainStutter re-triggered every 0.25 s: its busiest steady state.
struct StutterDriven {
  GrainStutter g;
  int n = 0;
  void prepare(double fs) { g.prepare(fs); }
  void process(float& l, float& r) {
    if (++n >= 12000) { n = 0; g.trigger(); }
    g.process(l, r);
  }
};

static void texAll(Rack& k, bool on) { for (int s = 0; s < Rack::kSlots; ++s) { k.amount(s, 1); k.enable(s, on); } }
static void chrAll(chr::CharRack& k, bool on, int tubeOs, bool skipTube = false) {
  k.setTubeOversample(tubeOs);
  for (int s = 0; s < chr::CharRack::kSlots; ++s) { k.amount(s, 1); k.enable(s, on && !(skipTube && s == chr::CharRack::SlotTube)); }
}

void runModules(bool full) {
  module<Wobble>(full, "Wobble", [](Wobble& m) { m.setAmount(1); m.setEnabled(true); });
  module<Dropout>(full, "Dropout", [](Dropout& m) { m.setAmount(1); m.setEnabled(true); });
  module<NoiseBed>(full, "NoiseBed Hiss", [](NoiseBed& m) { m.setAmount(1); m.setEnabled(true); m.setType(0); });
  module<NoiseBed>(full, "NoiseBed Tape+Follow", [](NoiseBed& m) { m.setAmount(1); m.setEnabled(true); m.setType(1); m.setMode(1); });
  module<NoiseBed>(full, "NoiseBed Dust", [](NoiseBed& m) { m.setAmount(1); m.setEnabled(true); m.setType(2); });
  module<Worn>(full, "Worn", [](Worn& m) { m.setAmount(1); m.setEnabled(true); });
  module<Vinyl>(full, "Vinyl", [](Vinyl& m) { m.setAmount(1); m.setEnabled(true); });
  module<GrainStutter>(full, "GrainStutter idle", [](GrainStutter& m) { m.setAmount(1); m.setEnabled(true); });
  module<StutterDriven>(full, "GrainStutter triggered", [](StutterDriven& m) { m.g.setAmount(1); m.g.setEnabled(true); });
  module<Rack>(full, "Texture rack (all off)", [](Rack& k) { texAll(k, false); });
  module<chr::Leveler>(full, "Leveler", [](chr::Leveler& m) { m.setAmount(1); m.setEnabled(true); });
  module<chr::Tube>(full, "Tube 4x", [](chr::Tube& m) { m.setAmount(1); m.setEnabled(true); m.setOversample(4); });
  module<chr::Tube>(full, "Tube 2x", [](chr::Tube& m) { m.setAmount(1); m.setEnabled(true); m.setOversample(2); });
  module<chr::Tube>(full, "Tube 1x", [](chr::Tube& m) { m.setAmount(1); m.setEnabled(true); m.setOversample(1); });
  module<chr::Iron>(full, "Iron", [](chr::Iron& m) { m.setAmount(1); m.setEnabled(true); });
  module<chr::Tape>(full, "Tape", [](chr::Tape& m) { m.setAmount(1); m.setEnabled(true); });
  module<chr::Comp>(full, "Comp", [](chr::Comp& m) { m.setAmount(1); m.setEnabled(true); });
  runRacksOnly();
  module<chr::CharRack>(full, "Character rack (all off)", [](chr::CharRack& k) { chrAll(k, false, 2); });
}
void runRacksOnly() {
  module<Rack>(false, "Texture rack (six)", [](Rack& k) { texAll(k, true); });
  module<chr::CharRack>(false, "Character rack (five, Tube 2x)", [](chr::CharRack& k) { chrAll(k, true, 2); });
  module<chr::CharRack>(false, "Character rack (five, Tube 4x)", [](chr::CharRack& k) { chrAll(k, true, 4); });
  module<chr::CharRack>(false, "Character rack (four, no Tube)", [](chr::CharRack& k) { chrAll(k, true, 2, true); });
}

// ---- 32-bit float Tube (bench only): same table, same half-bands, float arithmetic
template <int N> struct PathF {
  float x[N] = {}, y[N] = {};
  float run(float in, const float* c) {
    for (int i = 0; i < N; ++i) { const float o = (in - y[i]) * c[2 * i] + x[i]; x[i] = in; y[i] = o; in = o; }
    return in;
  }
};
static const float kF1[6] = {float(tube::kFirst[0]), float(tube::kFirst[1]), float(tube::kFirst[2]),
                             float(tube::kFirst[3]), float(tube::kFirst[4]), float(tube::kFirst[5])};
static const float kF2[3] = {float(tube::kSecond[0]), float(tube::kSecond[1]), float(tube::kSecond[2])};
struct FirstF { PathF<3> a, b;
  void up(float x, float& o0, float& o1) { o0 = a.run(x, kF1); o1 = b.run(x, kF1 + 1); }
  float down(float v0, float v1) { return 0.5f * (a.run(v1, kF1) + b.run(v0, kF1 + 1)); } };
struct SecondF { PathF<2> a; PathF<1> b;
  void up(float x, float& o0, float& o1) { o0 = a.run(x, kF2); o1 = b.run(x, kF2 + 1); }
  float down(float v0, float v1) { return 0.5f * (a.run(v1, kF2) + b.run(v0, kF2 + 1)); } };
struct TubeF {
  int os = 2;
  float d = 4.f, pole = 0.999f, lowd = 0, highd = 0;
  const tube::Table* t = nullptr;
  struct Ch { FirstF u1, d1; SecondF u2, d2; float dx = 0, dy = 0; } ch[2];
  void prepare(double fs) {
    t = &tube::tables()[3];
    pole = float(std::exp(-2.0 * M_PI * 5.0 / (double(os) * fs)));
    lowd = float(t->low / double(d)); highd = float(t->high / double(d));
  }
  float shape(float x) const {
    const float s = d * x;
    if (s >= float(tube::kRange)) return highd - x;
    if (s <= -float(tube::kRange)) return lowd - x;
    const float at = (s + float(tube::kRange)) * float(tube::kSteps / (2.0 * tube::kRange));
    const int i = std::min(int(at), tube::kSteps - 1);
    const float f = at - float(i);
    return (t->g[i] + f * (t->g[i + 1] - t->g[i])) * s * x;
  }
  float dc(Ch& c, float a) { const float b = a - c.dx + pole * c.dy; c.dx = a; c.dy = b; return b; }
  float run(Ch& c, float x) {
    x += 1e-25f;
    if (os == 1) return x + dc(c, shape(x));
    float h0, h1;
    c.u1.up(x, h0, h1);
    if (os == 2) return c.d1.down(h0 + dc(c, shape(h0)), h1 + dc(c, shape(h1)));
    float o[2]; const float h[2] = {h0, h1};
    for (int k = 0; k < 2; ++k) {
      float a, b; c.u2.up(h[k], a, b);
      o[k] = c.d2.down(a + dc(c, shape(a)), b + dc(c, shape(b)));
    }
    return c.d1.down(o[0], o[1]);
  }
  void process(float& l, float& r) { l = run(ch[0], l); r = run(ch[1], r); }
};
void runTubeF() {
  for (int os : {4, 2, 1}) {
    // accuracy: float vs the double Tube (same colour 3, drive 4 = amount 1), 1 s of noise, wet only
    TubeF f; f.os = os; f.prepare(kFs);
    chr::Tube dt; dt.prepare(kFs); dt.setColor(3); dt.setAmount(1); dt.setOversample(os); dt.setEnabled(true); dt.reset();
    Rng r(9);
    double maxErr = 0, peak = 0;
    for (int i = 0; i < int(kFs); ++i) {
      float a = (r.uniform() - 0.5f) * 0.6f, b = a, c = a, e = a;
      f.process(a, b);
      dt.process(c, e);
      maxErr = std::max(maxErr, double(std::fabs(a - c)));
      peak = std::max(peak, double(std::fabs(c)));
    }
    char note[96];
    std::snprintf(note, sizeof note, "max diff vs double %.1f dB re peak", 20.0 * std::log10(maxErr / peak + 1e-15));
    char name[32];
    std::snprintf(name, sizeof name, "TubeF %dx (float)", os);
    TubeF g; g.os = os; g.prepare(kFs);
    row(name, g, false, false, note);
  }
}

// ---- rack jobs for the thread and audio sections
struct Racks { Rack tex; chr::CharRack chr; bool texOn = true, chrOn = true; };
void* makeRacks(int cfg) {
  Racks* k = new Racks;
  k->tex.prepare(kFs); k->chr.prepare(kFs);
  texAll(k->tex, true);
  chrAll(k->chr, true, cfg == 3 ? 4 : 2);
  k->tex.reset(); k->chr.reset();
  k->texOn = cfg != 1; k->chrOn = cfg != 0;
  return k;
}
void processRacks(void* p, float* l, float* r, int n) {
  Racks* k = static_cast<Racks*>(p);
  for (int i = 0; i < n; ++i) {
    if (k->texOn) k->tex.process(l[i], r[i]);
    if (k->chrOn) k->chr.process(l[i], r[i]);
  }
}
void freeRacks(void* p) { delete static_cast<Racks*>(p); }
static void job(int cfg) {
  void* k = makeRacks(cfg);
  std::vector<float> l(kBlock), r(kBlock);
  Rng g(4);
  for (int b = 0; b < int(kFs * 2.0) / kBlock; ++b) {
    for (int i = 0; i < kBlock; ++i) { l[i] = (g.uniform() - 0.5f) * 0.6f; r[i] = l[i]; }
    processRacks(k, l.data(), r.data(), kBlock);
  }
  freeRacks(k);
}
void jobTexture(void*) { job(0); }
void jobChar(void*) { job(1); }
}  // namespace SUITE_NS
