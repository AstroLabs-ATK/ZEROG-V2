// Tests for the Tube's 1x anti-aliasing modes: ADAA1, band split, dynamic crossover (include/zerog/tubeadaa.h and charrack.h).
// Alias level = power outside +-2 bins of the legitimate harmonics, relative to the power of the INPUT sine (not the output
// fundamental: ADAA delays only the added part by half a sample, so the output fundamental differs from mode to mode).
#include <cstdio>
#include "harness.h"
#include "zerog/charrack.h"

using namespace zerog;
using namespace zerog::chr;

namespace {
const double FS = 48000.0;
const size_t NF = 4096;

struct Cfg {
  int os = 1;
  bool adaa = false;
  float split = 0.f;
  bool dyn = false;
};

void setup(Tube& t, const Cfg& c, int colour, float amount) {
  t.prepare(FS);
  t.setOversample(c.os);
  t.setAdaa(c.adaa);
  t.setSplitHz(c.split);
  if (c.dyn) t.setDynamicSplit(true);
  t.setColor(colour);
  t.setAmount(amount);
  t.setEnabled(true);
}

// exact-bin sine, run through the Tube, alias level in dB re the input sine power
double aliasDbc(const Cfg& c, int colour, float amount, int bin, double amp, double* splitEnd = nullptr) {
  Tube t;
  setup(t, c, colour, amount);
  const size_t total = NF * 6;
  std::vector<float> y(total);
  for (size_t i = 0; i < total; ++i) {
    float l = float(amp * std::sin(2.0 * kPiD * bin * double(i) / double(NF))), r = l;
    t.process(l, r);
    y[i] = l;
  }
  if (splitEnd) *splitEnd = t.currentSplitHz();
  std::vector<std::complex<double>> a(NF), in(NF);
  for (size_t i = 0; i < NF; ++i) {
    const double w = 0.5 - 0.5 * std::cos(2.0 * kPiD * double(i) / double(NF));
    a[i] = double(y[total - NF + i]) * w;
    in[i] = amp * std::sin(2.0 * kPiD * bin * double(i) / double(NF)) * w;
  }
  fft(a);
  fft(in);
  double inP = 0;
  for (int k = bin - 2; k <= bin + 2; ++k) inP += std::norm(in[size_t(k)]);
  auto legit = [&](int k) {
    for (int m = 1; m * bin <= int(NF / 2); ++m)
      if (std::abs(k - m * bin) <= 2) return true;
    return false;
  };
  double al = 0;
  for (int k = 3; k <= int(NF / 2); ++k)
    if (!legit(k)) al += std::norm(a[size_t(k)]);
  return 10.0 * std::log10(al / inP + 1e-30);
}
double worstAlias(const Cfg& c, float amount, int bin, double amp = 0.8, double* hz = nullptr) {
  double w = -999;
  for (int col = 0; col < tube::kColors; ++col) {
    double h = 0;
    w = std::max(w, aliasDbc(c, col, amount, bin, amp, &h));
    if (hz && col == 2) *hz = h;
  }
  return w;
}
// level of harmonic h relative to the fundamental (dB), exact-bin sine at bin 20
double harmonicDb(const Cfg& c, int colour, float amount, int h) {
  Tube t;
  setup(t, c, colour, amount);
  const size_t total = NF * 6;
  std::vector<float> y(total);
  for (size_t i = 0; i < total; ++i) {
    float l = float(0.5 * std::sin(2.0 * kPiD * 20 * double(i) / double(NF))), r = l;
    t.process(l, r);
    y[i] = l;
  }
  std::vector<std::complex<double>> a(NF);
  for (size_t i = 0; i < NF; ++i) a[i] = double(y[total - NF + i]) * (0.5 - 0.5 * std::cos(2.0 * kPiD * double(i) / double(NF)));
  fft(a);
  auto m = [&](int bin) { double s = 0; for (int k = bin - 2; k <= bin + 2; ++k) s += std::norm(a[size_t(k)]); return s; };
  return 10.0 * std::log10(m(20 * h) / m(20));
}
}  // namespace

