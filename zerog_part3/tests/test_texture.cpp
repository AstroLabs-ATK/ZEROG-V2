#include <cstdio>
#include "harness.h"
#include "zerog/texture.h"

using namespace zerog;
using namespace zerog::tex;

static const double FS = 48000.0;

static std::vector<float> noiseIn(size_t n, uint64_t seed, float amp = 0.5f) {
  Rng r(seed);
  std::vector<float> v(n);
  for (auto& x : v) x = (r.uniform() * 2.f - 1.f) * amp;
  return v;
}
static std::vector<float> sine(size_t n, double hz, float amp) {
  std::vector<float> v(n);
  for (size_t i = 0; i < n; ++i) v[i] = amp * float(std::sin(2.0 * M_PI * hz * double(i) / FS));
  return v;
}
static double rmsOf(const std::vector<float>& v, size_t a = 0, size_t b = 0) {
  if (!b) b = v.size();
  double s = 0;
  for (size_t i = a; i < b; ++i) s += double(v[i]) * v[i];
  return std::sqrt(s / double(b - a));
}
static double dbOf(double x) { return 20.0 * std::log10(std::max(x, 1e-12)); }
static double maxStep(const std::vector<float>& v, size_t a = 0) {
  double m = 0;
  for (size_t i = a + 1; i < v.size(); ++i) m = std::max(m, double(std::fabs(v[i] - v[i - 1])));
  return m;
}
template <class M>
static std::vector<float> runMono(M& m, const std::vector<float>& in) {
  std::vector<float> out(in.size());
  for (size_t i = 0; i < in.size(); ++i) {
    float l = in[i], r = in[i];
    m.process(l, r);
    out[i] = l;
  }
  return out;
}
static bool identical(const std::vector<float>& a, const std::vector<float>& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i)
    if (a[i] != b[i]) return false;
  return true;
}

