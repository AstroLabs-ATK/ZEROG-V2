// Tests for include/zerog/fxchain.h: the system-wide FX chain used by the Vita plugin.
// Bypass exactness, EQ response, compressor and limiter action, stereo tools, parameter safety, block-size independence and the load guard.
#include <chrono>
#include <cstdio>
#include <vector>
#include "harness.h"
#include "zerog/fxchain.h"

using namespace zerog;

namespace {
const double FS = 48000.0;
std::vector<int16_t> sine(double hz, double dbfs, int frames, double phase = 0.0) {
  std::vector<int16_t> v(size_t(frames) * 2);
  const double a = std::pow(10.0, dbfs / 20.0) * 32767.0;
  for (int i = 0; i < frames; ++i) {
    const int16_t s = int16_t(std::lround(a * std::sin(phase + 2.0 * M_PI * hz * i / FS)));
    v[size_t(2 * i)] = s;
    v[size_t(2 * i + 1)] = s;
  }
  return v;
}
std::vector<int16_t> noise(int frames, uint32_t seed, double dbfs) {
  std::vector<int16_t> v(size_t(frames) * 2);
  const double a = std::pow(10.0, dbfs / 20.0) * 32767.0;
  for (auto& s : v) { seed = seed * 1664525u + 1013904223u; s = int16_t(std::lround((double(seed >> 8) / 16777216.0 - 0.5) * 2.0 * a)); }
  return v;
}
double rmsDb(const std::vector<int16_t>& v, int from, int to, int ch = 0) {  // dBFS of one channel over [from, to) frames
  double s = 0;
  for (int i = from; i < to; ++i) { const double x = v[size_t(2 * i + ch)] / 32768.0; s += x * x; }
  return 10.0 * std::log10(s / double(to - from) + 1e-20);
}
void run(fx::Chain& c, std::vector<int16_t>& v, int block) {
  const int total = int(v.size() / 2);
  for (int d = 0; d < total;) {
    const int n = std::min(block, total - d);
    c.processS16(v.data() + 2 * d, n);
    c.endBlock(0.0, block);
    d += n;
  }
}
fx::Params flatOn() {
  fx::Params p = fx::defaults();
  p.enabled = 1; p.limiter = 0; p.dither = 0; p.governor = 0;
  return p;
}
double gainAt(const fx::Params& p, double hz) {   // measured sine gain through the chain, dB
  fx::Chain c; c.prepare(FS, 256); c.setParams(p);
  auto x = sine(hz, -18.0, 48000);
  auto y = x;
  run(c, y, 256);
  return rmsDb(y, 24000, 48000) - rmsDb(x, 24000, 48000);
}
}  // namespace