void run_tubeaa() {
  const AdaaTable* at = adaaTables();
  // TA1: the closed-form average equals a brute-force average of F along the step
  {
    double worst = 0;
    Rng rng(5);
    for (int c = 0; c < tube::kColors; ++c) {
      for (int n = 0; n < 400; ++n) {
        const double s0 = rng.range(-9.f, 9.f), s1 = rng.range(-9.f, 9.f);
        if (std::fabs(s1 - s0) < 2.0 * at[c].h) continue;
        double sum = 0;
        const int M = 4000;
        for (int i = 0; i <= M; ++i) {
          const double s = s0 + (s1 - s0) * double(i) / M;
          sum += (i == 0 || i == M ? 0.5 : 1.0) * at[c].f(s);
        }
        const double ref = sum / M;
        worst = std::max(worst, std::fabs(at[c].avgF(s0, s1) - ref));
      }
    }
    MAX_("TA1", "tubeaa", "ADAA average vs brute-force average of F along the step (max abs error, all colours)", worst, 2e-4, "abs");
  }
  // TA2: no jump where the small-step shortcut hands over to the divide
  {
    double worst = 0;
    for (int c = 0; c < tube::kColors; ++c)
      for (double s0 = -7.0; s0 < 7.0; s0 += 0.37) {
        const double e = at[c].h;
        worst = std::max(worst, std::fabs(at[c].avgF(s0, s0 + 0.999 * e) - at[c].avgF(s0, s0 + 1.001 * e)));
      }
    MAX_("TA2", "tubeaa", "ADAA average: jump at the small-step hand-over", worst, 1e-4, "abs");
  }
  // TA3 .. TA5: aliasing
  const Cfg plain{}, adaa{1, true, 0.f, false}, split{1, false, 6000.f, false}, adaaSplit{1, true, 6000.f, false},
      dyn{1, true, 0.f, true}, os2{2, false, 0.f, false}, os4{4, false, 0.f, false};
  const int b9k = int(std::lround(9000.0 * double(NF) / FS)), b5k = int(std::lround(5000.0 * double(NF) / FS)),
            b2k = int(std::lround(2000.0 * double(NF) / FS));
  const double p9 = worstAlias(plain, 1.f, b9k), a9 = worstAlias(adaa, 1.f, b9k), as9 = worstAlias(adaaSplit, 1.f, b9k),
               d9 = worstAlias(dyn, 1.f, b9k), o2_9 = worstAlias(os2, 1.f, b9k), o4_9 = worstAlias(os4, 1.f, b9k),
               s9 = worstAlias(split, 1.f, b9k);
  INFO_("TA3i1", "tubeaa", "9 kHz, amount 1.0, worst colour: plain 1x alias", p9, "dBc(in)");
  INFO_("TA3i2", "tubeaa", "9 kHz, amount 1.0, worst colour: ADAA1 alias", a9, "dBc(in)");
  INFO_("TA3i3", "tubeaa", "9 kHz, amount 1.0, worst colour: band split 6 kHz alias", s9, "dBc(in)");
  INFO_("TA3i4", "tubeaa", "9 kHz, amount 1.0, worst colour: ADAA1 + split 6 kHz alias", as9, "dBc(in)");
  INFO_("TA3i5", "tubeaa", "9 kHz, amount 1.0, worst colour: ADAA1 + dynamic split alias", d9, "dBc(in)");
  INFO_("TA3i6", "tubeaa", "9 kHz, amount 1.0, worst colour: 2x oversampling alias", o2_9, "dBc(in)");
  INFO_("TA3i7", "tubeaa", "9 kHz, amount 1.0, worst colour: 4x oversampling alias", o4_9, "dBc(in)");
  MIN_("TA3", "tubeaa", "ADAA1 lowers 9 kHz aliasing vs plain 1x by at least 4 dB (worst colour)", p9 - a9, 4.0, "dB");
  MIN_("TA4", "tubeaa", "ADAA1 + split 6 kHz lowers 9 kHz aliasing by at least 20 dB", p9 - as9, 20.0, "dB");
  MAX_("TA5a", "tubeaa", "dynamic split: 9 kHz amount 1.0 alias", d9, -45.0, "dBc(in)");
  MAX_("TA5b", "tubeaa", "dynamic split: 5 kHz amount 1.0 alias", worstAlias(dyn, 1.f, b5k), -45.0, "dBc(in)");
  MAX_("TA5c", "tubeaa", "dynamic split: 9 kHz amount 0.5 alias", worstAlias(dyn, 0.5f, b9k), -60.0, "dBc(in)");
  INFO_("TA5i", "tubeaa", "dynamic split: 2 kHz amount 1.0 alias (2x: see TA3i6 style)", worstAlias(dyn, 1.f, b2k), "dBc(in)");
  INFO_("TA5j", "tubeaa", "2x oversampling: 2 kHz amount 1.0 alias", worstAlias(os2, 1.f, b2k), "dBc(in)");
  INFO_("TA5k", "tubeaa", "ADAA1 only: 2 kHz amount 1.0 alias", worstAlias(adaa, 1.f, b2k), "dBc(in)");
  // TA6: low-frequency character is not changed by the split or the dynamic split (H2 and H3, worst colour)
  {
    double w2 = 0, w3 = 0;
    for (int col = 0; col < tube::kColors; ++col)
      for (const Cfg* c : {&adaa, &adaaSplit, &dyn}) {
        const double d2 = harmonicDb(*c, col, 1.f, 2) - harmonicDb(plain, col, 1.f, 2);
        const double d3 = harmonicDb(*c, col, 1.f, 3) - harmonicDb(plain, col, 1.f, 3);
        w2 = std::max(w2, std::fabs(d2));
        w3 = std::max(w3, std::fabs(d3));
      }
    MAX_("TA6a", "tubeaa", "469 Hz sine: H2 change vs plain 1x with ADAA / split / dynamic (worst colour)", w2, 1.0, "dB");
    MAX_("TA6b", "tubeaa", "469 Hz sine: H3 change vs plain 1x with ADAA / split / dynamic (worst colour)", w3, 1.0, "dB");
  }
  // TA7: the dynamic crossover closes for loud bright input, stays open for bass, and reopens afterwards
  {
    Tube t;
    setup(t, dyn, 3, 1.f);
    double hzBass = 0, hzBright = 0, hzAfter = 0;
    size_t n = 0;
    auto run = [&](double hz, double amp, size_t samples) {
      for (size_t i = 0; i < samples; ++i, ++n) {
        float l = float(amp * std::sin(2.0 * kPiD * hz * double(n) / FS)), r = l;
        t.process(l, r);
      }
    };
    run(150.0, 0.5, size_t(FS));
    hzBass = t.currentSplitHz();
    run(9000.0, 0.8, size_t(FS * 0.5));
    hzBright = t.currentSplitHz();
    run(150.0, 0.5, size_t(FS * 1.5));
    hzAfter = t.currentSplitHz();
    MIN_("TA7a", "tubeaa", "dynamic split: bass only, crossover stays near its top (Hz)", hzBass, 5500.0, "Hz");
    MAX_("TA7b", "tubeaa", "dynamic split: loud 9 kHz tone, crossover closes (Hz)", hzBright, 3500.0, "Hz");
    MIN_("TA7c", "tubeaa", "dynamic split: reopens within 1.5 s of bass only (Hz)", hzAfter, 5000.0, "Hz");
  }
  // TA8: finite and bounded on hostile input, every colour, every mode
  {
    bool fin = true;
    double mx = 0;
    for (int col = 0; col < tube::kColors; ++col)
      for (const Cfg* c : {&adaa, &split, &adaaSplit, &dyn}) {
        Tube t;
        setup(t, *c, col, 1.f);
        Rng r(11 + uint64_t(col));
        for (size_t i = 0; i < 96000; ++i) {
          float x = (i / 8000) % 3 == 0 ? (r.uniform() * 2.f - 1.f) * 0.95f : (i / 8000) % 3 == 1 ? 10.f * std::sin(0.31f * float(i)) : (i % 2 ? 1.f : -1.f);
          float l = x, rr = x;
          t.process(l, rr);
          fin = fin && std::isfinite(l) && std::isfinite(rr);
          mx = std::max(mx, double(std::fabs(l)));
        }
      }
    TRUE_("TA8a", "tubeaa", "finite output: noise, +-10 sine, Nyquist square; all colours and modes", fin);
    MAX_("TA8b", "tubeaa", "output peak on +-10 input", mx, 60.0, "abs");
  }
  // TA9: silence and DC are stable (zero step -> no divide by zero)
  {
    bool fin = true;
    double mx = 0;
    for (const Cfg* c : {&adaa, &adaaSplit, &dyn}) {
      Tube t;
      setup(t, *c, 1, 1.f);
      for (size_t i = 0; i < 48000; ++i) {
        float l = i < 24000 ? 0.f : 0.3f, r = l;
        t.process(l, r);
        fin = fin && std::isfinite(l);
        mx = std::max(mx, double(std::fabs(l)));
      }
    }
    TRUE_("TA9a", "tubeaa", "silence then DC: finite", fin);
    MAX_("TA9b", "tubeaa", "silence then DC: peak", mx, 2.0, "abs");
  }
  // TA10: small signals: ADAA must equal the plain shaper (no noise from the divide)
  {
    Tube a, b;
    setup(a, adaa, 2, 0.6f);
    setup(b, plain, 2, 0.6f);
    double sd = 0, so = 0;
    for (size_t i = 0; i < 48000; ++i) {
      float x = float(0.003 * std::sin(2.0 * kPiD * 700.0 * double(i) / FS));
      float l1 = x, r1 = x, l2 = x, r2 = x;
      a.process(l1, r1);
      b.process(l2, r2);
      if (i > 4000) {
        sd += double(l1 - l2) * (l1 - l2);
        so += double(l2) * l2;
      }
    }
    MAX_("TA10", "tubeaa", "-50 dBFS sine: ADAA vs plain difference", 10.0 * std::log10(sd / so + 1e-30), -40.0, "dB");
  }
  // TA12: with a loud 9.1 kHz tone added, the bass harmonics stay where they were (dynamic split), while the plain Tube
  // drops them by several dB because the highs push it into compression. Bass at bin 13 (152 Hz), highs at bin 776 (9.1 kHz).
  {
    auto bassHarm = [&](const Cfg& c, int colour, int h, bool withHf) {
      Tube t;
      setup(t, c, colour, 1.f);
      const size_t total = NF * 6;
      std::vector<float> y(total);
      for (size_t i = 0; i < total; ++i) {
        const double x = 0.5 * std::sin(2.0 * kPiD * 13 * double(i) / double(NF)) +
                         (withHf ? 0.3 * std::sin(2.0 * kPiD * 776 * double(i) / double(NF)) : 0.0);
        float l = float(x), r = l;
        t.process(l, r);
        y[i] = l;
      }
      std::vector<std::complex<double>> a(NF);
      for (size_t i = 0; i < NF; ++i) a[i] = double(y[total - NF + i]) * (0.5 - 0.5 * std::cos(2.0 * kPiD * double(i) / double(NF)));
      fft(a);
      auto m = [&](int bin) { double q = 0; for (int k = bin - 2; k <= bin + 2; ++k) q += std::norm(a[size_t(k)]); return q; };
      return 10.0 * std::log10(m(13 * h) / m(13));
    };
    double dyn2 = 0, dyn3 = 0, pl2 = 0, pl3 = 0;
    for (int col = 0; col < tube::kColors; ++col) {
      dyn2 = std::max(dyn2, std::fabs(bassHarm(dyn, col, 2, true) - bassHarm(dyn, col, 2, false)));
      dyn3 = std::max(dyn3, std::fabs(bassHarm(dyn, col, 3, true) - bassHarm(dyn, col, 3, false)));
      pl2 = std::max(pl2, std::fabs(bassHarm(plain, col, 2, true) - bassHarm(plain, col, 2, false)));
      pl3 = std::max(pl3, std::fabs(bassHarm(plain, col, 3, true) - bassHarm(plain, col, 3, false)));
    }
    INFO_("TA12i1", "tubeaa", "plain 1x: bass H2 changes when a loud 9.1 kHz tone is added (worst colour)", pl2, "dB");
    INFO_("TA12i2", "tubeaa", "plain 1x: bass H3 changes when a loud 9.1 kHz tone is added (worst colour)", pl3, "dB");
    MAX_("TA12a", "tubeaa", "dynamic split: bass H2 change when a loud 9.1 kHz tone is added", dyn2, 1.0, "dB");
    MAX_("TA12b", "tubeaa", "dynamic split: bass H3 change when a loud 9.1 kHz tone is added", dyn3, 1.0, "dB");
  }
  // TA11: deterministic
  {
    Tube a, b;
    setup(a, dyn, 4, 0.8f);
    setup(b, dyn, 4, 0.8f);
    Rng r(3);
    bool same = true;
    for (size_t i = 0; i < 48000; ++i) {
      const float x = (r.uniform() * 2.f - 1.f) * 0.7f;
      float l1 = x, r1 = x, l2 = x, r2 = x;
      a.process(l1, r1);
      b.process(l2, r2);
      same = same && l1 == l2 && r1 == r2;
    }
    TRUE_("TA11", "tubeaa", "dynamic split: deterministic", same);
  }
}