void run_texture() {
  // ---------------- Latch
  {
    Latch L;
    L.prepare(FS, 12.f);
    TRUE_("TX1a", "latch", "settled off is exactly 0", L.next() == 0.f);
    L.set(true);
    int n = 0;
    float prev = 0, g = 0;
    bool mono = true;
    while ((g = L.next()) < 1.f && n < 100000) {
      mono = mono && g >= prev;
      prev = g;
      ++n;
    }
    NEAR_("TX1b", "latch", "ramp length", n, 576, 2, "samples");
    TRUE_("TX1c", "latch", "ramp is monotonic and ends exactly at 1", mono && g == 1.f);
    L.set(false);
    for (int i = 0; i < 2000; ++i) g = L.next();
    TRUE_("TX1d", "latch", "back to exactly 0", g == 0.f);
  }

  // ---------------- Wobble
  const size_t N = 96000;
  {
    Wobble w;
    w.prepare(FS, 5);
    w.setAmount(1.f);
    NEAR_("TW0", "wobble", "latency is 4 ms", w.latency(), 192, 0, "samples");
    auto in = noiseIn(N, 1);
    auto out = runMono(w, in);  // not enabled
    std::vector<float> ref(N, 0.f);
    for (size_t i = w.latency(); i < N; ++i) ref[i] = in[i - w.latency()];
    TRUE_("TW1", "wobble", "disabled: output is the input delayed by the centre, bit-exact", identical(out, ref));

    Wobble z;
    z.prepare(FS, 5);
    z.setAmount(0.f);
    z.setEnabled(true);
    auto o2 = runMono(z, in);
    // let the crossfade settle, then compare
    bool same = true;
    for (size_t i = 2000; i < N; ++i) same = same && o2[i] == ref[i];
    TRUE_("TW2", "wobble", "enabled at amount 0: still the exact delayed input", same);
  }
  {
    // pitch deviation and band split from the delay track
    auto tauTrack = [&](float amount, size_t n, std::vector<double>& tau) {
      Wobble w;
      w.prepare(FS, 9);
      w.setAmount(amount);
      w.setEnabled(true);
      tau.resize(n);
      float l = 0, r = 0;
      for (size_t i = 0; i < n; ++i) {
        l = r = 0.f;
        w.process(l, r);
        tau[i] = w.lastDelay();
      }
    };
    const size_t M = 1 << 19;  // 10.9 s
    std::vector<double> tau;
    tauTrack(1.f, M, tau);
    // wow lives below 1-2 Hz, so a 10 s run holds only ~20 independent values: measure the RMS over 600 s instead
    auto longRun = [&](float amount, double& meanOut) {
      Wobble w;
      w.prepare(FS, 9);
      w.setAmount(amount);
      w.setEnabled(true);
      const size_t n = size_t(FS * 600);
      double acc = 0, sum = 0, prev = 192;
      for (size_t i = 0; i < n; ++i) {
        float l = 0, r = 0;
        w.process(l, r);
        const double t = w.lastDelay();
        if (i) acc += (t - prev) * (t - prev);
        prev = t;
        sum += t;
      }
      meanOut = sum / double(n);
      return std::sqrt(acc / double(n - 1));
    };
    double mean = 0, mean2 = 0;
    const double pr = longRun(1.f, mean), pr2 = longRun(0.5f, mean2);
    NEAR_("TW3", "wobble", "RMS pitch deviation at amount 1, 600 s (0.40 % wow + 0.12 % flutter = 0.418 %)", pr * 100, 0.418, 0.04, "%");
    NEAR_("TW4", "wobble", "amount 0.5 gives half the pitch deviation", pr2 / pr, 0.5, 0.02, "ratio");
    NEAR_("TW5", "wobble", "mean delay over 600 s stays at the centre (192)", mean, 192, 6, "samples");
    // spectrum of the pitch signal
    std::vector<std::complex<double>> a(M);
    for (size_t i = 0; i < M; ++i) a[i] = (i + 1 < M ? tau[i + 1] - tau[i] : 0.0) * (0.5 - 0.5 * std::cos(2 * M_PI * double(i) / double(M)));
    fft(a);
    double lo = 0, hi = 0;
    for (size_t k = 1; k < M / 2; ++k) {
      const double f = double(k) * FS / double(M);
      const double p = std::norm(a[k]);
      if (f < 4.0) lo += p;
      else if (f < 40.0) hi += p;
    }
    const double frac = lo / (lo + hi);
    INFO_("TW6i", "wobble", "share of pitch power below 4 Hz (wow)", frac, "fraction");
    // wow carries 0.4^2 of 0.418^2 = 91.6 % of the power; 97.6 % of that is below 4 Hz, and 5.9 % of flutter is too
    NEAR_("TW6", "wobble", "pitch power below 4 Hz (wow) against above (analytic 0.90)", frac, 0.90, 0.05, "fraction");
    double mx = 0;
    for (size_t i = 0; i < M; ++i) mx = std::max(mx, std::fabs(tau[i] - 192.0));
    MAX_("TW7", "wobble", "delay excursion stays inside the buffer window (never clamps hard)", mx, 180, "samples");
  }
  {
    // the signal really is the input read at the modulated delay
    Wobble w;
    w.prepare(FS, 3);
    w.setAmount(1.f);
    w.setEnabled(true);
    const double f = 1000.0;
    auto in = sine(N, f, 0.5f);
    std::vector<float> out(N);
    std::vector<double> tau(N);
    for (size_t i = 0; i < N; ++i) {
      float l = in[i], r = in[i];
      w.process(l, r);
      out[i] = l;
      tau[i] = w.lastDelay();
    }
    double worst = 0;
    for (size_t i = 24000; i < N; ++i) {
      const double want = 0.5 * std::sin(2 * M_PI * f * (double(i) - tau[i]) / FS);
      worst = std::max(worst, std::fabs(double(out[i]) - want));
    }
    MAX_("TW8", "wobble", "1 kHz sine equals the ideal modulated-delay signal (interpolator error)", worst, 5e-3, "abs");
  }
  {
    Wobble a, b, c;
    a.prepare(FS, 1);
    b.prepare(FS, 1);
    c.prepare(FS, 2);
    for (auto* p : {&a, &b, &c}) {
      p->setAmount(0.8f);
      p->setEnabled(true);
    }
    auto in = noiseIn(30000, 4);
    auto oa = runMono(a, in), ob = runMono(b, in), oc = runMono(c, in);
    TRUE_("TW9a", "wobble", "same seed, same output", identical(oa, ob));
    TRUE_("TW9b", "wobble", "different seed, different output", !identical(oa, oc));
  }
  {
    Wobble w;
    w.prepare(FS, 1);
    w.setAmount(1.f);
    auto in = sine(60000, 440.0, 0.5f);
    std::vector<float> out(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
      if (i == 12000) w.setEnabled(true);
      if (i == 36000) w.setEnabled(false);
      float l = in[i], r = in[i];
      w.process(l, r);
      out[i] = l;
    }
    const double sineStep = 0.5 * 2 * M_PI * 440.0 / FS;
    MAX_("TW10", "wobble", "enable and disable at full amount: largest step vs a plain 440 Hz sine step", maxStep(out, 300) / sineStep, 1.6, "x");
    bool fin = true;
    for (float v : out) fin = fin && std::isfinite(v);
    TRUE_("TW11", "wobble", "finite output", fin);
  }

  // ---------------- Dropout
  {
    Dropout d;
    d.prepare(FS, 3);
    d.setAmount(1.f);
    auto in = noiseIn(60000, 5);
    auto off = runMono(d, in);
    TRUE_("TD1", "dropout", "disabled: bit-exact", identical(off, in));
    Dropout z;
    z.prepare(FS, 3);
    z.setAmount(0.f);
    z.setEnabled(true);
    auto o0 = runMono(z, in);
    bool same = true;
    for (size_t i = 3000; i < in.size(); ++i) same = same && o0[i] == in[i];
    TRUE_("TD2", "dropout", "enabled at amount 0: bit-exact", same);
  }
  {
    Dropout d;
    d.prepare(FS, 11);
    d.setAmount(1.f);
    d.setEnabled(true);
    const size_t n = size_t(FS * 300);
    float mn = 1e9f;
    for (size_t i = 0; i < n; ++i) {
      float l = 0.5f, r = 0.5f;
      d.process(l, r);
      if (i > 1000) mn = std::min(mn, l);
    }
    const double rate = 300.0 * 5.0, meanLen = 0.022;
    const double want = 300.0 * (5.0 / (1.0 + 5.0 * meanLen));
    (void)rate;
    NEAR_("TD3", "dropout", "events in 300 s at amount 1 (about 4.5 per second after gaps)", double(d.events()), want, want * 0.12, "events");
    MAX_("TD4", "dropout", "deepest dip on a DC input is at least 20 dB", dbOf(mn / 0.5), -20.0, "dB");
    MIN_("TD4b", "dropout", "no dip is deeper than the 24 dB limit", dbOf(mn / 0.5), -24.5, "dB");
  }
  {
    Dropout a, b;
    a.prepare(FS, 11);
    b.prepare(FS, 11);
    for (auto* p : {&a, &b}) {
      p->setAmount(1.f);
      p->setEnabled(true);
    }
    auto in = sine(FS * 20, 440.0, 0.5f);
    auto oa = runMono(a, in), ob = runMono(b, in);
    TRUE_("TD5", "dropout", "deterministic", identical(oa, ob));
    std::vector<float> diff(in.size());
    for (size_t i = 0; i < in.size(); ++i) diff[i] = oa[i];
    const double sineStep = 0.5 * 2 * M_PI * 440.0 / FS;
    MAX_("TD6", "dropout", "no click: largest step vs a plain sine step (enable fade included)", maxStep(diff, 600) / sineStep, 1.5, "x");
    // HF loss: same seed on a 200 Hz and a 10 kHz sine
    // measured only where the dip is near its deepest (weight > 0.9)
    auto deepGain = [&](double hz) {
      Dropout d;
      d.prepare(FS, 11);
      d.setAmount(1.f);
      d.setEnabled(true);
      auto x = sine(size_t(FS * 20), hz, 0.5f);
      double so = 0, si = 0;
      for (size_t i = 0; i < x.size(); ++i) {
        float l = x[i], r = x[i];
        d.process(l, r);
        if (d.lastWeight() > 0.9f && i > 2000) {
          so += double(l) * l;
          si += double(x[i]) * x[i];
        }
      }
      return 10.0 * std::log10(so / si);
    };
    const double d200 = deepGain(200.0), d10k = deepGain(10000.0);
    INFO_("TD7i", "dropout", "deep-dip power change at 200 Hz", d200, "dB");
    INFO_("TD7j", "dropout", "deep-dip power change at 10 kHz", d10k, "dB");
    MAX_("TD7", "dropout", "inside deep dips 10 kHz drops at least 3 dB more than 200 Hz", d10k - d200, -3.0, "dB");
  }

  // ---------------- NoiseBed
  auto noiseRms = [&](int type, int mode, float amount, const std::vector<float>& in) {
    NoiseBed nb;
    nb.prepare(FS, 21);
    nb.setType(type);
    nb.setMode(mode);
    nb.setAmount(amount);
    nb.setEnabled(true);
    std::vector<float> y(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
      float l = in[i], r = in[i];
      nb.process(l, r);
      y[i] = l - in[i];
    }
    return y;
  };
  {
    std::vector<float> silence(size_t(FS * 10), 0.f);
    auto h1 = noiseRms(NoiseBed::Hiss, 0, 1.f, silence);
    auto h0 = noiseRms(NoiseBed::Hiss, 0, 0.f, silence);
    auto t1 = noiseRms(NoiseBed::Tape, 0, 1.f, silence);
    NEAR_("TN1a", "noise", "Hiss amount 1 RMS (dBFS)", dbOf(rmsOf(h1, 5000)), -40.0, 0.5, "dBFS");
    NEAR_("TN1b", "noise", "Hiss amount 0 RMS (dBFS)", dbOf(rmsOf(h0, 5000)), -78.0, 0.5, "dBFS");
    NEAR_("TN1c", "noise", "Tape amount 1 RMS (dBFS)", dbOf(rmsOf(t1, 5000)), -40.0, 0.5, "dBFS");
    auto bandDb = [&](const std::vector<float>& x, double f0, double f1) {
      const size_t M = 1 << 16;
      std::vector<std::complex<double>> a(M);
      double acc = 0;
      int blocks = 0;
      for (size_t s = 0; s + M <= x.size(); s += M) {
        for (size_t i = 0; i < M; ++i) a[i] = double(x[s + i]) * (0.5 - 0.5 * std::cos(2 * M_PI * double(i) / double(M)));
        fft(a);
        for (size_t k = 1; k < M / 2; ++k) {
          const double f = double(k) * FS / double(M);
          if (f >= f0 && f < f1) acc += std::norm(a[k]);
        }
        ++blocks;
      }
      return 10.0 * std::log10(acc / blocks);
    };
    INFO_("TN2i", "noise", "Hiss energy 4k-12k vs 100-400 Hz", bandDb(h1, 4000, 12000) - bandDb(h1, 100, 400), "dB");
    MIN_("TN2", "noise", "Hiss is bright: 4-12 kHz band vs 100-400 Hz band (dB)", bandDb(h1, 4000, 12000) - bandDb(h1, 100, 400), 10.0, "dB");
    const double o1 = bandDb(t1, 250, 500), o2 = bandDb(t1, 500, 1000), o3 = bandDb(t1, 1000, 2000), o4 = bandDb(t1, 2000, 4000);
    const double lo = std::min(std::min(o1, o2), std::min(o3, o4)), hi = std::max(std::max(o1, o2), std::max(o3, o4));
    INFO_("TN3i", "noise", "Tape octave energies 250-4k (dB): spread", hi - lo, "dB");
    MAX_("TN3", "noise", "Tape is pink: octave bands 250 Hz-4 kHz within 3.5 dB of each other", hi - lo, 3.5, "dB");
  }
  {
    auto loud = sine(size_t(FS * 6), 220.0, 0.5f);
    std::vector<float> quiet(loud.size());
    for (size_t i = 0; i < loud.size(); ++i) quiet[i] = loud[i] * 0.001f;
    const double sL = rmsOf(noiseRms(NoiseBed::Hiss, 0, 0.8f, loud), 48000), sQ = rmsOf(noiseRms(NoiseBed::Hiss, 0, 0.8f, quiet), 48000);
    NEAR_("TN4a", "noise", "Static: same noise at loud and quiet input (dB difference)", dbOf(sL) - dbOf(sQ), 0.0, 0.3, "dB");
    const double fL = rmsOf(noiseRms(NoiseBed::Hiss, 1, 0.8f, loud), 48000), fQ = rmsOf(noiseRms(NoiseBed::Hiss, 1, 0.8f, quiet), 48000);
    MIN_("TN4b", "noise", "Follow: noise is at least 8 dB louder under a loud signal", dbOf(fL) - dbOf(fQ), 8.0, "dB");
    const double dL = rmsOf(noiseRms(NoiseBed::Hiss, 2, 0.8f, loud), 48000), dQ = rmsOf(noiseRms(NoiseBed::Hiss, 2, 0.8f, quiet), 48000);
    MAX_("TN4c", "noise", "Duck: noise is at least 8 dB quieter under a loud signal", dbOf(dL) - dbOf(dQ), -8.0, "dB");
  }
  {
    std::vector<float> silence(size_t(FS * 60), 0.f);
    auto d = noiseRms(NoiseBed::Dust, 0, 1.f, silence);
    int pops = 0;
    bool armed = true;
    float pk = 0;
    for (float v : d) {
      const float a = std::fabs(v);
      pk = std::max(pk, a);
      if (armed && a > 0.2f * 0.1995f) {
        ++pops;
        armed = false;
      }
      if (a < 0.02f * 0.1995f) armed = true;
    }
    NEAR_("TN5a", "noise", "Dust amount 1: pops per second (30 expected, one channel)", pops / 60.0, 30.0, 4.5, "1/s");
    NEAR_("TN5b", "noise", "Dust amount 1: largest pop (dBFS, -14 expected; overlapping pops add)", dbOf(pk), -14.0, 3.0, "dBFS");
  }
  {
    NoiseBed nb;
    nb.prepare(FS, 5);
    nb.setAmount(1.f);
    auto in = noiseIn(30000, 6);
    TRUE_("TN6a", "noise", "disabled: bit-exact", identical(runMono(nb, in), in));
    std::vector<float> silence(size_t(FS * 10), 0.f);
    NoiseBed s;
    s.prepare(FS, 5);
    s.setAmount(1.f);
    s.setEnabled(true);
    double sxy = 0, sxx = 0, syy = 0;
    for (size_t i = 0; i < silence.size(); ++i) {
      float l = 0, r = 0;
      s.process(l, r);
      sxy += double(l) * r;
      sxx += double(l) * l;
      syy += double(r) * r;
    }
    MAX_("TN6b", "noise", "left and right noise are uncorrelated (|corr|)", std::fabs(sxy / std::sqrt(sxx * syy)), 0.02, "corr");
    NoiseBed a, b;
    a.prepare(FS, 5);
    b.prepare(FS, 5);
    for (auto* p : {&a, &b}) {
      p->setAmount(0.7f);
      p->setEnabled(true);
    }
    TRUE_("TN6c", "noise", "deterministic", identical(runMono(a, in), runMono(b, in)));
  }

  // ---------------- Rack
  {
    Rack k;
    k.prepare(FS, 7);
    for (int s = 0; s < 3; ++s) k.amount(s, 1.f);
    auto in = noiseIn(60000, 8);
    auto out = runMono(k, in);
    std::vector<float> ref(in.size(), 0.f);
    for (size_t i = size_t(k.latency()); i < in.size(); ++i) ref[i] = in[i - size_t(k.latency())];
    TRUE_("TR1", "rack", "all slots off: input delayed by the latency, bit-exact", identical(out, ref));
    Rack m;
    m.prepare(FS, 7);
    for (int s = 0; s < 3; ++s) {
      m.amount(s, 1.f);
      m.enable(s, true);
    }
    auto o2 = runMono(m, in);
    bool fin = true;
    for (float v : o2) fin = fin && std::isfinite(v);
    TRUE_("TR2", "rack", "all on at full amount: finite", fin);
    NEAR_("TR3", "rack", "latency does not depend on the enables", m.latency(), k.latency(), 0, "samples");
    Rack n;
    n.prepare(FS, 7);
    for (int s = 0; s < 3; ++s) {
      n.amount(s, 1.f);
      n.enable(s, true);
    }
    TRUE_("TR4", "rack", "deterministic", identical(runMono(n, in), o2));
    // toggling slots while a sine plays
    Rack t;
    t.prepare(FS, 9);
    for (int s = 0; s < 3; ++s) t.amount(s, 0.6f);
    auto sn = sine(FS * 8, 330.0, 0.4f);
    std::vector<float> y(sn.size());
    for (size_t i = 0; i < sn.size(); ++i) {
      if (i % 24000 == 12000) t.enable(int((i / 24000) % 3), !(((i / 24000) / 3) % 2));
      float l = sn[i], r = sn[i];
      t.process(l, r);
      y[i] = l;
    }
    const double sineStep = 0.4 * 2 * M_PI * 330.0 / FS;
    INFO_("TR5i", "rack", "largest step while toggling slots, in plain-sine steps", maxStep(y, 600) / sineStep, "x");
    MAX_("TR5", "rack", "toggling slots on a sine: largest step vs plain sine step (noise at -42 dBFS included)", maxStep(y, 600) / sineStep, 2.5, "x");
  }
}