void run_fxchain() {
  // FX1 header and sanitising
  {
    fx::Params p = fx::defaults();
    TRUE_("FX1a", "fxchain", "defaults are valid", fx::sanitize(p));
    fx::Params bad = p; bad.magic = 1;
    TRUE_("FX1b", "fxchain", "wrong magic is rejected", !fx::sanitize(bad));
    fx::Params wild = p;
    wild.trimDb = NAN; wild.width = 1e9f; wild.crossfeed = -4; wild.tubeMode = 200; wild.eq[2].hz = -5; wild.eq[2].gainDb = 1e9f; wild.modSel[1] = 99; wild.modAmt[0] = INFINITY;
    TRUE_("FX1c", "fxchain", "wild values are clamped and accepted", fx::sanitize(wild) && wild.width == 2.f && wild.crossfeed == 0.f && wild.tubeMode < eng::kTubeModes &&
          wild.eq[2].hz == 20.f && wild.eq[2].gainDb == 15.f && wild.modSel[1] == 4 && wild.modAmt[0] == 1.f && std::isfinite(wild.trimDb));
    INFO_("FX1i", "fxchain", "sizeof(Params)", double(sizeof(fx::Params)), "bytes");
  }
  // FX2 exact bypass
  {
    fx::Chain c; c.prepare(FS, 256);
    fx::Params p = fx::defaults(); p.enabled = 0; c.setParams(p);
    auto x = noise(4800, 5, -3.0), y = x;
    const bool done = c.processS16(y.data(), 2400);
    TRUE_("FX2", "fxchain", "chain off: nothing processed, buffer untouched (bit-exact)", !done && x == y);
  }
  // FX3 flat chain with everything neutral is transparent; FX3b dither is +-1 LSB
  {
    fx::Chain c; c.prepare(FS, 256); c.setParams(flatOn());
    auto x = noise(48000, 9, -6.0), y = x;
    run(c, y, 256);
    TRUE_("FX3a", "fxchain", "enabled, all neutral, limiter and dither off: bit-exact", x == y);
    fx::Params p = flatOn(); p.dither = 1;
    fx::Chain d; d.prepare(FS, 256); d.setParams(p);
    auto z = x; run(d, z, 256);
    int maxd = 0; double mean = 0;
    for (size_t i = 0; i < x.size(); ++i) { const int e = z[i] - x[i]; maxd = std::max(maxd, std::abs(e)); mean += e; }
    mean /= double(x.size());
    MAX_("FX3b", "fxchain", "dither on: worst error vs input", maxd, 1.0, "LSB");
    MAX_("FX3c", "fxchain", "dither on: mean error (no DC offset)", std::fabs(mean), 0.05, "LSB");
  }
  // FX4 EQ response
  {
    fx::Params p = flatOn();
    p.eq[2].hz = 1500.f; p.eq[2].gainDb = 6.f; p.eq[2].q = 1.f;
    NEAR_("FX4a", "fxchain", "peaking +6 dB at 1.5 kHz: measured gain at centre", gainAt(p, 1500.0), 6.0, 0.15, "dB");
    NEAR_("FX4b", "fxchain", "peaking +6 dB at 1.5 kHz: gain two octaves away", gainAt(p, 100.0), 0.0, 0.8, "dB");
    fx::Params q = flatOn();
    q.eq[0].hz = 100.f; q.eq[0].gainDb = 6.f; q.eq[4].hz = 10000.f; q.eq[4].gainDb = -6.f;
    NEAR_("FX4c", "fxchain", "low shelf +6 dB at 100 Hz: gain at 25 Hz", gainAt(q, 25.0), 6.0, 0.4, "dB");
    NEAR_("FX4d", "fxchain", "high shelf -6 dB at 10 kHz: gain at 18 kHz", gainAt(q, 18000.0), -6.0, 0.8, "dB");
    NEAR_("FX4e", "fxchain", "shelves leave 1 kHz alone", gainAt(q, 1000.0), 0.0, 0.3, "dB");
    fx::Chain c; c.prepare(FS, 256); c.setParams(p);
    NEAR_("FX4f", "fxchain", "analytic response matches the measured gain at 1.5 kHz", c.eq().responseDb(1500.0), gainAt(p, 1500.0), 0.1, "dB");
  }
  // FX5 EQ gain change mid-stream does not click
  {
    fx::Chain c; c.prepare(FS, 256); c.setParams(flatOn());
    auto y = sine(1000.0, -12.0, 48000);
    const int half = 24000;
    std::vector<int16_t> a(y.begin(), y.begin() + 2 * half), b(y.begin() + 2 * half, y.end());
    run(c, a, 256);
    fx::Params p = flatOn(); p.eq[2].hz = 1000.f; p.eq[2].gainDb = 12.f; p.eq[2].q = 1.f; c.setParams(p);
    run(c, b, 256);
    int steadyMax = 0, spanMax = 0;
    for (int i = 2000; i < half - 1; ++i) steadyMax = std::max(steadyMax, std::abs(a[size_t(2 * i + 2)] - a[size_t(2 * i)]));
    for (int i = 0; i < 6000; ++i) spanMax = std::max(spanMax, std::abs(b[size_t(2 * i + 2)] - b[size_t(2 * i)]));
    INFO_("FX5i", "fxchain", "largest sample step before the change", steadyMax, "LSB");
    MAX_("FX5", "fxchain", "largest sample step during a +12 dB change, relative to the final level's own steady step (4x gain)", spanMax, steadyMax * 4.0 * 1.15, "LSB");
  }
  // FX6 crossfeed keeps L+R; FX7 width and mono
  {
    fx::Params p = flatOn(); p.crossfeed = 0.4f;
    fx::Chain c; c.prepare(FS, 256); c.setParams(p);
    double worst = 0;
    for (int i = 0; i < 48000; ++i) {
      float l = 0.3f * float(std::sin(2.0 * M_PI * 200.0 * i / FS)), r = 0.1f * float(std::sin(2.0 * M_PI * 3000.0 * i / FS));
      const float s0 = l + r;
      c.processFrame(l, r);
      if (i > 2000) worst = std::max(worst, double(std::fabs((l + r) - s0)));
    }
    MAX_("FX6a", "fxchain", "crossfeed 0.4: L+R unchanged (mono compatible)", worst, 1e-5, "abs");
    fx::Chain d; d.prepare(FS, 256); d.setParams(p);
    double lo0 = 0, lo1 = 0, r1 = 0;
    for (int i = 0; i < 48000; ++i) {
      float l = 0.3f * float(std::sin(2.0 * M_PI * 150.0 * i / FS)), r = 0.f;
      d.processFrame(l, r);
      if (i > 24000) { lo0 += double(0.3 * std::sin(2.0 * M_PI * 150.0 * i / FS)) * double(0.3 * std::sin(2.0 * M_PI * 150.0 * i / FS)); lo1 += double(l) * double(l); r1 += double(r) * double(r); }
    }
    TRUE_("FX6b", "fxchain", "crossfeed: a hard-left bass note leaks into the right and drops on the left", r1 > 0.02 * lo0 && lo1 < 0.9 * lo0);
    fx::Params w = flatOn(); w.width = 0.f;
    fx::Chain e; e.prepare(FS, 256); e.setParams(w);
    bool same = true;
    for (int i = 0; i < 4000; ++i) { float l = 0.2f * float(std::sin(i * 0.05)), r = 0.4f * float(std::sin(i * 0.031)); e.processFrame(l, r); if (i > 1000 && std::fabs(l - r) > 1e-6f) same = false; }
    TRUE_("FX7a", "fxchain", "width 0: left equals right", same);
    fx::Params m = flatOn(); m.mono = 1;
    fx::Chain f; f.prepare(FS, 256); f.setParams(m);
    bool mono = true;
    for (int i = 0; i < 4000; ++i) { float l = 0.2f * float(std::sin(i * 0.05)), r = 0.4f * float(std::sin(i * 0.031)); f.processFrame(l, r); if (i > 1000 && std::fabs(l - r) > 1e-6f) mono = false; }
    TRUE_("FX7b", "fxchain", "mono: left equals right", mono);
    fx::Params w2 = flatOn(); w2.width = 2.f;
    fx::Chain g; g.prepare(FS, 256); g.setParams(w2);
    float l = 0.f, r = 0.f; double sOut = 0;
    for (int i = 0; i < 4000; ++i) { l = 0.3f; r = -0.1f; g.processFrame(l, r); if (i > 1000) sOut = 0.5 * (l - r); }
    NEAR_("FX7c", "fxchain", "width 2: the side signal doubles (0.2 -> 0.4)", sOut, 0.4, 0.01, "abs");
  }
  // FX8 compressor and limiter
  {
    fx::Params off = flatOn();
    fx::Params on = flatOn(); on.modOn[chr::CharRack::SlotComp] = 1; on.modSel[chr::CharRack::SlotComp] = chr::Comp::Squash; on.modAmt[chr::CharRack::SlotComp] = 0.8f;
    const double g0 = gainAt(off, 1000.0), g1 = gainAt(on, 1000.0);
    INFO_("FX8i", "fxchain", "compressor Squash 0.8 on a -18 dBFS 1 kHz sine: gain change", g1 - g0, "dB");
    fx::Chain c; c.prepare(FS, 256); c.setParams(on);
    auto loud = sine(1000.0, -6.0, 48000), quiet = sine(1000.0, -30.0, 48000);
    auto l2 = loud, q2 = quiet;
    run(c, l2, 256);
    const double redLoud = rmsDb(loud, 24000, 48000) - rmsDb(l2, 24000, 48000);
    fx::Chain d; d.prepare(FS, 256); d.setParams(on);
    run(d, q2, 256);
    const double redQuiet = rmsDb(quiet, 24000, 48000) - rmsDb(q2, 24000, 48000);
    TRUE_("FX8a", "fxchain", "compressor: a loud sine is reduced more than a quiet one", redLoud > redQuiet + 3.0);
    TRUE_("FX8b", "fxchain", "compressor: the status reports gain reduction on the loud sine", c.status().reductionDb > 1.0f);
    fx::Params lim = flatOn(); lim.limiter = 1; lim.outDb = 12.f;
    fx::Chain e; e.prepare(FS, 256); e.setParams(lim);
    auto hot = sine(500.0, -2.0, 48000);
    run(e, hot, 256);
    int pk = 0;
    for (int i = 4000 * 2; i < int(hot.size()); ++i) pk = std::max(pk, std::abs(int(hot[size_t(i)])));
    const double ceil = 32768.0 * std::pow(10.0, fx::kCeilingDb / 20.0);
    MAX_("FX8c", "fxchain", "limiter on, +12 dB out gain on a -2 dBFS sine: peak vs ceiling (-1 dBFS) + 2 LSB", pk, ceil + 2.0, "LSB");
  }
  // FX9 everything on, every Tube mode, every preset: finite, in range, below the ceiling
  {
    bool ok = true; int worst = 0;
    for (int m = 0; m < eng::kTubeModes; ++m) {
      fx::Params p = flatOn(); p.limiter = 1; p.tubeMode = uint8_t(m);
      for (int s = 0; s < fx::kMods; ++s) { p.modOn[s] = 1; p.modAmt[s] = 0.9f; }
      p.outDb = 6.f; p.eq[0].gainDb = 9.f; p.eq[4].gainDb = 9.f;
      fx::Chain c; c.prepare(FS, 256); c.setParams(p);
      auto x = noise(48000, 1u + uint32_t(m), -1.0);
      run(c, x, 256);
      for (size_t i = 8000; i < x.size(); ++i) worst = std::max(worst, std::abs(int(x[i])));
    }
    const double ceil = 32768.0 * std::pow(10.0, fx::kCeilingDb / 20.0);
    MAX_("FX9a", "fxchain", "all stages on, +9 dB EQ, +6 dB out, every Tube mode, loud noise: peak vs ceiling + 2", worst, ceil + 2.0, "LSB");
    for (int pre = 0; pre < fx::kPresets; ++pre) {
      fx::Params p = flatOn(); p.limiter = 1; fx::applyPreset(p, pre); p.enabled = 1;
      fx::Params q = p;
      ok = ok && fx::sanitize(q) && std::memcmp(&p, &q, sizeof p) == 0;
      fx::Chain c; c.prepare(FS, 256); c.setParams(p);
      auto x = noise(24000, 77u + uint32_t(pre), -6.0);
      run(c, x, 256);
      (void)x;
    }
    TRUE_("FX9b", "fxchain", "every preset is valid as written (unchanged by sanitize) and renders", ok);
    fx::Params f = flatOn(); fx::applyPreset(f, 0); f.limiter = 0; f.enabled = 1;
    fx::Chain c; c.prepare(FS, 256); c.setParams(f);
    auto x = noise(24000, 3, -6.0), y = x;
    run(c, y, 256);
    TRUE_("FX9c", "fxchain", "preset Flat is transparent (limiter off, dither off)", [&] { fx::Params g = f; g.dither = 0; fx::Chain d; d.prepare(FS, 256); d.setParams(g); auto z = x; run(d, z, 256); return z == x; }());
  }
  // FX10 block-size independence and determinism, with dither on
  {
    fx::Params p = flatOn(); p.limiter = 1; p.dither = 1; fx::applyPreset(p, 5); p.enabled = 1; p.tubeMode = eng::TmAdaaDynamic;
    auto x = noise(96000, 21, -10.0);
    auto a = x, b = x, d = x;
    fx::Chain ca, cb, cd;
    for (fx::Chain* c : {&ca, &cb, &cd}) { c->prepare(FS, 256); c->setParams(p); }
    run(ca, a, 256); run(cb, b, 57); run(cd, d, 256);
    TRUE_("FX10a", "fxchain", "block-size independent: 256 vs 57 frames, bit-exact, everything on", a == b);
    TRUE_("FX10b", "fxchain", "deterministic: two instances bit-exact", a == d);
  }
  // FX11 parameters hammered while running
  {
    fx::Chain c; c.prepare(FS, 256);
    uint32_t seed = 12345;
    auto rnd = [&] { seed = seed * 1664525u + 1013904223u; return float(seed >> 8) / 16777216.f; };
    bool ok = true; int worst = 0;
    fx::Params p = flatOn(); p.limiter = 1; c.setParams(p);
    for (int k = 0; k < 400; ++k) {
      fx::Params q = fx::defaults(); q.enabled = rnd() > 0.1f; q.limiter = 1; q.dither = rnd() > 0.5f; q.governor = rnd() > 0.5f;
      for (int s = 0; s < fx::kMods; ++s) { q.modOn[s] = rnd() > 0.4f; q.modAmt[s] = rnd(); q.modSel[s] = uint8_t(rnd() * 5.f); }
      q.tubeMode = uint8_t(rnd() * float(eng::kTubeModes)); q.mono = rnd() > 0.8f;
      q.trimDb = (rnd() - 0.5f) * 30.f; q.outDb = (rnd() - 0.5f) * 30.f; q.width = rnd() * 2.f; q.crossfeed = rnd() * 0.5f;
      for (int b = 0; b < fx::kBands; ++b) { q.eq[b].hz = 20.f + rnd() * 17000.f; q.eq[b].gainDb = (rnd() - 0.5f) * 30.f; q.eq[b].q = 0.3f + rnd() * 3.f; }
      if (k % 50 == 7) q.magic = 3;  // an invalid block in the middle must be ignored
      c.setParams(q);
      auto x = noise(1200, 100u + uint32_t(k), -3.0);
      run(c, x, 256);
      for (size_t i = 0; i < x.size(); ++i) { worst = std::max(worst, std::abs(int(x[i]))); }
    }
    MAX_("FX11", "fxchain", "400 random parameter sets (and 8 invalid blocks) applied while running: peak vs limiter ceiling + 2, no crash", worst,
         32768.0 * std::pow(10.0, fx::kCeilingDb / 20.0) + 2.0, "LSB");
    (void)ok;
  }
  // FX12 on/off fade, then fully off means untouched again
  {
    fx::Chain c; c.prepare(FS, 256);
    fx::Params p = flatOn(); p.modOn[chr::CharRack::SlotTube] = 1; p.modAmt[chr::CharRack::SlotTube] = 0.9f; c.setParams(p);
    auto x = noise(4800, 4, -6.0); run(c, x, 256);
    p.enabled = 0; c.setParams(p);
    auto y = noise(4800, 5, -6.0); run(c, y, 256);
    auto z = noise(480, 6, -6.0), w = z;
    const bool did = c.processS16(w.data(), 480);
    TRUE_("FX12", "fxchain", "after switching off and 100 ms, the chain is idle and the buffer is untouched", !did && z == w);
  }
  // FX13 load guard
  {
    fx::Chain c; c.prepare(FS, 256);
    fx::Params p = flatOn(); p.governor = 1;
    for (int s = 0; s < fx::kMods; ++s) p.modOn[s] = 1;
    c.setParams(p);
    for (int i = 0; i < int(8.0 * FS / 256.0); ++i) c.endBlock(0.95 * 256.0 / FS, 256);
    const uint32_t lvl = c.status().shedLevel;
    TRUE_("FX13a", "fxchain", "sustained load 0.95: the guard sheds stages (Tape first)", lvl >= 1 && !c.effective(chr::CharRack::SlotTape));
    TRUE_("FX13b", "fxchain", "the user's choice is kept: the shed stage is still wanted", c.params().modOn[chr::CharRack::SlotTape] == 1);
    for (int i = 0; i < int(120.0 * FS / 256.0); ++i) c.endBlock(0.2 * 256.0 / FS, 256);
    TRUE_("FX13c", "fxchain", "load falls to 0.2: everything is restored", c.status().shedLevel == 0 && c.effective(chr::CharRack::SlotTape));
    fx::Chain d; d.prepare(FS, 256); p.governor = 0; d.setParams(p);
    for (int i = 0; i < int(10.0 * FS / 256.0); ++i) d.endBlock(1.5 * 256.0 / FS, 256);
    TRUE_("FX13d", "fxchain", "guard off: nothing is shed even at load 1.5", d.status().shedLevel == 0);
  }
  // FX14 CPU cost on this PC (informational)
  {
    fx::Params p = flatOn(); p.limiter = 1; fx::applyPreset(p, 5); p.enabled = 1; p.modOn[chr::CharRack::SlotTape] = 1; p.modOn[chr::CharRack::SlotIron] = 1;
    fx::Chain c; c.prepare(FS, 256); c.setParams(p);
    auto x = noise(48000 * 4, 8, -10.0);
    const auto t0 = std::chrono::steady_clock::now();
    run(c, x, 256);
    const double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    INFO_("FX14i", "fxchain", "PC time for 4 s of audio, every stage on (not a Vita number)", 100.0 * dt / 4.0, "% of real time");
    INFO_("FX14j", "fxchain", "predicted cost on the Vita at 444 MHz for that stage set (from the measured table, Tube cost estimated)", c.predictedPct(), "% of one core");
  }
}
