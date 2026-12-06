#include <cstdio>
#include <set>
#include "harness.h"
#include "zerog/dsp.h"

using namespace zerog;

static void dumpF32(const char* path, const std::vector<float>& v, size_t off, size_t n) {
  if (FILE* f = std::fopen(path, "wb")) {
    std::fwrite(v.data() + off, sizeof(float), n, f);
    std::fclose(f);
  }
}

static double dbRatio(double a, double b) { return 10.0 * std::log10(a / std::max(b, 1e-300)); }

void run_dsp() {
  const double fs = 48000.0;

  // ---------------- crusher
  {
    Crusher c;
    c.bits = 4;
    c.dither = false;
    c.rateDiv = 1;
    c.reset();
    std::set<float> levels;
    double maxOff = 0;
    for (int i = 0; i < 20000; ++i) {
      float x = -0.9f + 1.8f * float(i) / 19999.f;
      float y = c.process(x);
      levels.insert(y);
      maxOff = std::max(maxOff, double(std::fabs(y / 0.125f - std::round(y / 0.125f))));
    }
    MAX_("D1a", "crusher", "4 bit: at most 16 output levels", double(levels.size()), 16, "levels");
    MAX_("D1b", "crusher", "4 bit: outputs sit on the 0.125 grid", maxOff, 1e-4, "step");

    Crusher s;
    s.bits = 8;
    s.dither = false;
    s.reset();
    std::vector<float> in(48000), out(48000);
    double sig = 0, err = 0;
    for (int i = 0; i < 48000; ++i) {
      in[size_t(i)] = float(0.9 * std::sin(2.0 * kPiD * 997.3 * i / fs));
      out[size_t(i)] = s.process(in[size_t(i)]);
      sig += double(in[size_t(i)]) * in[size_t(i)];
      double e = double(out[size_t(i)]) - in[size_t(i)];
      err += e * e;
    }
    double snr = dbRatio(sig, err);
    NEAR_("D1c", "crusher", "8 bit sine SNR = 6.02N + 1.76 + 20log(0.9)", snr, 6.02 * 8 + 1.76 + 20 * std::log10(0.9), 1.5, "dB");
    dumpF32("out/crusher_in.f32", in, 0, in.size());
    dumpF32("out/crusher_out8.f32", out, 0, out.size());
    if (FILE* f = std::fopen("out/crusher_metrics.txt", "w")) {
      std::fprintf(f, "snr_db %.6f\n", snr);
      std::fclose(f);
    }

    Crusher r;
    r.bits = 24;
    r.rateDiv = 4;
    r.reset();
    bool held = true;
    std::vector<float> xs(64), ys(64);
    for (int i = 0; i < 64; ++i) {
      xs[size_t(i)] = float(i) * 0.01f;
      ys[size_t(i)] = r.process(xs[size_t(i)]);
    }
    for (int i = 0; i < 64; ++i)
      if (ys[size_t(i)] != xs[size_t(i / 4 * 4)]) held = false;
    TRUE_("D1d", "crusher", "rate /4: each input held for 4 samples", held);
    Crusher fr;
    fr.bits = 24;
    fr.rateDiv = 2.5f;
    fr.reset();
    std::set<float> distinct;
    for (int i = 0; i < 1000; ++i) distinct.insert(fr.process(float(i) * 0.001f));
    NEAR_("D1e", "crusher", "rate /2.5: 400 updates per 1000 samples", double(distinct.size()), 400, 1, "updates");

    Crusher d;
    d.bits = 8;
    d.dither = true;
    d.reset();
    const float step = 2.f / 256.f, dc = 0.3f * step;
    double acc = 0;
    const int N = 200000;
    for (int i = 0; i < N; ++i) acc += d.process(dc);
    NEAR_("D1f", "crusher", "TPDF dither keeps a 0.3 LSB DC level (mean/step)", acc / N / step, 0.3, 0.02, "LSB");
    Crusher nd;
    nd.bits = 8;
    nd.dither = false;
    nd.reset();
    double acc2 = 0;
    for (int i = 0; i < 1000; ++i) acc2 += nd.process(dc);
    NEAR_("D1g", "crusher", "without dither a 0.3 LSB DC level is lost (expected 0)", acc2, 0.0, 0.0, "sum");
  }

  // ---------------- oversampler
  {
    Oversampler<4> os;
    std::vector<float> ir(100);
    for (int n = 0; n < 100; ++n) ir[size_t(n)] = os.process(n == 0 ? 1.f : 0.f);
    int peak = int(std::max_element(ir.begin(), ir.end(), [](float a, float b) { return std::fabs(a) < std::fabs(b); }) - ir.begin());
    NEAR_("D2a", "oversampler", "impulse peak at the stated latency (32 samples)", peak, Oversampler<4>::kLatency, 0, "samples");
    double asym = 0;
    for (int k = 1; k <= 20; ++k) asym = std::max(asym, double(std::fabs(ir[size_t(32 - k)] - ir[size_t(32 + k)])));
    MAX_("D2b", "oversampler", "linear phase: impulse symmetric about the peak", asym, 1e-6, "abs");

    auto gainDb = [&](int bin) {
      Oversampler<4> o;
      const size_t N = 4096, total = N * 3;
      std::vector<float> x(total), y(total);
      for (size_t i = 0; i < total; ++i) {
        x[i] = float(0.5 * std::sin(2.0 * kPiD * double(bin) * double(i) / double(N)));
        y[i] = o.process(x[i]);
      }
      double sx = 0, sy = 0;
      for (size_t i = 2 * N; i < 3 * N; ++i) {
        sx += double(x[i]) * x[i];
        sy += double(y[i]) * y[i];
      }
      return dbRatio(sy, sx);
    };
    NEAR_("D2c", "oversampler", "passband 1 kHz gain", gainDb(85), 0.0, 0.1, "dB");
    NEAR_("D2d", "oversampler", "passband 10 kHz gain", gainDb(853), 0.0, 0.1, "dB");
    NEAR_("D2e", "oversampler", "passband 15 kHz gain", gainDb(1280), 0.0, 0.1, "dB");
    INFO_("D2f", "oversampler", "gain at 18 kHz", gainDb(1536), "dB");
    INFO_("D2g", "oversampler", "gain at 20 kHz", gainDb(1707), "dB");

    // alias test: tanh(4x) on a 9 kHz sine, with and without 4x oversampling
    const size_t N = 4096, total = 16384;
    std::vector<float> x(total), off(total), on(total);
    Oversampler<4> o4;
    for (size_t i = 0; i < total; ++i) {
      x[i] = float(0.8 * std::sin(2.0 * kPiD * 768.0 * double(i) / double(N)));
      off[i] = std::tanh(4.f * x[i]);
      on[i] = o4.process(x[i], [](float v) { return std::tanh(4.f * v); });
    }
    auto aliasDb = [&](const std::vector<float>& s) {
      auto P = powerSpectrum(s, total - N, N);
      double alias = 0;
      for (size_t k = 1; k <= N / 2; ++k)
        if (k != 768) alias += P[k];
      return dbRatio(alias, P[768]);
    };
    double aOff = aliasDb(off), aOn = aliasDb(on);
    INFO_("D2h", "oversampler", "alias level without oversampling (vs fundamental)", aOff, "dB");
    INFO_("D2i", "oversampler", "alias level with 4x oversampling (vs fundamental)", aOn, "dB");
    MIN_("D2j", "oversampler", "oversampling lowers aliasing by at least 40 dB", aOff - aOn, 40.0, "dB");
    dumpF32("out/alias_off.f32", off, total - N, N);
    dumpF32("out/alias_on.f32", on, total - N, N);
    if (FILE* f = std::fopen("out/alias_metrics.txt", "w")) {
      std::fprintf(f, "alias_off_db %.6f\nalias_on_db %.6f\nfund_bin 768\nN 4096\n", aOff, aOn);
      std::fclose(f);
    }
    INFO_("D2k", "oversampler", "MACs per input sample, 4x", Oversampler<4>::macsPerSample(), "MAC");
    INFO_("D2l", "oversampler", "MACs per input sample, 2x", Oversampler<2>::macsPerSample(), "MAC");
    // 2x also works
    Oversampler<2> o2;
    std::vector<float> on2(total);
    for (size_t i = 0; i < total; ++i) on2[i] = o2.process(x[i], [](float v) { return std::tanh(4.f * v); });
    INFO_("D2m", "oversampler", "alias level with 2x oversampling", aliasDb(on2), "dB");
  }

  // ---------------- limiter
  {
    // L1 ceiling holds on a rough signal with spikes
    Limiter lim(48000.f, -1.f, 80.f, 1.5f);
    Rng r(42);
    const int N = 48000 * 3;
    double maxAbs = 0;
    static const float amps[4] = {0.2f, 1.f, 2.f, 4.f};
    float amp = 1.f;
    for (int i = 0; i < N; ++i) {
      if (i % 4800 == 0) amp = amps[int(r.uniform() * 4.f) % 4];
      float s = amp * (0.7f * std::sin(2.f * kPi * 220.f * float(i) / 48000.f) + 0.3f * (r.uniform() * 2.f - 1.f));
      float l = s, rr = -0.8f * s;
      if (i % 7001 == 0) l = 8.f;  // single-sample spike
      lim.process(l, rr);
      maxAbs = std::max({maxAbs, double(std::fabs(l)), double(std::fabs(rr))});
    }
    MAX_("L1a", "limiter", "output never exceeds the ceiling (3 s rough signal, +18 dB spikes)", maxAbs, double(lim.ceiling()) * 1.000001, "lin");
    NEAR_("L1b", "limiter", "safety clamp never had to act", lim.clampHits(), 0, 0, "hits");

    // L2 transparent below the ceiling
    Limiter t(48000.f, -1.f, 80.f, 1.5f);
    std::vector<float> in(48000), out(48000);
    for (int i = 0; i < 48000; ++i) {
      in[size_t(i)] = 0.5f * std::sin(2.f * kPi * 440.f * float(i) / 48000.f);
      float a = in[size_t(i)], b = a;
      t.process(a, b);
      out[size_t(i)] = a;
    }
    double e = 0;
    for (int i = t.latency(); i < 48000; ++i) e = std::max(e, double(std::fabs(out[size_t(i)] - in[size_t(i - t.latency())])));
    MAX_("L2a", "limiter", "below ceiling: output = input delayed by the latency", e, 1e-6, "abs");

    // L3 gain smoothness (no clicks)
    Limiter g(48000.f, -1.f, 80.f, 1.5f);
    double maxStep = 0, prev = 1.0;
    for (int i = 0; i < 96000; ++i) {
      float a = ((i / 9600) % 2 ? 2.0f : 0.3f) * std::sin(2.f * kPi * 1000.f * float(i) / 48000.f), b = a;
      g.process(a, b);
      maxStep = std::max(maxStep, std::fabs(double(g.lastGain()) - prev));
      prev = g.lastGain();
    }
    MAX_("L3a", "limiter", "largest gain change per sample", maxStep, 0.015, "gain");

    // L4 stereo link keeps balance
    Limiter s(48000.f, -1.f, 80.f, 1.5f);
    double bal = 0;
    for (int i = 0; i < 48000; ++i) {
      float a = 3.f * std::sin(2.f * kPi * 330.f * float(i) / 48000.f), b = a / 3.f;
      s.process(a, b);
      bal = std::max(bal, double(std::fabs(a - 3.f * b)));
    }
    MAX_("L4a", "limiter", "stereo linked: L/R balance preserved", bal, 1e-5, "abs");

    // L5 release time constant
    Limiter rl(48000.f, -1.f, 80.f, 1.5f);
    std::vector<float> gains;
    const int burst = 4800, total = burst + 48000;
    for (int i = 0; i < total; ++i) {
      float amp = i < burst ? 4.f : 0.2f;
      float a = amp * std::sin(2.f * kPi * 1000.f * float(i) / 48000.f), b = a;
      rl.process(a, b);
      gains.push_back(rl.lastGain());
    }
    int t0 = burst + 2 * (rl.latency() + 1);
    double g0 = gains[size_t(t0)], target = 1.0 - (1.0 - g0) / std::exp(1.0);
    int k = t0;
    while (k < total && gains[size_t(k)] < target) ++k;
    NEAR_("L5a", "limiter", "release time constant (63 % recovery)", double(k - t0) / 48.0, 80.0, 6.4, "ms");
  }

  // ---------------- varispeed
  {
    std::vector<float> buf(192000);
    for (size_t i = 0; i < buf.size(); ++i) buf[i] = float(std::sin(2.0 * kPiD * 1000.0 * double(i) / fs));
    auto measure = [&](double speed) {
      VariSpeedReader rd(buf);
      rd.seek(100.0);
      const int n = 96000;
      std::vector<float> y(static_cast<size_t>(n));
      for (int i = 0; i < n; ++i) y[size_t(i)] = rd.read(speed);
      double first = -1, last = -1;
      int cnt = 0;
      for (int i = 1; i < n; ++i)
        if (y[size_t(i - 1)] < 0 && y[size_t(i)] >= 0) {
          double frac = -double(y[size_t(i - 1)]) / (double(y[size_t(i)]) - double(y[size_t(i - 1)]));
          double t = (double(i - 1) + frac) / fs;
          if (first < 0) first = t;
          last = t;
          ++cnt;
        }
      return double(cnt - 1) / (last - first);
    };
    NEAR_("D3a", "varispeed", "speed 1.5 -> 1500 Hz", measure(1.5), 1500.0, 1.0, "Hz");
    NEAR_("D3b", "varispeed", "speed 0.5 -> 500 Hz", measure(0.5), 500.0, 0.5, "Hz");
    NEAR_("D3c", "varispeed", "speed 44.1/48 -> 918.75 Hz", measure(44100.0 / 48000.0), 918.75, 0.5, "Hz");

    for (double f : {1000.0, 5000.0, 10000.0, 15000.0}) {
      std::vector<float> src(44100 * 2);
      for (size_t i = 0; i < src.size(); ++i) src[i] = float(0.8 * std::sin(2.0 * kPiD * f * double(i) / 44100.0));
      VariSpeedReader rd(src);
      double sig = 0, err = 0;
      for (int n = 0; n < 90000; ++n) {
        float y = rd.read(44100.0 / 48000.0);
        if (n < 100) continue;
        double ideal = 0.8 * std::sin(2.0 * kPiD * f * double(n) / fs);
        sig += ideal * ideal;
        err += (double(y) - ideal) * (double(y) - ideal);
      }
      double snr = dbRatio(sig, err);
      char id[16], name[96];
      std::snprintf(id, sizeof id, "D3r%d", int(f / 1000));
      std::snprintf(name, sizeof name, "44.1k -> 48k cubic resample SNR at %g Hz", f);
      if (f == 1000.0) record(id, "varispeed", name, snr, 60.0, 0, "dB", snr >= 60.0, "min");
      else INFO_(id, "varispeed", name, snr, "dB");
    }
    // tape stop
    double integ = 0, prev = 2.0;
    bool mono = true;
    const double dt = 1e-4;
    for (double t = 0; t < 1.5; t += dt) {
      double v = tapeStopSpeed(t, 1.0, 2.0);
      if (v > prev + 1e-12) mono = false;
      prev = v;
      integ += v * dt;
    }
    NEAR_("D4a", "tape stop", "distance travelled = T/(curve+1)", integ, 1.0 / 3.0, 1e-3, "s");
    TRUE_("D4b", "tape stop", "speed never rises, and is 0 after T", mono && tapeStopSpeed(1.2, 1.0, 2.0) == 0.0);
  }

  // ---- true peak: meter and limiter
  {
    const double k45 = kPiD / 4.0;
    std::vector<float> x(4096);
    for (size_t n = 0; n < x.size(); ++n) x[n] = float(std::sin(2.0 * kPiD * 0.25 * double(n) + k45));
    TruePeak tp;
    float tpk = 0.f, spk = 0.f;
    for (size_t n = 0; n < x.size(); ++n) {
      tpk = n > 300 ? std::max(tpk, tp.process(x[n])) : (tp.process(x[n]), tpk);
      if (n > 300) spk = std::max(spk, std::fabs(x[n]));
    }
    NEAR_("P1a", "truepeak", "fs/4 sine at 45 deg: sample peak is 0.707", spk, 0.7071, 0.001, "lin");
    NEAR_("P1b", "truepeak", "same signal: true peak reads 1.0 (+3.01 dB over sample peak)", tpk, 1.0, 0.01, "lin");
    // 4x interpolation can miss a peak by up to half a grid step: error <= -20log10(cos(pi f/4)) (BS.1770 limit).
    // Check measured error against that bound (+0.05 dB for filter ripple) from 0.05 to 0.4 fs, 12 phases each.
    double worstOver = -1e9, worstAt = 0;
    for (double f : {0.05, 0.13, 0.2, 0.25, 0.3, 0.35, 0.4}) {
      double bound = -20.0 * std::log10(std::cos(kPiD * f / 4.0));
      for (int k = 0; k < 12; ++k) {
        TruePeak t2;
        float pk = 0.f;
        for (int n = 0; n < 2000; ++n) {
          float v = t2.process(float(0.9 * std::sin(2.0 * kPiD * f * n + 0.52 * k)));
          if (n > 300) pk = std::max(pk, v);
        }
        double err = std::fabs(20.0 * std::log10(pk / 0.9));
        if (err - bound > worstOver) { worstOver = err - bound; worstAt = f; }
      }
    }
    MAX_("P1c", "truepeak", "sines 0.05-0.4 fs, 12 phases: worst error beyond the 4x grid bound", worstOver, 0.05, "dB");
    INFO_("P1d", "truepeak", "frequency (x fs) where that worst case happened", worstAt, "fs");

    // limiter, sample-peak mode vs true-peak mode, on a signal made of inter-sample peaks plus bursts
    auto makeSig = [&](std::vector<float>& l, std::vector<float>& r) {
      zerog::Rng rng(7);
      const size_t N = 48000 * 3;
      l.resize(N);
      r.resize(N);
      for (size_t n = 0; n < N; ++n) {
        double env = (n / 4800) % 3 == 0 ? 1.45 : 0.6;
        double a = env * std::sin(2.0 * kPiD * 0.25 * double(n) + k45);
        double b = 0.8 * std::sin(2.0 * kPiD * 0.0373 * double(n)) + 0.3 * (rng.uniform() - 0.5);
        l[n] = float(a);
        r[n] = float(env * 0.7 * b);
      }
    };
    std::vector<float> l0, r0;
    makeSig(l0, r0);
    for (int mode = 0; mode < 2; ++mode) {
      Limiter lim(48000.f, -1.f, 80.f, 1.5f);
      lim.setTruePeak(mode == 1);
      std::vector<float> ol, orr;
      for (size_t n = 0; n < l0.size(); ++n) {
        float a = l0[n], b = r0[n];
        lim.process(a, b);
        ol.push_back(a);
        orr.push_back(b);
      }
      // reference true peak with a different, brute-force method: windowed-sinc interpolation, 16 phases, 64 taps/side
      double refTp = 0, refSp = 0;
      for (size_t n = 400; n + 70 < ol.size(); ++n) {
        refSp = std::max(refSp, double(std::fabs(ol[n])));
        for (int ph = 1; ph < 16; ++ph) {
          double t = ph / 16.0, acc = 0;
          for (int k = -63; k <= 64; ++k) {
            double d = t - k;
            double sinc = std::sin(kPiD * d) / (kPiD * d);
            double w = 0.5 + 0.5 * std::cos(kPiD * d / 64.5);
            acc += double(ol[size_t(int(n) + k)]) * sinc * w;
          }
          refTp = std::max(refTp, std::fabs(acc));
        }
      }
      const double refTpDb = 20.0 * std::log10(refTp);
      if (mode == 0) {
        INFO_("P2a", "truepeak", "sample-peak limiter at -1 dBFS: output true peak (over = bad)", refTpDb, "dBTP");
      } else {
        MAX_("P2b", "truepeak", "true-peak limiter at -1: output true peak by independent 16x sinc", refTpDb, -1.0 + 0.1, "dBTP");
        NEAR_("P2c", "truepeak", "true-peak limiter: latency in samples = 72 + 18", lim.latency(), 90, 0, "samples");
        NEAR_("P2d", "truepeak", "true-peak limiter: safety clamp never had to act", lim.clampHits(), 0, 0, "hits");
        INFO_("P2e", "truepeak", "true-peak limiter: output sample peak", 20.0 * std::log10(refSp), "dBFS");
      }
    }
  }

  // ---- all-pass half-band 4x oversampler (from the user's OlliEQ tube.h), measured here, not assumed
  {
    const size_t N = 4096, total = 16384;
    auto aliasOf = [&](std::vector<float>& y) {
      auto P = powerSpectrum(y, total - N, N);
      double alias = 0;
      for (size_t k = 1; k <= N / 2; ++k)
        if (k != 768) alias += P[k];
      return dbRatio(alias, P[768]);
    };
    std::vector<float> y(total);
    HalfbandOversampler4 h;
    for (size_t i = 0; i < total; ++i)
      y[i] = h.process(float(0.8 * std::sin(2.0 * kPiD * 768.0 * double(i) / double(N))), [](float v) { return std::tanh(4.f * v); });
    const double aHb = aliasOf(y);
    INFO_("Q1a", "halfband", "alias level, tanh(4x) on 9 kHz, all-pass half-band 4x", aHb, "dB");
    MAX_("Q1b", "halfband", "alias level at least 40 dB below the fundamental (FIR 4x gives -81 dB)", aHb, -40.0, "dB");
    // flat magnitude, linear path: gain at several frequencies
    auto gainAt = [&](double bin) {
      HalfbandOversampler4 g;
      std::vector<float> z(total);
      for (size_t i = 0; i < total; ++i) z[i] = g.process(float(0.5 * std::sin(2.0 * kPiD * bin * double(i) / double(N))));
      auto P = powerSpectrum(z, total - N, N);
      return 10.0 * std::log10(P[size_t(bin)] / (0.25 * 0.25 * double(N) * double(N) / 4.0 * 1.0)) ;
    };
    // reference: same measure on the unprocessed sine
    auto refAt = [&](double bin) {
      std::vector<float> z(total);
      for (size_t i = 0; i < total; ++i) z[i] = float(0.5 * std::sin(2.0 * kPiD * bin * double(i) / double(N)));
      auto P = powerSpectrum(z, total - N, N);
      return 10.0 * std::log10(P[size_t(bin)] / (0.25 * 0.25 * double(N) * double(N) / 4.0 * 1.0));
    };
    double worst = 0;
    for (double b : {85.0, 853.0, 1280.0, 1500.0, 1700.0}) worst = std::max(worst, std::fabs(gainAt(b) - refAt(b)));
    MAX_("Q2a", "halfband", "linear path: gain error 1 kHz..20 kHz (bins 85..1700 of 4096 at 48k)", worst, 0.1, "dB");
    // impulse: finite, stable, decays
    HalfbandOversampler4 g2;
    double tail = 0;
    float v = g2.process(1.f);
    for (int n = 1; n < 4000; ++n) {
      v = g2.process(0.f);
      if (n > 3000) tail = std::max(tail, double(std::fabs(v)));
    }
    MAX_("Q3a", "halfband", "impulse response has died away after 3000 samples", tail, 1e-6, "lin");
  }

  // ---- true peak with 2x interpolation and a -2.3 dBFS ceiling (the chosen setting), tones up to 0.45 fs
  {
    const double ceilDb = -2.3;
    double worstOver = -1e9, worstTp = -1e9, worstTp40 = -1e9;
    for (double f : {0.05, 0.1, 0.15, 0.2, 0.25, 0.3, 0.35, 0.4, 0.45}) {
      const double bound = -20.0 * std::log10(std::cos(kPiD * f / 2.0));  // 2x grid bound
      double worstThis = -1e9;
      for (int k = 0; k < 8; ++k) {
        Limiter lim(48000.f, float(ceilDb), 80.f, 1.5f);
        lim.setTruePeak(true, 2);
        std::vector<float> o;
        for (int n = 0; n < 12000; ++n) {
          float a = float(1.6 * std::sin(2.0 * kPiD * f * n + 0.8 * k)), b = a;
          lim.process(a, b);
          o.push_back(a);
        }
        double tp = 0;
        for (size_t n = 3000; n + 70 < o.size(); ++n)
          for (int ph = 0; ph < 16; ++ph) {
            double t = ph / 16.0, acc = 0;
            for (int q = -63; q <= 64; ++q) {
              double d = t - q;
              double sinc = d == 0 ? 1.0 : std::sin(kPiD * d) / (kPiD * d);
              acc += double(o[size_t(int(n) + q)]) * sinc * (0.5 + 0.5 * std::cos(kPiD * d / 64.5));
            }
            tp = std::max(tp, std::fabs(acc));
          }
        const double tpDb = 20.0 * std::log10(tp);
        worstThis = std::max(worstThis, tpDb);
        worstOver = std::max(worstOver, tpDb - ceilDb - bound);
      }
      worstTp = std::max(worstTp, worstThis);
      if (f <= 0.401) worstTp40 = std::max(worstTp40, worstThis);
      char id[16], nm[96];
      std::snprintf(id, sizeof id, "P3f%02d", int(f * 100 + 0.5));
      std::snprintf(nm, sizeof nm, "2x TP limiter at -2.3: worst output true peak, tone at %.2f fs (%.0f Hz)", f, f * 48000);
      INFO_(id, "truepeak2x", nm, worstThis, "dBTP");
    }
    MAX_("P3a", "truepeak2x", "2x TP limiter, ceiling -2.3: worst overshoot beyond the 2x grid bound (0.05-0.45 fs)", worstOver, 0.05, "dB");
    MAX_("P3b", "truepeak2x", "2x TP limiter, ceiling -2.3: worst output true peak, tones up to 0.4 fs (19.2 kHz)", worstTp40, -0.3, "dBTP");
    INFO_("P3d", "truepeak2x", "worst output true peak over all tones up to 0.45 fs", worstTp, "dBTP");
  }

  // ---- 2x true-peak limiter at -2.3 on short bursts: an isolated peak is where the 2x detector under-reads most
  {
    double worstAll = -1e9;
    for (double f : {0.1, 0.2, 0.25, 0.3, 0.35, 0.4, 0.45}) {
      double worst = -1e9;
      for (int k = 0; k < 32; ++k) {
        Limiter lim(48000.f, -2.3f, 80.f, 1.5f);
        lim.setTruePeak(true, 2);
        std::vector<float> o;
        for (int n = 0; n < 3000; ++n) {
          const double x = (n - 1500) / 12.0, w = std::fabs(x) < 1 ? 0.5 + 0.5 * std::cos(kPiD * x) : 0.0;  // 24-sample Hann burst
          float a = float(1.6 * w * std::sin(2.0 * kPiD * f * (n - 1500) + k * 0.196)), b = a;
          lim.process(a, b);
          o.push_back(a);
        }
        double tp = 0;
        for (size_t n = 1400; n < 1700; ++n)
          for (int ph = 0; ph < 16; ++ph) {
            double t = ph / 16.0, acc = 0;
            for (int q = -63; q <= 64; ++q) {
              double d = t - q;
              double sinc = d == 0 ? 1.0 : std::sin(kPiD * d) / (kPiD * d);
              acc += double(o[size_t(int(n) + q)]) * sinc * (0.5 + 0.5 * std::cos(kPiD * d / 64.5));
            }
            tp = std::max(tp, std::fabs(acc));
          }
        worst = std::max(worst, 20.0 * std::log10(tp));
      }
      worstAll = std::max(worstAll, worst);
      char id[16], nm[96];
      std::snprintf(id, sizeof id, "P4f%02d", int(f * 100 + 0.5));
      std::snprintf(nm, sizeof nm, "2x TP limiter at -2.3: worst true peak of a 24-sample burst at %.2f fs", f);
      INFO_(id, "truepeak2x", nm, worst, "dBTP");
    }
    MAX_("P4a", "truepeak2x", "2x TP limiter at -2.3: worst true peak of isolated bursts, 0.1-0.45 fs (4.8-21.6 kHz)", worstAll, -0.5, "dBTP");
  }
}
