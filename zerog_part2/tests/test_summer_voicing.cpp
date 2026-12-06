// Tests for include/zerog/voicing.h: VC1-VC8.
#include <cmath>
#include <vector>
#include "harness.h"
#include "zerog/voicing.h"
using namespace zerog;
static double dbV(std::complex<double> c) { return 20.0 * std::log10(std::max(1e-12, std::abs(c))); }
static uint32_t gv = 777u;
static float rndV() { gv ^= gv << 13; gv ^= gv >> 17; gv ^= gv << 5; return float(gv >> 8) * (1.0f / 16777216.0f) * 2.f - 1.f; }
static voice::Voicing mk(const voice::Settings& s, double sr = 48000.0) { voice::Voicing v; v.prepare(sr); v.set(s); return v; }

void run_summer_voicing() {
  const double sr = 48000.0;
  // VC1 amount 0 and zero trims: bypass, bit-identical
  {
    voice::Settings s; s.amount = 0.f; voice::Voicing v = mk(s); std::vector<float> l(5000), r(5000), l0, r0; for (size_t i = 0; i < l.size(); ++i) { l[i] = 0.5f * rndV(); r[i] = 0.5f * rndV(); } l0 = l; r0 = r; v.process(l.data(), r.data(), l.size());
    bool same = true; for (size_t i = 0; i < l.size(); ++i) same = same && l[i] == l0[i] && r[i] == r0[i];
    TRUE_("VC1", "summer_voicing", "amount 0 and zero trims: bypassed and bit-identical", same && v.bypassed());
  }
  // VC2 the response at anchor frequencies matches the stated gains
  {
    voice::Settings s; s.amount = 0.f; s.lowDb = 4.f; s.midDb = -3.f; s.highDb = 5.f; voice::Voicing v = mk(s);
    NEAR_("VC2a", "summer_voicing", "low trim +4 dB: response at 20 Hz", dbV(v.response(20.0)), 4.0, 0.3, "dB");
    NEAR_("VC2b", "summer_voicing", "mid trim -3 dB: response at 2 kHz", dbV(v.response(2000.0)), -3.0, 0.15, "dB");
    NEAR_("VC2c", "summer_voicing", "high trim +5 dB: response at 20 kHz", dbV(v.response(20000.0)), 5.0, 0.4, "dB");
    voice::Settings d; d.amount = 1.f; voice::Voicing vd = mk(d);
    NEAR_("VC2d", "summer_voicing", "built-in shape at amount 1: +1.0 dB low (20 Hz)", dbV(vd.response(20.0)), 1.0, 0.1, "dB");
    NEAR_("VC2e", "summer_voicing", "built-in shape at amount 1: +0.8 dB bell centre (2 kHz)", dbV(vd.response(2000.0)), 0.8, 0.1, "dB");
    NEAR_("VC2f", "summer_voicing", "built-in shape at amount 1: +1.2 dB high (20 kHz)", dbV(vd.response(20000.0)), 1.2, 0.15, "dB");
  }
  // VC3 total gain never exceeds +-7.5 dB anywhere, at the extremes
  {
    double worst = 0; for (int lo : {-6, 6}) for (int mid : {-6, 6}) for (int hi : {-6, 6}) for (float am : {0.f, 1.f}) { voice::Settings s; s.amount = am; s.lowDb = float(lo); s.midDb = float(mid); s.highDb = float(hi); voice::Voicing v = mk(s); for (double f = 15.0; f < 20000.0; f *= 1.05) worst = std::max(worst, std::fabs(dbV(v.response(f)))); }
    MAX_("VC3", "summer_voicing", "largest gain over every extreme setting and frequency", worst, 7.5, "dB");
  }
  // VC4 each trim moves its own region
  {
    voice::Settings lo, hi; lo.amount = 0.f; lo.lowDb = 5.f; hi.amount = 0.f; hi.highDb = 5.f; voice::Voicing a = mk(lo), b = mk(hi);
    TRUE_("VC4", "summer_voicing", "low trim lifts 60 Hz far more than 10 kHz; high trim the reverse", dbV(a.response(60.0)) - dbV(a.response(10000.0)) > 3.0 && dbV(b.response(10000.0)) - dbV(b.response(60.0)) > 3.0);
  }
  // VC5 stable and sane at 44.1, 48, 96 kHz: impulse tail dies
  {
    bool ok = true; for (double rate : {44100.0, 48000.0, 96000.0}) { voice::Settings s; s.amount = 1.f; s.lowDb = 6.f; s.midDb = 6.f; s.highDb = 6.f; voice::Voicing v = mk(s, rate); std::vector<float> l(size_t(rate), 0.f), r(size_t(rate), 0.f); l[0] = r[0] = 1.f; v.process(l.data(), r.data(), l.size()); double tail = 0; for (size_t i = l.size() - 1000; i < l.size(); ++i) tail = std::max(tail, double(std::fabs(l[i]))); ok = ok && tail < 1e-6 && std::isfinite(l[100]); }
    TRUE_("VC5", "summer_voicing", "impulse response decays at 44.1, 48 and 96 kHz at the extreme setting", ok);
  }
  // VC6 a setting change makes no click
  {
    const size_t N = size_t(sr * 1.5), cut = size_t(sr * 0.75); std::vector<float> l(N), r(N); for (size_t i = 0; i < N; ++i) l[i] = r[i] = float(0.4 * std::sin(2 * 3.14159265358979323846 * 90.0 * double(i) / sr));
    voice::Settings s0; s0.amount = 0.f; voice::Voicing v = mk(s0); std::vector<float> a = l, b = r; v.process(a.data(), b.data(), cut); voice::Settings s1; s1.amount = 0.f; s1.lowDb = 6.f; v.set(s1); v.process(a.data() + cut, b.data() + cut, N - cut);
    double pre = 0, post = 0, trans = 0; for (size_t i = 1; i < N; ++i) { const double d = std::fabs(double(a[i]) - a[i - 1]); if (i < cut) pre = std::max(pre, d); else if (i > cut + 20000) post = std::max(post, d); else trans = std::max(trans, d); }
    MAX_("VC6", "summer_voicing", "largest sample step across a +6 dB change is within 1.5x the larger steady-state step", trans / std::max(pre, post), 1.5, "ratio");
  }
  // VC7 NaN input gives finite output; silence after noise leaves clean state (output exactly zero)
  {
    voice::Settings s; s.amount = 1.f; s.lowDb = 3.f; voice::Voicing v = mk(s); std::vector<float> l(4000, 0.2f), r(4000, 0.2f); l[10] = NAN; r[20] = INFINITY; v.process(l.data(), r.data(), l.size()); bool fin = true; for (size_t i = 0; i < l.size(); ++i) fin = fin && std::isfinite(l[i]) && std::isfinite(r[i]);
    std::vector<float> n(48000), m(48000); for (auto& x : n) x = 0.4f * rndV(); for (auto& x : m) x = 0.4f * rndV(); v.process(n.data(), m.data(), n.size()); std::vector<float> z(48000 * 3, 0.f), z2(48000 * 3, 0.f); v.process(z.data(), z2.data(), z.size());
    bool tiny = true; for (size_t i = z.size() - 100; i < z.size(); ++i) tiny = tiny && std::fabs(z[i]) < 1e-30f;
    TRUE_("VC7a", "summer_voicing", "NaN and Inf input give finite output", fin);
    TRUE_("VC7b", "summer_voicing", "3 s of silence after noise ends below 1e-30 (no denormal tail)", tiny);
  }
  // VC8 mid-only mode leaves a side-only signal untouched; mono input is shaped
  {
    voice::Settings s; s.amount = 0.f; s.lowDb = 6.f; s.onSide = false; voice::Voicing v = mk(s); const size_t N = 8000; std::vector<float> l(N), r(N), l0, r0; for (size_t i = 0; i < N; ++i) { l[i] = 0.3f * rndV(); r[i] = -l[i]; } l0 = l; r0 = r; v.process(l.data(), r.data(), N);
    double err = 0; for (size_t i = 0; i < N; ++i) err = std::max(err, std::fabs(double(l[i]) - l0[i])); 
    MAX_("VC8a", "summer_voicing", "mid-only: a side-only signal passes within float rounding", err, 1e-6, "FS");
    std::vector<float> a(N), b(N); for (size_t i = 0; i < N; ++i) { a[i] = b[i] = float(0.3 * std::sin(2 * 3.14159265358979323846 * 40.0 * double(i) / sr)); } voice::Voicing v2 = mk(s); v2.process(a.data(), b.data(), N);
    double rin = 0, rout = 0; for (size_t i = N / 2; i < N; ++i) { const double x = 0.3 * std::sin(2 * 3.14159265358979323846 * 40.0 * double(i) / sr); rin += x * x; rout += double(a[i]) * a[i]; }
    TRUE_("VC8b", "summer_voicing", "mid-only: a mono 40 Hz tone is boosted by about 6 dB", std::fabs(10 * std::log10(rout / rin) - 6.0) < 1.0);
  }
}
