#include <cstdio>
#include "harness.h"
#include "zerog/charrack.h"

using namespace zerog;
using namespace zerog::chr;

static const double FS = 48000.0;

static std::vector<float> sineK(size_t n, double hz, float amp) {
  std::vector<float> v(n);
  for (size_t i = 0; i < n; ++i) v[i] = amp * float(std::sin(2.0 * M_PI * hz * double(i) / FS));
  return v;
}
static std::vector<float> noiseK(size_t n, uint64_t seed, float amp = 0.5f) {
  Rng r(seed);
  std::vector<float> v(n);
  for (auto& x : v) x = (r.uniform() * 2.f - 1.f) * amp;
  return v;
}
template <class M>
static std::vector<float> runK(M& m, const std::vector<float>& in) {
  std::vector<float> out(in.size());
  for (size_t i = 0; i < in.size(); ++i) {
    float l = in[i], r = in[i];
    m.process(l, r);
    out[i] = l;
  }
  return out;
}
static double rmsK(const std::vector<float>& v, size_t a = 0) {
  double s = 0;
  for (size_t i = a; i < v.size(); ++i) s += double(v[i]) * v[i];
  return std::sqrt(s / double(v.size() - a));
}
static double dbK(double x) { return 20.0 * std::log10(std::max(x, 1e-12)); }
static bool sameK(const std::vector<float>& a, const std::vector<float>& b) { return a == b; }
// level of the harmonic h of f0 relative to the fundamental (dBc), from a windowed FFT of the last M samples
static double harmonicDbc(const std::vector<float>& y, double f0, int h) {
  const size_t M = 1 << 15;
  std::vector<std::complex<double>> a(M);
  const size_t off = y.size() - M;
  for (size_t i = 0; i < M; ++i) a[i] = double(y[off + i]) * (0.5 - 0.5 * std::cos(2 * M_PI * double(i) / double(M)));
  fft(a);
  auto bin = [&](double hz) {
    const double kf = hz * double(M) / FS;
    const size_t k = size_t(std::lround(kf));
    double m = 0;
    for (size_t j = k - 3; j <= k + 3 && j < M / 2; ++j) m = std::max(m, std::abs(a[j]));
    return m;
  };
  return dbK(bin(f0 * h) / bin(f0));
}
static double lineDbc(const std::vector<float>& y, double fLine, double fRef) {
  const size_t M = 1 << 15;
  std::vector<std::complex<double>> a(M);
  const size_t off = y.size() - M;
  for (size_t i = 0; i < M; ++i) a[i] = double(y[off + i]) * (0.5 - 0.5 * std::cos(2 * M_PI * double(i) / double(M)));
  fft(a);
  auto bin = [&](double hz) {
    const size_t k = size_t(std::lround(hz * double(M) / FS));
    double m = 0;
    for (size_t j = k - 3; j <= k + 3 && j < M / 2; ++j) m = std::max(m, std::abs(a[j]));
    return m;
  };
  return dbK(bin(fLine) / bin(fRef));
}
// steady-state gain of a module for a tone, in dB
template <class M>
static double toneDb(M& m, double hz, float amp, size_t n = 192000) {
  auto in = sineK(n, hz, amp);
  auto out = runK(m, in);
  return dbK(rmsK(out, n / 2) / rmsK(in, n / 2));
}

