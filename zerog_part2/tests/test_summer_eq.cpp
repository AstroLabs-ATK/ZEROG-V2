// Tests for include/zerog/passiveeq.h: PE1-PE11.
#include <chrono>
#include <cmath>
#include <complex>
#include <vector>
#include "harness.h"
#include "zerog/passiveeq.h"
using namespace zerog;
using C = std::complex<double>;
static const double kPiE = 3.14159265358979323846;
static double warpE(double f, double sr) { return sr / kPiE * std::tan(kPiE * f / sr); }
static double dbOf(C c) { return 20.0 * std::log10(std::max(1e-12, std::abs(c))); }
static uint32_t gse = 4242u;
static float rndE() { gse ^= gse << 13; gse ^= gse >> 17; gse ^= gse << 5; return float(gse >> 8) * (1.0f / 16777216.0f) * 2.f - 1.f; }

static eq::PassiveEq make(const eq::Settings& s, double sr = 48000.0) { eq::PassiveEq e; e.prepare(sr); e.set(s); return e; }

void run_summer_eq() {
  const double sr = 48000.0;
  // PE1 every detent of every table builds a stable system (each table entry used at least once)
  {
    int built = 0, stable = 0, total = 0;
    auto chk = [&](const eq::detail::Built& b) { ++total; if (!b.active) { ++built; ++stable; return; } circ::System s = circ::System::build(b.net, sr); if (s.ok()) { ++built; if (s.stable()) ++stable; } };
    for (int b = 0; b < eq::kDepths; ++b) for (int a = 0; a < eq::kDepths; ++a) for (int c = 0; c < eq::kLowCorners; ++c) { eq::Set s; s.lowBoost = b; s.lowAtten = a; s.lowCorner = c; chk(eq::lfBlock(s)); }
    for (int bo = 0; bo < eq::kDepths; ++bo) for (int at = 0; at < eq::kDepths; ++at) for (int c1 = 0; c1 < eq::kHiBoostCorners; ++c1) for (int c2 = 0; c2 < eq::kHiAttenCorners; ++c2) { eq::Set s; s.hiBoost = bo; s.hiAtten = at; s.hiBoostCorner = c1; s.hiAttenCorner = c2; chk(eq::hfBlock(s)); }
    for (int f = 0; f < eq::kBellAFreqs; ++f) for (int q = 0; q < eq::kBellQs; ++q) { eq::Set s; s.aFreq = f; s.aBw = q; s.aBoost = 5; s.aCut = 5; chk(eq::bellA(s)); s.aCut = 0; chk(eq::bellA(s)); s.aBoost = 0; s.aCut = 7; chk(eq::bellA(s)); }
    for (int f = 0; f < eq::kBellBFreqs; ++f) for (int q = 0; q < eq::kBellQs; ++q) { eq::Set s; s.bFreq = f; s.bBw = q; s.bBoost = 5; s.bCut = 5; chk(eq::bellB(s)); s.bCut = 0; chk(eq::bellB(s)); s.bBoost = 0; s.bCut = 7; chk(eq::bellB(s)); }
    for (int d = 0; d < eq::kDepths; ++d) for (int g = 0; g < eq::kDepths; g += 5) { eq::Set s; s.aFreq = 4; s.aBoost = d; s.aCut = g; chk(eq::bellA(s)); s.bFreq = 7; s.bBoost = d; s.bCut = g; chk(eq::bellB(s)); }
    for (int h = 0; h < eq::kHpfs; ++h) { eq::Set s; s.hpf = h; chk(eq::hpfBlock(s)); }
    for (int h = 0; h < eq::kLpfs; ++h) { eq::Set s; s.lpf = h; chk(eq::lpfBlock(s)); }
    TRUE_("PE1a", "summer_eq", "every table entry of every section builds", built == total);
    TRUE_("PE1b", "summer_eq", "every built section is stable", stable == total);
    INFO_("PE1c", "summer_eq", "number of section builds checked", total, "count");
  }
  // PE2 the built discrete response equals the exact analytic response of the same netlist at the warped frequency
  {
    double worst = 0; int n = 0;
    auto chk = [&](const eq::detail::Built& b) { if (!b.active) return; circ::System s = circ::System::build(b.net, sr); for (double f : {40.0, 200.0, 1000.0, 5000.0, 12000.0}) { const C a = circ::analytic(b.net, warpE(f, sr)), d = s.response(f); worst = std::max(worst, std::abs(d - a) / std::max(1e-9, std::abs(a))); } ++n; };
    eq::Set s; s.lowBoost = 6; s.lowAtten = 4; s.lowCorner = 2; chk(eq::lfBlock(s));
    s = eq::Set(); s.hiBoost = 5; s.hiAtten = 3; s.hiBoostCorner = 4; chk(eq::hfBlock(s));
    s = eq::Set(); s.aBoost = 6; s.aCut = 4; s.aFreq = 4; s.aBw = 3; chk(eq::bellA(s));
    s = eq::Set(); s.bBoost = 4; s.bFreq = 5; chk(eq::bellB(s));
    s = eq::Set(); s.hpf = 3; chk(eq::hpfBlock(s)); s = eq::Set(); s.lpf = 2; chk(eq::lpfBlock(s));
    MAX_("PE2", "summer_eq", "discrete response equals exact analytic response at the warped frequency (6 sections, max relative error)", worst, 1e-6, "");
  }
  // PE9 the stated depth is met: low boost 6 dB at corner 60 Hz gives about +6 dB at 20 Hz and 0 dB at the 1 kHz pivot
  {
    eq::Settings s; s.a.lowBoost = 6; s.a.lowCorner = 2; eq::PassiveEq e = make(s);
    NEAR_("PE9a", "summer_eq", "low boost 6 dB: response at 20 Hz", dbOf(e.response(20.0)), 6.0, 1.5, "dB");
    NEAR_("PE9b", "summer_eq", "low boost 6 dB: response at the 1 kHz pivot", dbOf(e.response(1000.0)), 0.0, 0.01, "dB");
    eq::Settings t; t.a.lowAtten = 5; t.a.lowCorner = 2; eq::PassiveEq e2 = make(t);
    NEAR_("PE9c", "summer_eq", "low atten 5 dB: response at 20 Hz", dbOf(e2.response(20.0)), -5.0, 1.5, "dB");
    eq::Settings u; u.a.aBoost = 6; u.a.aFreq = 4; u.a.aBw = 2; eq::PassiveEq e3 = make(u);
    NEAR_("PE9d", "summer_eq", "bell boost 6 dB at 100 Hz: response at the centre", dbOf(e3.response(100.0)), 6.0, 0.7, "dB");
    eq::Settings v; v.a.bCut = 5; v.a.bFreq = 5; v.a.bBw = 2; eq::PassiveEq e4 = make(v);
    NEAR_("PE9e", "summer_eq", "bell cut 5 dB at 2 kHz: response at the centre", dbOf(e4.response(2000.0)), -5.0, 0.7, "dB");
    eq::Settings w; w.a.hiBoost = 6; w.a.hiBoostCorner = 3; eq::PassiveEq e5 = make(w);
    NEAR_("PE9f", "summer_eq", "high boost 6 dB at 8 kHz corner: response at 16 kHz", dbOf(e5.response(16000.0)), 6.0, 1.5, "dB");
  }
  // PE3 boost and atten set together interact: not the dB sum of the single curves, and they give lift below the corner with a dip above it
  {
    eq::Settings b, a, both; b.a.lowBoost = 6; b.a.lowCorner = 2; a.a.lowAtten = 4; a.a.lowCorner = 2; both.a.lowBoost = 6; both.a.lowAtten = 4; both.a.lowCorner = 2;
    eq::PassiveEq eb = make(b), ea = make(a), eboth = make(both); double worst = 0, dip = 99;
    for (double f = 20.0; f < 2000.0; f *= 1.1) { const double sum = dbOf(eb.response(f)) + dbOf(ea.response(f)), got = dbOf(eboth.response(f)); worst = std::max(worst, std::fabs(got - sum)); if (f >= 80.0 && f <= 400.0) dip = std::min(dip, got); }
    MIN_("PE3a", "summer_eq", "boost+atten at the same corner differs from the dB sum of the two by at least 0.5 dB somewhere", worst, 0.5, "dB");
    MIN_("PE3b", "summer_eq", "boost 6 + atten 4: lift of at least +0.5 dB at 20 Hz (net about +2)", dbOf(eboth.response(20.0)), 0.5, "dB");
    MAX_("PE3c", "summer_eq", "boost 6 + atten 4: a dip of at least 0.4 dB somewhere between 80 and 400 Hz (first-order shelves: gentle, measured -0.63 dB)", dip, -0.4, "dB");
    eq::Settings same; same.a.lowBoost = 6; same.a.lowAtten = 6; same.a.lowCorner = 2; eq::PassiveEq es = make(same);
    INFO_("PE3d", "summer_eq", "equal boost and atten 6 dB: response at 20 Hz", dbOf(es.response(20.0)), "dB");
    INFO_("PE3e", "summer_eq", "equal boost and atten 6 dB: response at 150 Hz", dbOf(es.response(150.0)), "dB");
  }
  // PE4 everything at zero: bit-identical output, unity response
  {
    eq::PassiveEq e = make(eq::Settings()); std::vector<float> l(4000), r(4000), l0, r0; for (size_t i = 0; i < l.size(); ++i) { l[i] = 0.5f * rndE(); r[i] = 0.5f * rndE(); } l0 = l; r0 = r; e.process(l.data(), r.data(), l.size());
    bool same = true; for (size_t i = 0; i < l.size(); ++i) same = same && l[i] == l0[i] && r[i] == r0[i];
    TRUE_("PE4a", "summer_eq", "all sections at zero: output bit-identical to input", same);
    NEAR_("PE4b", "summer_eq", "all sections at zero: response is unity", dbOf(e.response(1234.0)), 0.0, 0.01, "dB");
  }
  // PE5 a detent change makes no click: largest sample step stays within 1.5x the steady-state steps before and after
  {
    const double f = 100.0; eq::Settings s0, s1; s1.a.lowBoost = 10; s1.a.lowCorner = 3; eq::PassiveEq e = make(s0);
    const size_t N = size_t(sr * 1.5), cut = size_t(sr * 0.75); std::vector<float> l(N), r(N); for (size_t i = 0; i < N; ++i) l[i] = r[i] = float(0.4 * std::sin(2 * kPiE * f * double(i) / sr));
    std::vector<float> yl = l, yr = r; e.process(yl.data(), yr.data(), cut); e.set(s1); e.process(yl.data() + cut, yr.data() + cut, N - cut);
    double pre = 0, post = 0, trans = 0; for (size_t i = 1; i < N; ++i) { const double d = std::fabs(double(yl[i]) - double(yl[i - 1])); if (i < cut) pre = std::max(pre, d); else if (i > cut + 20000) post = std::max(post, d); else trans = std::max(trans, d); }
    MAX_("PE5", "summer_eq", "largest sample step across a 10 dB detent change is within 1.5x the larger steady-state step", trans / std::max(pre, post), 1.5, "ratio");
  }
  // PE6 mid/side: a mono signal sees only the mid settings; a side-only signal sees only the side settings
  {
    eq::Settings s; s.midSide = true; s.a.lowBoost = 5; s.a.hiBoost = 4; s.b.lowBoost = 9; s.b.aBoost = 7; s.b.lpf = 2; eq::Settings s0 = s; s0.b = eq::Set();
    eq::PassiveEq e = make(s), e0 = make(s0); const size_t N = 20000; std::vector<float> l(N), r(N), l2(N), r2(N);
    for (size_t i = 0; i < N; ++i) { l[i] = r[i] = 0.3f * rndE(); l2[i] = l[i]; r2[i] = r[i]; }
    std::vector<float> a = l, b = r, c = l2, d = r2; e.process(a.data(), b.data(), N); e0.process(c.data(), d.data(), N);
    bool same = true, mono = true; for (size_t i = 0; i < N; ++i) { same = same && a[i] == c[i] && b[i] == d[i]; mono = mono && a[i] == b[i]; }
    TRUE_("PE6a", "summer_eq", "mono input: different side settings change nothing (bit-identical) and the output stays mono", same && mono);
    eq::Settings t; t.midSide = true; t.a.lowBoost = 9; t.b.lowBoost = 0; eq::PassiveEq e2 = make(t); eq::Settings t0 = t; t0.a = eq::Set(); eq::PassiveEq e3 = make(t0);
    std::vector<float> p(N), q(N), p2(N), q2(N); for (size_t i = 0; i < N; ++i) { p[i] = 0.3f * rndE(); q[i] = -p[i]; p2[i] = p[i]; q2[i] = q[i]; }
    e2.process(p.data(), q.data(), N); e3.process(p2.data(), q2.data(), N); bool side = true; for (size_t i = 0; i < N; ++i) side = side && p[i] == p2[i] && q[i] == q2[i];
    TRUE_("PE6b", "summer_eq", "side-only input: different mid settings change nothing (bit-identical)", side);
  }
  // PE7 NaN, Inf and huge input give finite output; the filter state recovers
  {
    eq::Settings s; s.a.lowBoost = 6; s.a.aBoost = 4; s.a.lpf = 3; eq::PassiveEq e = make(s); std::vector<float> l(3000, 0.2f), r(3000, 0.2f); l[100] = NAN; r[200] = INFINITY; l[300] = 1e30f;
    e.process(l.data(), r.data(), l.size()); bool fin = true; for (size_t i = 0; i < l.size(); ++i) fin = fin && std::isfinite(l[i]) && std::isfinite(r[i]);
    TRUE_("PE7", "summer_eq", "NaN, Inf and 1e30 in the input give finite output", fin);
  }
  // PE8 silence after noise: states clean (no denormals) and no more costly than noise
  {
    eq::Settings s; s.a.lowBoost = 6; s.a.lowAtten = 3; s.a.aBoost = 4; s.a.aCut = 2; s.a.bBoost = 3; s.a.hiBoost = 5; s.a.hpf = 2; s.a.lpf = 3; eq::PassiveEq e = make(s);
    const size_t one = size_t(sr); std::vector<float> n(one), m(one); for (auto& v : n) v = 0.4f * rndE(); for (auto& v : m) v = 0.4f * rndE(); std::vector<float> z(one, 0.f), z2(one, 0.f);
    const auto t0 = std::chrono::steady_clock::now(); e.process(n.data(), m.data(), n.size()); const auto t1 = std::chrono::steady_clock::now();
    for (int k = 0; k < 6; ++k) { std::fill(z.begin(), z.end(), 0.f); std::fill(z2.begin(), z2.end(), 0.f); e.process(z.data(), z2.data(), z.size()); }
    const auto t2 = std::chrono::steady_clock::now(); std::fill(z.begin(), z.end(), 0.f); std::fill(z2.begin(), z2.end(), 0.f); e.process(z.data(), z2.data(), z.size()); const auto t3 = std::chrono::steady_clock::now();
    const double noiseT = std::chrono::duration<double>(t1 - t0).count(), silT = std::chrono::duration<double>(t3 - t2).count();
    TRUE_("PE8a", "summer_eq", "after 6 s of silence every filter state is exactly clean", e.statesClean());
    INFO_("PE8b", "summer_eq", "time for 1 s of silence relative to 1 s of noise (after 6 s of silence)", silT / std::max(1e-9, noiseT), "ratio");
    MAX_("PE8c", "summer_eq", "silence costs no more than 1.5x noise", silT / std::max(1e-9, noiseT), 1.5, "ratio");
  }
  // PE10 an unchanged set() rebuilds nothing; a change rebuilds only the sections that changed
  {
    eq::Settings s; s.a.lowBoost = 3; eq::PassiveEq e = make(s); const int b0 = e.builds(); e.set(s); e.set(s); const int b1 = e.builds();
    s.a.aBoost = 4; e.set(s); const int b2 = e.builds();
    TRUE_("PE10", "summer_eq", "same settings rebuild nothing; one changed section rebuilds exactly that block, once per channel (2)", b1 == b0 && b2 - b1 == 2);
  }
  // PE11 the tube make-up option changes the output a little, stays finite and keeps the level near the clean one
  {
    eq::Settings s; s.a.lowBoost = 6; eq::Settings st = s; st.makeup = eq::Makeup::Tube; eq::PassiveEq c = make(s), t = make(st);
    const size_t N = 48000; std::vector<float> a(N), b(N), a2(N), b2(N); for (size_t i = 0; i < N; ++i) { a[i] = b[i] = float(0.25 * std::sin(2 * kPiE * 220.0 * double(i) / sr)); a2[i] = a[i]; b2[i] = b[i]; }
    c.process(a.data(), b.data(), N); t.process(a2.data(), b2.data(), N); double rc = 0, rt = 0, diff = 0; bool fin = true;
    for (size_t i = N / 2; i < N; ++i) { rc += double(a[i]) * a[i]; rt += double(a2[i]) * a2[i]; diff += std::fabs(double(a[i]) - a2[i]); fin = fin && std::isfinite(a2[i]); }
    TRUE_("PE11a", "summer_eq", "tube make-up output is finite and differs from clean", fin && diff > 1e-3);
    NEAR_("PE11b", "summer_eq", "tube make-up keeps the level within 2 dB of clean at -12 dBFS", 10 * std::log10(rt / rc), 0.0, 2.0, "dB");
  }
}