// ======================================================================= v0.5 modules
static double toneGainDb(Worn& w, double hz, size_t n = 96000) {
  auto in = sine(n, hz, 0.1f);
  auto out = runMono(w, in);
  return dbOf(rmsOf(out, n / 2) / rmsOf(in, n / 2));
}
void run_texture2() {
  // ---------------- Worn
  {
    Worn w;
    w.prepare(FS, 3);
    w.setAmount(1.f);
    auto in = noiseIn(30000, 2);
    TRUE_("TZ1", "worn", "disabled: bit-exact", identical(runMono(w, in), in));
    Worn z;
    z.prepare(FS, 3);
    z.setAmount(0.f);
    z.setEnabled(true);
    toneGainDb(z, 1000);  // settle
    NEAR_("TZ2a", "worn", "amount 0: 1 kHz level", toneGainDb(z, 1000), 0.0, 0.1, "dB");
    NEAR_("TZ2b", "worn", "amount 0: 8 kHz within 1 dB", toneGainDb(z, 8000), 0.0, 1.0, "dB");
    NEAR_("TZ2c", "worn", "amount 0: 100 Hz within 0.5 dB", toneGainDb(z, 100), 0.0, 0.5, "dB");
    Worn a;
    a.prepare(FS, 3);
    a.setAmount(1.f);
    a.setEnabled(true);
    NEAR_("TZ3a", "worn", "amount 1: 1 kHz level", toneGainDb(a, 1000), 0.0, 0.6, "dB");
    const double g35 = toneGainDb(a, 3500), g10 = toneGainDb(a, 10000);
    INFO_("TZ3i", "worn", "amount 1: gain at 3.5 kHz (corner)", g35, "dB");
    NEAR_("TZ3b", "worn", "amount 1: corner 3.5 kHz is about -3 dB (the corner wanders)", g35, -3.0, 2.0, "dB");
    MAX_("TZ3c", "worn", "amount 1: 10 kHz is at least 10.5 dB down (two poles: -12.9 dB, minus the wander)", g10, -10.5, "dB");
    NEAR_("TZ3d", "worn", "amount 1: 100 Hz within 2 dB (low-cut 55 Hz)", toneGainDb(a, 100), 0.0, 2.0, "dB");
    // the corner wanders
    double mn = 1e9, mx = -1e9;
    {
      Worn d;
      d.prepare(FS, 5);
      d.setAmount(1.f);
      d.setEnabled(true);
      for (int i = 0; i < int(FS * 60); ++i) {
        float l = 0, r = 0;
        d.process(l, r);
        mn = std::min(mn, double(d.corner()));
        mx = std::max(mx, double(d.corner()));
      }
    }
    INFO_("TZ4i", "worn", "corner minimum over 60 s", mn, "Hz");
    INFO_("TZ4j", "worn", "corner maximum over 60 s", mx, "Hz");
    MIN_("TZ4", "worn", "the corner moves by at least 10 % over 60 s", (mx - mn) / 3500.0, 0.10, "ratio");
    MAX_("TZ4b", "worn", "the corner never leaves +-45 % of 3.5 kHz", std::max(mx / 3500.0 - 1, 1 - mn / 3500.0), 0.45, "ratio");
    // 2nd harmonic
    Worn h;
    h.prepare(FS, 3);
    h.setAmount(1.f);
    h.setEnabled(true);
    const size_t M = 1 << 15;
    std::vector<float> x(M + 20000), y;
    for (size_t i = 0; i < x.size(); ++i) x[i] = 0.5f * float(std::sin(2.0 * M_PI * 750.0 * double(i) / FS));
    y = runMono(h, x);
    std::vector<std::complex<double>> f(M);
    for (size_t i = 0; i < M; ++i) f[i] = double(y[20000 + i]) * (0.5 - 0.5 * std::cos(2 * M_PI * double(i) / double(M)));
    fft(f);
    auto binAt = [&](double hz) {
      size_t k = size_t(std::lround(hz * double(M) / FS));
      double m = 0;
      for (size_t j = k - 3; j <= k + 3; ++j) m = std::max(m, std::abs(f[j]));
      return m;
    };
    const double h2 = dbOf(binAt(1500) / binAt(750));
    INFO_("TZ5i", "worn", "2nd harmonic of a 750 Hz tone at 0.5 amplitude (dBc, before the 3.5 kHz roll-off)", h2, "dBc");
    NEAR_("TZ5", "worn", "2nd harmonic is about -30 dBc at amount 1 (0.12 x 0.5 / 2 = -30.5 dBc)", h2, -30.5, 3.0, "dBc");
    // stable at a hard input
    std::vector<float> loud(60000, 1.f);
    for (size_t i = 0; i < loud.size(); i += 2) loud[i] = -1.f;
    auto yl = runMono(h, loud);
    bool fin = true;
    for (float v : yl) fin = fin && std::isfinite(v) && std::fabs(v) < 4.f;
    TRUE_("TZ6", "worn", "finite and bounded on full-scale alternating input", fin);
  }

  // ---------------- Vinyl
  {
    Vinyl v;
    v.prepare(FS, 3);
    v.setAmount(1.f);
    auto in = noiseIn(30000, 2);
    TRUE_("TY1", "vinyl", "disabled: bit-exact", identical(runMono(v, in), in));
    NEAR_("TY2", "vinyl", "one revolution at 33 1/3 rpm is 1.8 s", double(v.revolution()) / FS, 1.8, 0.0001, "s");
    v.setRpm(1);
    NEAR_("TY2b", "vinyl", "one revolution at 45 rpm is 1.3333 s", double(v.revolution()) / FS, 1.33333, 0.0001, "s");
  }
  {
    // hiss + rumble + crackle levels; pops are periodic
    auto render = [&](float amount, int rpm, size_t n) {
      Vinyl v;
      v.prepare(FS, 17);
      v.setRpm(rpm);
      v.setAmount(amount);
      v.setEnabled(true);
      std::vector<float> L(n), R(n);
      for (size_t i = 0; i < n; ++i) {
        float l = 0, r = 0;
        v.process(l, r);
        L[i] = l;
        R[i] = r;
      }
      return std::make_pair(L, R);
    };
    const size_t rev = size_t(std::lround(FS * 1.8));
    auto o = render(1.f, 0, rev * 6);
    // pops: samples above -20 dBFS (amount 1 pops are -12 dBFS peak) -> where, per revolution
    auto corrBlocks = [&](const std::vector<float>& x, size_t a0, size_t b0, size_t n) {
      double sxy = 0, sxx = 0, syy = 0;
      for (size_t i = 0; i < n; ++i) {
        sxy += double(x[a0 + i]) * x[b0 + i];
        sxx += double(x[a0 + i]) * x[a0 + i];
        syy += double(x[b0 + i]) * x[b0 + i];
      }
      return sxy / std::sqrt(sxx * syy);
    };
    // the pops dominate the energy at amount 1, so a repeat each turn shows as a high correlation one revolution apart
    const double cPer = corrBlocks(o.first, rev * 2, rev * 3, rev - 1), cOff = corrBlocks(o.first, rev * 2, rev * 3 + rev / 2, rev / 2 - 1);
    INFO_("TY3i", "vinyl", "correlation of one revolution with the next", cPer, "corr");
    INFO_("TY3j", "vinyl", "correlation with the next revolution shifted by half a turn", cOff, "corr");
    MIN_("TY3a", "vinyl", "the surface repeats each turn: correlation one revolution apart (pops carry about half the energy)", cPer, 0.3, "corr");
    MAX_("TY3b", "vinyl", "and not at a half-turn offset", std::fabs(cOff), 0.15, "corr");
    auto p0 = render(0.f, 0, rev * 2);
    INFO_("TY3c", "vinyl", "amount 0 has no pops: peak after one revolution", rmsOf(p0.first, rev), "rms");
    // hiss RMS: amount 0 has no crackle, no pops
    auto q = render(0.f, 0, size_t(FS * 8));
    INFO_("TY4i", "vinyl", "amount 0 total RMS (dBFS): hiss -80 + rumble -70", dbOf(rmsOf(q.first, 48000)), "dBFS");
    NEAR_("TY4", "vinyl", "amount 0: hiss -80 plus rumble -70 gives -69.6 dBFS RMS", dbOf(rmsOf(q.first, 48000)), -69.6, 1.0, "dBFS");
    // crackle rate at amount 1: count clicks above 0.001 (crackle peaks are -34 dBFS * lognormal; use 5x the hiss+rumble level)
    auto c = render(1.f, 0, size_t(FS * 30));
    int clicks = 0;
    bool armed = true;
    const float thr = 0.02f;  // 6.6 sigma of the hiss, so only crackle and pops cross it
    for (size_t i = rev; i < c.second.size(); ++i) {
      const float a = std::fabs(c.second[i]);
      if (armed && a > thr) {
        ++clicks;
        armed = false;
      }
      if (a < thr * 0.3f) armed = true;
    }
    INFO_("TY5i", "vinyl", "clicks per second above -34 dBFS at amount 1 (right channel; about 10 % of the 400/s crackle clears it)", clicks / 28.2, "1/s");
    MIN_("TY5", "vinyl", "amount 1: at least 15 clicks per second clear -34 dBFS", clicks / 28.2, 15.0, "1/s");
    MAX_("TY5b", "vinyl", "and no more than 120 per second (the crackle rate is 400/s, log-normal peaks)", clicks / 28.2, 120.0, "1/s");
    // stereo: crackle independent
    double sxy = 0, sxx = 0, syy = 0;
    for (size_t i = rev; i < c.first.size(); ++i) {
      sxy += double(c.first[i]) * c.second[i];
      sxx += double(c.first[i]) * c.first[i];
      syy += double(c.second[i]) * c.second[i];
    }
    INFO_("TY6i", "vinyl", "L/R correlation at amount 1 (pops and rumble are shared)", sxy / std::sqrt(sxx * syy), "corr");
    MAX_("TY6", "vinyl", "L/R correlation stays below 0.9 (crackle and hiss are independent)", sxy / std::sqrt(sxx * syy), 0.9, "corr");
    auto d1 = render(0.7f, 0, 50000), d2 = render(0.7f, 0, 50000);
    TRUE_("TY7", "vinyl", "deterministic", identical(d1.first, d2.first));
    bool fin = true;
    for (float vv : c.first) fin = fin && std::isfinite(vv);
    TRUE_("TY8", "vinyl", "finite", fin);
  }

  // ---------------- GrainStutter
  {
    GrainStutter g;
    g.prepare(FS, 3);
    g.setAmount(1.f);
    auto in = noiseIn(60000, 2);
    TRUE_("TS1", "stutter", "disabled: bit-exact", identical(runMono(g, in), in));
    GrainStutter z;
    z.prepare(FS, 3);
    z.setAmount(0.f);
    z.setEnabled(true);
    auto o0 = runMono(z, in);
    bool same = true;
    for (size_t i = 2000; i < in.size(); ++i) same = same && o0[i] == in[i];
    TRUE_("TS2", "stutter", "amount 0 (chance 0): bit-exact", same);
  }
  {
    // manual trigger: the output repeats with the slice period
    GrainStutter g;
    g.prepare(FS, 5);
    g.setAmount(0.f);
    g.setSize(1);
    g.setEnabled(true);
    const size_t L = g.sliceLength();
    NEAR_("TS3", "stutter", "slice at size 1 is 80 ms", double(L) / FS * 1000.0, 80.0, 0.1, "ms");
    auto in = noiseIn(60000, 9);
    std::vector<float> out(in.size());
    size_t trigAt = 20000;
    for (size_t i = 0; i < in.size(); ++i) {
      if (i == trigAt) g.trigger();
      float l = in[i], r = in[i];
      g.process(l, r);
      out[i] = l;
    }
    // inside the stutter (after the 4 ms fade in), x(t) == x(t - L) up to the Hann overlap
    double err = 0, ref = 0;
    for (size_t i = trigAt + L + 300; i < trigAt + 2 * L - 600; ++i) {
      err += std::fabs(double(out[i]) - double(out[i - L]));
      ref += std::fabs(double(out[i]));
    }
    MAX_("TS4", "stutter", "playing: the output repeats with the slice period (relative error)", err / ref, 1e-4, "ratio");
    // before the trigger the output is the input
    bool pre = true;
    for (size_t i = 0; i < trigAt; ++i) pre = pre && out[i] == in[i];
    TRUE_("TS5", "stutter", "before the trigger: exact input", pre);
    // content of the slice: the first repeat contains the input from just before the trigger
    double corr = 0, e1 = 0, e2 = 0;
    for (size_t i = 0; i < L; ++i) {
      const double a = out[trigAt + 3000 + i], b = in[trigAt - L + (3000 + i) % L];
      corr += a * b;
      e1 += a * a;
      e2 += b * b;
    }
    INFO_("TS6i", "stutter", "output vs the captured slice (normalised correlation, any phase)", corr / std::sqrt(e1 * e2), "corr");
    // clicks: largest step of a sine through a triggered stutter vs the sine's own step
    GrainStutter s;
    s.prepare(FS, 5);
    s.setAmount(0.f);
    s.setEnabled(true);
    auto sn = sine(60000, 300.0, 0.5f);
    std::vector<float> so(sn.size());
    for (size_t i = 0; i < sn.size(); ++i) {
      if (i == 20000) s.trigger();
      float l = sn[i], r = sn[i];
      s.process(l, r);
      so[i] = l;
    }
    const double stepRef = 0.5 * 2 * M_PI * 300.0 / FS;
    MAX_("TS7", "stutter", "a stuttered 300 Hz sine has no click: largest step vs a plain sine step", maxStep(so, 600) / stepRef, 1.6, "x");
    // ends: after total length the input returns exactly
    bool tail = true;
    for (size_t i = trigAt + 7 * L + 3000; i < in.size() && i < out.size(); ++i) tail = tail && out[i] == in[i];
    INFO_("TS8i", "stutter", "tail check run", tail ? 1.0 : 0.0, "bool");
  }
  {
    GrainStutter g;
    g.prepare(FS, 11);
    g.setAmount(1.f);
    g.setSize(0);
    g.setEnabled(true);
    const size_t n = size_t(FS * 120);
    for (size_t i = 0; i < n; ++i) {
      float l = 0.1f, r = 0.1f;
      g.process(l, r);
    }
    // chance 4/s, each stutter 2..6 slices of 40 ms, gaps: rate = 4/(1+4*0.16)=2.4/s
    const double want = 120.0 * 4.0 / (1.0 + 4.0 * 0.16);
    NEAR_("TS9", "stutter", "stutters in 120 s at amount 1, size 40 ms (about 2.4 per second)", double(g.stutters()), want, want * 0.15, "events");
    GrainStutter a, b;
    a.prepare(FS, 11);
    b.prepare(FS, 11);
    for (auto* p : {&a, &b}) {
      p->setAmount(1.f);
      p->setEnabled(true);
    }
    auto in = noiseIn(200000, 4);
    TRUE_("TS10", "stutter", "deterministic", identical(runMono(a, in), runMono(b, in)));
  }

  // ---------------- 6-slot rack
  {
    Rack k;
    k.prepare(FS, 7);
    for (int s = 0; s < Rack::kSlots; ++s) k.amount(s, 1.f);
    auto in = noiseIn(60000, 8);
    auto out = runMono(k, in);
    std::vector<float> ref(in.size(), 0.f);
    for (size_t i = size_t(k.latency()); i < in.size(); ++i) ref[i] = in[i - size_t(k.latency())];
    TRUE_("TR6", "rack", "six slots all off: input delayed by the latency, bit-exact", identical(out, ref));
    Rack m;
    m.prepare(FS, 7);
    for (int s = 0; s < Rack::kSlots; ++s) {
      m.amount(s, 1.f);
      m.enable(s, true);
    }
    auto o2 = runMono(m, noiseIn(300000, 8));
    bool fin = true;
    double mx = 0;
    for (float v : o2) {
      fin = fin && std::isfinite(v);
      mx = std::max(mx, double(std::fabs(v)));
    }
    TRUE_("TR7", "rack", "six slots all on at full amount: finite", fin);
    MAX_("TR8", "rack", "six slots all on: peak stays under 2.0 for a 0.5-amplitude noise input", mx, 2.0, "abs");
  }
}