void run_charrack() {
  // ---------------- Tube
  {
    Tube t;
    t.prepare(FS);
    t.setAmount(1.f);
    auto in = noiseK(30000, 1);
    TRUE_("KT1", "tube", "disabled: bit-exact", sameK(runK(t, in), in));
    Tube z;
    z.prepare(FS);
    z.setAmount(0.f);
    z.setEnabled(true);
    NEAR_("KT2a", "tube", "amount 0: 1 kHz level unchanged", toneDb(z, 1000, 0.25f), 0.0, 0.05, "dB");
    auto y = runK(z, sineK(96000, 1000, 0.25f));
    MAX_("KT2b", "tube", "amount 0: 3rd harmonic below -90 dBc (the all-pass half-bands are flat)", harmonicDbc(y, 1000, 3), -90.0, "dBc");
  }
  {
    static const char* names[5] = {"Nova", "Saturn", "Ollie", "Jellybean", "Honeybun"};
    double h2[5], h3[5];
    for (int c = 0; c < 5; ++c) {
      Tube t;
      t.prepare(FS);
      t.setColor(c);
      t.setAmount(1.f);
      t.setEnabled(true);
      auto y = runK(t, sineK(96000 + 20000, 1000, 0.25f));
      h2[c] = harmonicDbc(y, 1000, 2);
      h3[c] = harmonicDbc(y, 1000, 3);
      double thd = 0;
      for (int h = 2; h <= 8; ++h) thd += std::pow(10.0, harmonicDbc(y, 1000, h) / 10.0);
      thd = std::sqrt(thd) * 100.0;
      char id[16], nm[96];
      std::snprintf(id, sizeof id, "KT3%c", 'a' + c);
      std::snprintf(nm, sizeof nm, "%s at amount 1, -12 dBFS 1 kHz: THD (OlliEQ says 5 %%)", names[c]);
      NEAR_(id, "tube", nm, thd, 5.0, 2.0, "%");
      std::snprintf(id, sizeof id, "KT3%ci", 'a' + c);
      std::snprintf(nm, sizeof nm, "%s: 2nd / 3rd harmonic (dBc)", names[c]);
      INFO_(id, "tube", nm, h2[c], "dBc");
    }
    for (int c = 0; c < 5; ++c) {
      char id[16], nm[96];
      std::snprintf(id, sizeof id, "KT4%c", 'a' + c);
      std::snprintf(nm, sizeof nm, "%s: 3rd harmonic minus 2nd (dB)", names[c]);
      INFO_(id, "tube", nm, h3[c] - h2[c], "dB");
    }
    MAX_("KT4f", "tube", "Honeybun (12AU7) is a 2nd-harmonic colour: 3rd at least 10 dB below the 2nd", h3[4] - h2[4], -10.0, "dB");
    TRUE_("KT4g", "tube", "the colours differ: spread of the 3rd-minus-2nd values is over 6 dB",
          (*std::max_element(h3, h3 + 5) - *std::min_element(h3, h3 + 5)) > 0 &&
              ([&] { double mn = 1e9, mx = -1e9; for (int c = 0; c < 5; ++c) { mn = std::min(mn, h3[c] - h2[c]); mx = std::max(mx, h3[c] - h2[c]); } return mx - mn > 6.0; })());
    Tube a;
    a.prepare(FS);
    a.setAmount(1.f);
    a.setColor(3);
    a.setOversample(4);
    a.setEnabled(true);
    auto y = runK(a, sineK(120000, 9000, 0.25f));
    INFO_("KT5i", "tube", "9 kHz, amount 1: 21 kHz line (the 3rd harmonic folds back from 27 kHz) in dBc", lineDbc(y, 21000, 9000), "dBc");
    MAX_("KT5", "tube", "folded 21 kHz line is below -60 dBc (4x oversampled)", lineDbc(y, 21000, 9000), -60.0, "dBc");
    for (int os : {1, 2}) {
      Tube q;
      q.prepare(FS);
      q.setAmount(1.f);
      q.setColor(3);
      q.setOversample(os);
      q.setEnabled(true);
      auto yq = runK(q, sineK(120000, 9000, 0.25f));
      const double fold = lineDbc(yq, 21000, 9000);
      if (os == 2) MAX_("KT5b", "tube", "2x (default): folded 21 kHz line below -60 dBc", fold, -60.0, "dBc");
      else INFO_("KT5c", "tube", "1x (no oversampling): folded 21 kHz line in dBc", fold, "dBc");
    }
    double mean = 0;
    auto yd = runK(a, sineK(96000, 220, 0.25f));
    for (size_t i = 48000; i < yd.size(); ++i) mean += yd[i];
    MAX_("KT6", "tube", "no DC offset from the even harmonics (Jellybean, amount 1)", std::fabs(mean / 48000.0), 2e-3, "abs");
  }

  // ---------------- Comp
  {
    Comp c;
    c.prepare(FS);
    c.setAmount(1.f);
    auto in = noiseK(30000, 3);
    TRUE_("KC1", "comp", "disabled: bit-exact", sameK(runK(c, in), in));
    Comp z;
    z.prepare(FS);
    z.setAmount(0.f);
    z.setEnabled(true);
    NEAR_("KC2", "comp", "amount 0: a -6 dBFS 1 kHz sine passes at 0 dB", toneDb(z, 1000, 0.5f), 0.0, 0.2, "dB");
    static const char* nm[3] = {"Glue 2:1", "Punch 4:1", "Squash 8:1"};
    for (int ch = 0; ch < 3; ++ch) {
      Comp k;
      k.prepare(FS);
      k.setCharacter(ch);
      k.setAmount(1.f);
      k.setEnabled(true);
      const double over = 20.0, ratio = k.ratio();
      const double want = -over * (1.0 - 1.0 / ratio) + k.makeupDb();
      char id[16], name[96];
      std::snprintf(id, sizeof id, "KC3%c", 'a' + ch);
      std::snprintf(name, sizeof name, "%s amount 1: net gain for a -10 dBFS sine (reduction minus makeup)", nm[ch]);
      NEAR_(id, "comp", name, toneDb(k, 1000, 0.316f, 288000), want, 0.7, "dB");
    }
    Comp q;
    q.prepare(FS);
    q.setAmount(1.f);
    q.setEnabled(true);
    auto y = runK(q, sineK(192000, 100, 0.3f));
    INFO_("KC4i", "comp", "100 Hz, Glue amount 1: 3rd harmonic", harmonicDbc(y, 100, 3), "dBc");
    MAX_("KC4", "comp", "steady 100 Hz tone stays clean: 3rd harmonic below -60 dBc", harmonicDbc(y, 100, 3), -60.0, "dBc");
  }

  // ---------------- Leveler
  {
    Leveler L;
    L.prepare(FS);
    L.setAmount(1.f);
    auto in = noiseK(30000, 3);
    TRUE_("KL1", "leveler", "disabled: bit-exact", sameK(runK(L, in), in));
    Leveler s;
    s.prepare(FS);
    s.setAmount(1.f);
    s.setEnabled(true);
    NEAR_("KL2", "leveler", "amount 1, -6 dBFS 1 kHz held 30 s: net gain (3:1 above -30: -16 dB, makeup +5.3)", toneDb(s, 1000, 0.5f, size_t(FS * 30)), -10.7, 1.0, "dB");
    auto grAfter = [&](double burstSec, double releaseSec) {
      Leveler l;
      l.prepare(FS);
      l.setAmount(1.f);
      l.setEnabled(true);
      const size_t nb = size_t(FS * burstSec), nr = size_t(FS * releaseSec);
      auto tone = sineK(nb, 1000, 0.5f);
      double peak = 0;
      for (size_t i = 0; i < nb; ++i) {
        float a = tone[i], b = tone[i];
        l.process(a, b);
        peak = std::max(peak, l.reductionDb());
      }
      for (size_t i = 0; i < nr; ++i) {
        float a = 0, b = 0;
        l.process(a, b);
      }
      return l.reductionDb() / peak;
    };
    const double shortLeft = grAfter(0.1, 0.5), longLeft = grAfter(10.0, 0.5);
    INFO_("KL3i", "leveler", "fraction of reduction left after 0.5 s: 0.1 s burst", shortLeft, "fraction");
    INFO_("KL3j", "leveler", "fraction of reduction left after 0.5 s: 10 s burst", longLeft, "fraction");
    MAX_("KL3a", "leveler", "a 0.1 s burst is almost gone after 0.5 s", shortLeft, 0.10, "fraction");
    MIN_("KL3b", "leveler", "a 10 s burst still holds most of its reduction after 0.5 s (slow tail)", longLeft, 0.5, "fraction");
    // time to half release after a 0.5 s burst
    {
      Leveler l;
      l.prepare(FS);
      l.setAmount(1.f);
      l.setEnabled(true);
      auto tone = sineK(size_t(FS * 0.5), 1000, 0.5f);
      for (size_t i = 0; i < tone.size(); ++i) {
        float a = tone[i], b = tone[i];
        l.process(a, b);
      }
      const double g0 = l.reductionDb();
      size_t n = 0;
      while (l.reductionDb() > 0.5 * g0 && n < size_t(FS * 3)) {
        float a = 0, b = 0;
        l.process(a, b);
        ++n;
      }
      INFO_("KL4i", "leveler", "reduction at the end of the 0.5 s burst", g0, "dB");
      NEAR_("KL4", "leveler", "time to half release after a 0.5 s burst (LA-2A: about 60 ms)", double(n) / FS * 1000.0, 60.0, 35.0, "ms");
    }
    Leveler q;
    q.prepare(FS);
    q.setAmount(0.6f);
    q.setEnabled(true);
    auto y = runK(q, sineK(240000, 100, 0.4f));
    INFO_("KL5i", "leveler", "100 Hz held, amount 0.6: 3rd harmonic", harmonicDbc(y, 100, 3), "dBc");
    MAX_("KL5", "leveler", "steady 100 Hz tone stays clean: 3rd harmonic below -50 dBc", harmonicDbc(y, 100, 3), -50.0, "dBc");
  }

  // ---------------- Iron
  {
    Iron t;
    t.prepare(FS);
    t.setAmount(1.f);
    auto in = noiseK(30000, 4);
    TRUE_("KI1", "iron", "disabled: bit-exact", sameK(runK(t, in), in));
    Iron a;
    a.prepare(FS);
    a.setAmount(1.f);
    a.setEnabled(true);
    NEAR_("KI2", "iron", "amount 1: a 1 kHz sine at 0.25 keeps its level", toneDb(a, 1000, 0.25f), 0.0, 0.2, "dB");
    auto y1k = runK(a, sineK(120000, 1000, 0.5f));
    Iron b;
    b.prepare(FS);
    b.setAmount(1.f);
    b.setEnabled(true);
    auto y40 = runK(b, sineK(240000, 40, 0.5f));
    const double h1k = harmonicDbc(y1k, 1000, 3), h40 = harmonicDbc(y40, 40, 3);
    INFO_("KI3i", "iron", "3rd harmonic at 1 kHz, 0.5 amplitude", h1k, "dBc");
    INFO_("KI3j", "iron", "3rd harmonic at 40 Hz, 0.5 amplitude", h40, "dBc");
    MIN_("KI3", "iron", "the low end saturates, the mids do not: 40 Hz 3rd is at least 20 dB above 1 kHz 3rd", h40 - h1k, 20.0, "dB");
    MIN_("KI3b", "iron", "40 Hz at 0.5, amount 1: 3rd harmonic is audible (above -30 dBc)", h40, -30.0, "dBc");
    double mean = 0;
    for (size_t i = 120000; i < y40.size(); ++i) mean += y40[i];
    MAX_("KI4", "iron", "no DC offset", std::fabs(mean / 120000.0), 2e-3, "abs");
  }

  // ---------------- Tape
  {
    Tape t;
    t.prepare(FS);
    t.setAmount(1.f);
    auto in = noiseK(30000, 5);
    TRUE_("KP1", "tape", "disabled: bit-exact", sameK(runK(t, in), in));
    Tape z;
    z.prepare(FS);
    z.setAmount(0.f);
    z.setEnabled(true);
    auto nz = noiseK(30000, 5);
    auto oz = runK(z, nz);
    double worst = 0;
    for (size_t i = 3000; i < nz.size(); ++i) worst = std::max(worst, std::fabs(double(oz[i]) - nz[i]));
    MAX_("KP2", "tape", "amount 0, enabled: output equals input (max difference)", worst, 1e-5, "abs");
    auto lowDb = [&](int speed, double hz) {
      Tape k;
      k.prepare(FS);
      k.setSpeed(speed);
      k.setAmount(1.f);
      k.setEnabled(true);
      return toneDb(k, hz, 0.01f, 120000);
    };
    const double b60 = lowDb(0, 60) - lowDb(0, 1000), b120 = lowDb(1, 120) - lowDb(1, 1000);
    INFO_("KP3i", "tape", "15 ips head bump at 60 Hz relative to 1 kHz (estimated +2 dB by design)", b60, "dB");
    INFO_("KP3j", "tape", "30 ips head bump at 120 Hz relative to 1 kHz", b120, "dB");
    NEAR_("KP3a", "tape", "15 ips: bump at 60 Hz is +1 to +3 dB", b60, 2.0, 1.0, "dB");
    NEAR_("KP3b", "tape", "30 ips: bump at 120 Hz is +1 to +3 dB", b120, 2.0, 1.0, "dB");
    MAX_("KP3c", "tape", "15 ips: 120 Hz sits lower than the 60 Hz bump", lowDb(0, 120) - lowDb(0, 1000), b60 - 0.3, "dB");
    auto hf = [&](double hz, float amp) {
      Tape k;
      k.prepare(FS);
      k.setAmount(1.f);
      k.setEnabled(true);
      return toneDb(k, hz, amp, 192000);
    };
    const double d8 = hf(8000, 0.5f) - hf(8000, 0.03f), d1 = hf(1000, 0.5f) - hf(1000, 0.03f);
    INFO_("KP4i", "tape", "8 kHz: gain at -6 dBFS minus gain at -30 dBFS", d8, "dB");
    INFO_("KP4j", "tape", "1 kHz: gain at -6 dBFS minus gain at -30 dBFS", d1, "dB");
    MAX_("KP4", "tape", "the highs saturate first: 8 kHz loses at least 2 dB more than 1 kHz as the level rises", d8 - d1, -2.0, "dB");
    Tape f;
    f.prepare(FS);
    f.setAmount(1.f);
    f.setEnabled(true);
    std::vector<float> sq(100000);
    for (size_t i = 0; i < sq.size(); ++i) sq[i] = ((i / 40) & 1) ? 1.f : -1.f;
    auto ys = runK(f, sq);
    bool fin = true;
    double mx = 0;
    for (float v : ys) {
      fin = fin && std::isfinite(v);
      mx = std::max(mx, double(std::fabs(v)));
    }
    TRUE_("KP5a", "tape", "full-scale square: finite", fin);
    MAX_("KP5b", "tape", "full-scale square: bounded", mx, 2.0, "abs");
  }

  // ---------------- Rack
  {
    CharRack k;
    k.prepare(FS);
    for (int s = 0; s < CharRack::kSlots; ++s) k.amount(s, 1.f);
    auto in = noiseK(60000, 6);
    TRUE_("KR1", "charrack", "all off: bit-exact, no latency", sameK(runK(k, in), in));
    NEAR_("KR2", "charrack", "latency", k.latency(), 0, 0, "samples");
    CharRack m, n;
    for (auto* p : {&m, &n}) {
      p->prepare(FS);
      for (int s = 0; s < CharRack::kSlots; ++s) {
        p->amount(s, 1.f);
        p->enable(s, true);
      }
    }
    auto loud = noiseK(240000, 7, 0.9f);
    auto o1 = runK(m, loud), o2 = runK(n, loud);
    bool fin = true;
    double mx = 0;
    for (float v : o1) {
      fin = fin && std::isfinite(v);
      mx = std::max(mx, double(std::fabs(v)));
    }
    TRUE_("KR3", "charrack", "all five on at full amount: finite", fin);
    MAX_("KR4", "charrack", "all five on, 0.9-amplitude noise: peak", mx, 2.5, "abs");
    TRUE_("KR5", "charrack", "deterministic", sameK(o1, o2));
    // toggling slots on a sine: no clicks
    CharRack t;
    t.prepare(FS);
    for (int s = 0; s < CharRack::kSlots; ++s) t.amount(s, 0.5f);
    auto sn = sineK(size_t(FS * 10), 330.0, 0.4f);
    std::vector<float> y(sn.size());
    for (size_t i = 0; i < sn.size(); ++i) {
      if (i % 24000 == 12000) t.enable(int((i / 24000) % CharRack::kSlots), !(((i / 24000) / CharRack::kSlots) % 2));
      float l = sn[i], r = sn[i];
      t.process(l, r);
      y[i] = l;
    }
    double ms = 0;
    for (size_t i = 600; i < y.size(); ++i) ms = std::max(ms, double(std::fabs(y[i] - y[i - 1])));
    const double ref = 0.4 * 2 * M_PI * 330.0 / FS;
    INFO_("KR6i", "charrack", "largest step while toggling stages, in plain-sine steps", ms / ref, "x");
    MAX_("KR6", "charrack", "toggling stages on a sine does not click (largest step vs plain sine step)", ms / ref, 2.0, "x");
  }
}
