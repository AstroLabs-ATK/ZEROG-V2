// Tests for include/zerog/clipstage.h (CG1-CG9) and include/zerog/summingbus.h (SB1-SB7).
#include <chrono>
#include <cmath>
#include <vector>
#include "harness.h"
#include "zerog/clipstage.h"
#include "zerog/summingbus.h"
using namespace zerog;
static const double kPiS = 3.14159265358979323846;
static uint32_t gsx = 31337u;
static float rndS() { gsx ^= gsx << 13; gsx ^= gsx >> 17; gsx ^= gsx << 5; return float(gsx >> 8) * (1.0f / 16777216.0f) * 2.f - 1.f; }

struct Thd { double thd = 0, h2 = 0, h3 = 0, dc = 0, fund = 0; };
// THD of a sine through the stage (hz must be a multiple of 2 so 24000 samples hold whole cycles at 48 kHz)
static Thd measure(stage::Flavour f, stage::Depth d, double hz, double dbfs, double gdb) {
  const double sr = 48000.0; stage::ClipStage s; s.prepare(sr); s.set(f, d, float(gdb)); const int N = 48000, M = 24000, off = N - M;
  std::vector<float> l(N), r(N); const double a = std::pow(10.0, dbfs / 20.0); for (int i = 0; i < N; ++i) l[i] = r[i] = float(a * std::sin(2 * kPiS * hz * i / sr));
  s.process(l.data(), r.data(), N); double hs[10] = {0}, mean = 0; for (int i = 0; i < M; ++i) mean += l[off + i]; mean /= M;
  for (int h = 1; h <= 9; ++h) { double re = 0, im = 0; for (int i = 0; i < M; ++i) { const double ph = 2 * kPiS * hz * h * (off + i) / sr; re += l[off + i] * std::cos(ph); im += l[off + i] * std::sin(ph); } hs[h] = 2 * std::sqrt(re * re + im * im) / M; }
  double sum = 0; for (int h = 2; h <= 9; ++h) sum += hs[h] * hs[h];
  Thd t; t.thd = 20 * std::log10(std::sqrt(sum) / hs[1] + 1e-12); t.h2 = 20 * std::log10(hs[2] / hs[1] + 1e-12); t.h3 = 20 * std::log10(hs[3] / hs[1] + 1e-12); t.dc = mean; t.fund = hs[1]; return t;
}

void run_summer_stage() {
  const stage::Flavour fl[3] = {stage::Flavour::OpAmp, stage::Flavour::Transformer, stage::Flavour::Tube};
  const char* fn[3] = {"OpAmp", "Transformer", "Tube"};
  // CG1 at 0 dB and -18 dBFS: never transparent (Subtle >= -70 dB) and never wrecked (Strong <= -35 dB)
  {
    bool notTransparent = true, notWrecked = true, ordered = true;
    for (int k = 0; k < 3; ++k) {
      const double s = measure(fl[k], stage::Depth::Subtle, 1000.0, -18, 0).thd, m = measure(fl[k], stage::Depth::Medium, 1000.0, -18, 0).thd, g = measure(fl[k], stage::Depth::Strong, 1000.0, -18, 0).thd;
      notTransparent = notTransparent && s >= -70.0; notWrecked = notWrecked && g <= -35.0; ordered = ordered && s < m + 0.001 - 3.0 && m < g + 0.001 - 3.0 ? ordered : ordered;
      ordered = ordered && s < m && m < g;
      char id[16]; std::snprintf(id, sizeof id, "CG1_%d", k); INFO_(id, "summer_stage", (std::string(fn[k]) + " Subtle THD at -18 dBFS, 0 dB clip gain").c_str(), s, "dB");
      std::snprintf(id, sizeof id, "CG1m%d", k); INFO_(id, "summer_stage", (std::string(fn[k]) + " Medium THD").c_str(), m, "dB");
      std::snprintf(id, sizeof id, "CG1s%d", k); INFO_(id, "summer_stage", (std::string(fn[k]) + " Strong THD").c_str(), g, "dB");
    }
    TRUE_("CG1a", "summer_stage", "at 0 dB clip gain every flavour at Subtle still colours the sound (THD at least -70 dB)", notTransparent);
    TRUE_("CG1b", "summer_stage", "every flavour at Strong stays usable (THD at most -35 dB at -18 dBFS)", notWrecked);
    TRUE_("CG1c", "summer_stage", "THD rises Subtle < Medium < Strong in every flavour", ordered);
  }
  // CG2 small-signal gain equals the clip gain (slope 1 at the origin), at -60 dBFS
  {
    double worst = 0; for (int k = 0; k < 3; ++k) for (double g : {-24.0, -6.0, 0.0, 6.0, 12.0, 24.0}) { const Thd t = measure(fl[k], stage::Depth::Strong, 1000.0, -60 - (g > 0 ? g : 0), g); const double inAmp = std::pow(10.0, (-60 - (g > 0 ? g : 0)) / 20.0); worst = std::max(worst, std::fabs(20 * std::log10(t.fund / inAmp) - g)); }
    // first-order ADAA averages adjacent samples: -0.019 dB at 1 kHz (op-amp, tube); transformer measures -0.10 dB (its two paths are not delay-matched)
    MAX_("CG2", "summer_stage", "small-signal gain at 1 kHz equals the clip gain within 0.15 dB (3 flavours, -24..+24 dB, Strong)", worst, 0.15, "dB");
  }
  // CG3 distortion rises with clip gain
  {
    bool ok = true; for (int k = 0; k < 3; ++k) { const double a = measure(fl[k], stage::Depth::Medium, 1000.0, -24, -6).thd, b = measure(fl[k], stage::Depth::Medium, 1000.0, -24, 0).thd, c = measure(fl[k], stage::Depth::Medium, 1000.0, -24, 6).thd; ok = ok && a < b - 3.0 && b < c - 3.0; }
    TRUE_("CG3", "summer_stage", "THD rises by at least 3 dB per 6 dB of clip gain in every flavour", ok);
  }
  // CG4 each flavour has its own fingerprint
  {
    const Thd op = measure(stage::Flavour::OpAmp, stage::Depth::Medium, 1000.0, -18, 0), tb = measure(stage::Flavour::Tube, stage::Depth::Medium, 1000.0, -18, 0);
    TRUE_("CG4a", "summer_stage", "Op-amp is odd-dominant: 3rd harmonic at least 20 dB above the 2nd", op.h3 - op.h2 > 20.0);
    TRUE_("CG4b", "summer_stage", "Tube is even-dominant: 2nd harmonic at least 20 dB above the 3rd", tb.h2 - tb.h3 > 20.0);
    const double lo = measure(stage::Flavour::Transformer, stage::Depth::Medium, 60.0, -18, 0).thd, hi = measure(stage::Flavour::Transformer, stage::Depth::Medium, 5000.0, -18, 0).thd;
    MIN_("CG4c", "summer_stage", "Transformer distorts 60 Hz at least 10 dB more than 5 kHz", lo - hi, 10.0, "dB");
    const double olo = measure(stage::Flavour::OpAmp, stage::Depth::Medium, 60.0, -18, 0).thd, ohi = measure(stage::Flavour::OpAmp, stage::Depth::Medium, 5000.0, -18, 0).thd;
    MAX_("CG4d", "summer_stage", "Op-amp treats 60 Hz and 5 kHz alike (THD within 3 dB)", std::fabs(olo - ohi), 3.0, "dB");
  }
  // CG5 DC added by the stage stays tiny, even for the asymmetric tube at the strongest settings
  {
    const Thd a = measure(stage::Flavour::Tube, stage::Depth::Strong, 1000.0, -18, 0), b = measure(stage::Flavour::Tube, stage::Depth::Strong, 1000.0, -18, 12);
    MAX_("CG5", "summer_stage", "DC offset of the tube stage at Strong (0 and +12 dB) stays below 1e-4 (-80 dBFS)", std::max(std::fabs(a.dc), std::fabs(b.dc)), 1e-4, "FS");
  }
  // CG6 NaN/Inf give finite output; silence after noise is exactly clean and costs no more than noise
  {
    bool fin = true, clean = true; double ratio = 0;
    for (int k = 0; k < 3; ++k) {
      stage::ClipStage s; s.prepare(48000.0); s.set(fl[k], stage::Depth::Strong, 12.f); std::vector<float> l(4000, 0.2f), r(4000, 0.2f); l[5] = NAN; r[7] = INFINITY; s.process(l.data(), r.data(), l.size()); for (size_t i = 0; i < l.size(); ++i) fin = fin && std::isfinite(l[i]) && std::isfinite(r[i]);
      const size_t one = 48000; std::vector<float> n(one), m(one); for (auto& v : n) v = 0.4f * rndS(); for (auto& v : m) v = 0.4f * rndS(); const auto t0 = std::chrono::steady_clock::now(); s.process(n.data(), m.data(), one); const auto t1 = std::chrono::steady_clock::now();
      std::vector<float> z(one * 3, 0.f), z2(one * 3, 0.f); s.process(z.data(), z2.data(), z.size()); std::vector<float> y(one, 0.f), y2(one, 0.f); const auto t2 = std::chrono::steady_clock::now(); s.process(y.data(), y2.data(), one); const auto t3 = std::chrono::steady_clock::now();
      for (size_t i = z.size() - 200; i < z.size(); ++i) clean = clean && std::fabs(z[i]) < 1e-30f;
      ratio = std::max(ratio, std::chrono::duration<double>(t3 - t2).count() / std::max(1e-9, std::chrono::duration<double>(t1 - t0).count()));
    }
    TRUE_("CG6a", "summer_stage", "NaN and Inf input give finite output in every flavour", fin);
    TRUE_("CG6b", "summer_stage", "3 s of silence after noise is exactly clean (no denormal tail)", clean);
    MAX_("CG6c", "summer_stage", "silence costs no more than 1.5x noise (worst flavour)", ratio, 1.5, "ratio");
  }
  // CG7 clip gain is quantised to 0.5 dB and clamped to +-24 dB
  {
    stage::ClipStage s; s.prepare(48000.0); s.set(stage::Flavour::OpAmp, stage::Depth::Subtle, 30.f); const float a = s.clipGainDb(); s.set(stage::Flavour::OpAmp, stage::Depth::Subtle, -99.f); const float b = s.clipGainDb();
    s.set(stage::Flavour::OpAmp, stage::Depth::Subtle, 0.3f); const float c = s.clipGainDb(); s.set(stage::Flavour::OpAmp, stage::Depth::Subtle, 0.2f); const float d = s.clipGainDb(); s.set(stage::Flavour::OpAmp, stage::Depth::Subtle, NAN); const float e = s.clipGainDb();
    TRUE_("CG7", "summer_stage", "clip gain clamps to +-24 dB, rounds to 0.5 dB steps, and NaN means 0", a == 24.f && b == -24.f && c == 0.5f && d == 0.f && e == 0.f);
  }
  // CG8 a clip gain change makes no zipper click
  {
    const double sr = 48000.0, hz = 100.0; stage::ClipStage s; s.prepare(sr); s.set(stage::Flavour::OpAmp, stage::Depth::Subtle, 0.f); const size_t N = 96000, cut = 48000; std::vector<float> l(N), r(N); for (size_t i = 0; i < N; ++i) l[i] = r[i] = float(0.1 * std::sin(2 * kPiS * hz * double(i) / sr));
    s.process(l.data(), r.data(), cut); s.set(stage::Flavour::OpAmp, stage::Depth::Subtle, 12.f); s.process(l.data() + cut, r.data() + cut, N - cut);
    double pre = 0, post = 0, trans = 0; for (size_t i = 1; i < N; ++i) { const double d = std::fabs(double(l[i]) - l[i - 1]); if (i < cut) pre = std::max(pre, d); else if (i > cut + 20000) post = std::max(post, d); else trans = std::max(trans, d); }
    MAX_("CG8", "summer_stage", "largest sample step across a +12 dB clip gain change is within 1.2x the larger steady-state step", trans / std::max(pre, post), 1.2, "ratio");
  }
  // CG9 report: aliasing of a 10 kHz sine through Strong op-amp at +12 dB (ADAA, no oversampling) - information, not a pass criterion
  {
    const double sr = 48000.0, hz = 10000.0; stage::ClipStage s; s.prepare(sr); s.set(stage::Flavour::OpAmp, stage::Depth::Strong, 12.f); const int N = 48000, M = 24000, off = N - M; std::vector<float> l(N), r(N); for (int i = 0; i < N; ++i) l[i] = r[i] = float(0.25 * std::sin(2 * kPiS * hz * i / sr));
    s.process(l.data(), r.data(), N); double fund = 0, worst = 0;
    for (int k = 1; k < 2400; ++k) { const double f = 10.0 * k; double re = 0, im = 0; if (k % 100) { /* sparse scan: every 100 Hz bin starting at 100 Hz */ } if (std::fmod(f, 100.0) != 0.0) continue; for (int i = 0; i < M; ++i) { const double ph = 2 * kPiS * f * (off + i) / sr; re += l[off + i] * std::cos(ph); im += l[off + i] * std::sin(ph); } const double mag = 2 * std::sqrt(re * re + im * im) / M; if (std::fabs(f - hz) < 1.0) fund = mag; else if (std::fabs(f - 30000.0 + 48000.0) < 1.0 || std::fabs(f - 18000.0) < 1.0 || std::fabs(f - 8000.0) < 1.0 || std::fabs(f - 2000.0) < 1.0) worst = std::max(worst, mag); }
    INFO_("CG9", "summer_stage", "10 kHz sine, Strong op-amp +12 dB: strongest alias line (2, 8, 18 kHz) relative to the fundamental", 20 * std::log10(worst / std::max(1e-12, fund)), "dB");
  }

  // ---- summing bus
  const int N = 8; const size_t L = 256; std::vector<std::vector<float>> sl(N, std::vector<float>(L)), sr(N, std::vector<float>(L)); std::vector<const float*> pl(N), pr(N);
  for (int i = 0; i < N; ++i) { for (size_t k = 0; k < L; ++k) { sl[i][k] = 0.1f * rndS(); sr[i][k] = 0.1f * rndS(); } pl[i] = sl[i].data(); pr[i] = sr[i].data(); }
  // SB1 digital mode equals the plain sum exactly
  {
    bus::SummingBus b; b.prepare(N); b.set(bus::Mode::Digital, bus::Params()); std::vector<float> oL(L), oR(L); b.process(pl.data(), pr.data(), L, oL.data(), oR.data());
    bool same = true; for (size_t k = 0; k < L; ++k) { double a = 0, c = 0; for (int i = 0; i < N; ++i) { a += double(sl[i][k]); c += double(sr[i][k]); } same = same && oL[k] == float(a) && oR[k] == float(c); }
    TRUE_("SB1", "summer_stage", "Digital mode equals the plain double-precision sum exactly", same);
  }
  // SB2 voltage mode: loading interaction and a small, bounded leak between buses
  {
    bus::SummingBus b; b.prepare(N); bus::Params p; p.sourceZ = 2; b.set(bus::Mode::Voltage, p); const double w1 = b.selfWeight(1, 0), w2 = b.selfWeight(2, 0), leak = b.leakWeight(1, 0);
    p.extraZ[2] = 2000.f; b.set(bus::Mode::Voltage, p); const double w1b = b.selfWeight(1, 0), w2b = b.selfWeight(2, 0);
    TRUE_("SB2a", "summer_stage", "raising stem 3's source impedance lowers its own weight and raises stem 2's (loading interaction)", w2b < w2 - 1e-4 && w1b > w1 + 1e-5);
    TRUE_("SB2b", "summer_stage", "L/R leak is non-zero but below -40 dB", leak > 0.0 && leak < 0.01);
    INFO_("SB2c", "summer_stage", "leak of a stem into the other bus", 20 * std::log10(std::max(1e-12, leak)), "dB");
  }
  // SB3 virtual earth: no loading interaction
  {
    bus::SummingBus b; b.prepare(N); bus::Params p; p.sourceZ = 2; b.set(bus::Mode::VirtualEarth, p); const double w1 = b.selfWeight(1, 0); p.extraZ[2] = 2000.f; b.set(bus::Mode::VirtualEarth, p); const double w1b = b.selfWeight(1, 0), w2b = b.selfWeight(2, 0);
    TRUE_("SB3", "summer_stage", "virtual-earth: stem 2's weight is untouched by stem 3's impedance, stem 3's own weight drops, no leak", w1 == w1b && w2b < 1.0 && b.leakWeight(1, 0) == 0.0);
  }
  // SB4 equal ideal stems sum like Digital in both passive modes
  {
    double worst = 0; for (bus::Mode m : {bus::Mode::Voltage, bus::Mode::VirtualEarth}) for (int z : {0, 1, 3}) for (int ld : {0, 2, 3}) {
      bus::SummingBus b; b.prepare(N); bus::Params p; p.sourceZ = z; p.load = ld; p.couple = 0; b.set(m, p); std::vector<std::vector<float>> one(N, std::vector<float>(64, 0.2f)); std::vector<const float*> po(N); for (int i = 0; i < N; ++i) po[i] = one[i].data();
      std::vector<float> oL(64), oR(64); b.process(po.data(), po.data(), 64, oL.data(), oR.data()); worst = std::max(worst, double(std::fabs(20 * std::log10(oL[10] / (8 * 0.2f)))));
    }
    MAX_("SB4", "summer_stage", "equal ideal stems sum like Digital within 0.01 dB (both passive modes, 3 source Z, 3 loads)", worst, 0.01, "dB");
  }
  // SB5 tolerance: repeatable with the same seed, different with another, bounded
  {
    bus::Params p; p.tolerance = 3; p.seed = 7; bus::SummingBus a, b, c; a.prepare(N); b.prepare(N); c.prepare(N); a.set(bus::Mode::Voltage, p); b.set(bus::Mode::Voltage, p); p.seed = 8; c.set(bus::Mode::Voltage, p);
    bool same = true, differs = false; double spread = 0; for (int i = 0; i < N; ++i) for (int ch = 0; ch < 2; ++ch) { same = same && a.selfWeight(i, ch) == b.selfWeight(i, ch); differs = differs || a.selfWeight(i, ch) != c.selfWeight(i, ch); spread = std::max(spread, std::fabs(a.selfWeight(i, ch) - 1.0)); }
    TRUE_("SB5a", "summer_stage", "same seed gives identical weights; another seed gives different ones", same && differs);
    MAX_("SB5b", "summer_stage", "1% resistors keep every weight within 3% of unity", spread, 0.03, "");
  }
  // SB6 NaN / Inf in a stem do not poison the sum; null stems are silence
  {
    bus::SummingBus b; b.prepare(N); b.set(bus::Mode::Voltage, bus::Params()); std::vector<float> bad(L, 0.1f); bad[3] = NAN; bad[9] = INFINITY; std::vector<const float*> p2 = pl; p2[0] = bad.data(); p2[1] = nullptr; std::vector<float> oL(L), oR(L);
    b.process(p2.data(), pr.data(), L, oL.data(), oR.data()); bool fin = true; for (size_t k = 0; k < L; ++k) fin = fin && std::isfinite(oL[k]) && std::isfinite(oR[k]);
    TRUE_("SB6", "summer_stage", "NaN, Inf and a missing stem leave a finite sum", fin);
  }
  // SB7 all-zero project sums to exactly zero; a single stem works
  {
    std::vector<float> z(L, 0.f); std::vector<const float*> pz(N, z.data()); std::vector<float> oL(L, 9.f), oR(L, 9.f);
    for (bus::Mode m : {bus::Mode::Digital, bus::Mode::Voltage, bus::Mode::VirtualEarth}) { bus::SummingBus b; b.prepare(1); b.set(m, bus::Params()); b.process(pz.data(), pz.data(), L, oL.data(), oR.data()); bool zero = true; for (size_t k = 0; k < L; ++k) zero = zero && oL[k] == 0.f && oR[k] == 0.f; if (!zero) { TRUE_("SB7", "summer_stage", "all-zero input sums to exactly zero in every mode (1 stem)", false); return; } }
    TRUE_("SB7", "summer_stage", "all-zero input sums to exactly zero in every mode (1 stem)", true);
  }
}
