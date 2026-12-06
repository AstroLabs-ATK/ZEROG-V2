// Tests for include/zerog/summerchain.h (CH1-CH24).
#include <chrono>
#include <cmath>
#include <string>
#include <vector>
#include "harness.h"
#include "zerog/summerchain.h"
using namespace zerog;
static const double kPiC = 3.14159265358979323846;
static uint32_t gsc = 424242u;
static float rndC() { gsc ^= gsc << 13; gsc ^= gsc >> 17; gsc ^= gsc << 5; return float(gsc >> 8) * (1.0f / 16777216.0f) * 2.f - 1.f; }

namespace {
struct Rig {
  chain::Chain c; int n; std::vector<std::vector<float>> l, r;
  Rig(int stems, double sr = 48000.0, int os = 1) : n(stems) { c.prepare(sr, stems, false, os); l.resize(size_t(stems)); r.resize(size_t(stems)); }
  // runs all stems through the chain with the given block size; returns the output trimmed of the chain latency
  void run(size_t frames, size_t block, std::vector<float>& oL, std::vector<float>& oR) {
    const int lat = c.latency(); const size_t total = frames + size_t(lat);
    std::vector<std::vector<float>> pl(size_t(n), std::vector<float>(total, 0.f)), pr = pl;
    for (int i = 0; i < n; ++i) for (size_t k = 0; k < frames && k < l[size_t(i)].size(); ++k) { pl[size_t(i)][k] = l[size_t(i)][k]; pr[size_t(i)][k] = r[size_t(i)].empty() ? l[size_t(i)][k] : r[size_t(i)][k]; }
    std::vector<float> aL(total), aR(total);
    for (size_t s = 0; s < total; s += block) {
      const size_t m = std::min(block, total - s); const size_t cnt = size_t(n); std::vector<const float*> a(cnt), b(cnt);
      for (int i = 0; i < n; ++i) { a[size_t(i)] = pl[size_t(i)].data() + s; b[size_t(i)] = pr[size_t(i)].data() + s; }
      c.process(a.data(), b.data(), m, aL.data() + s, aR.data() + s);
    }
    oL.assign(aL.begin() + lat, aL.end()); oR.assign(aR.begin() + lat, aR.end());
  }
};
void fillSine(std::vector<float>& v, size_t n, double hz, double dbfs, double sr = 48000.0, double ph = 0.0) { v.resize(n); const double a = std::pow(10.0, dbfs / 20.0); for (size_t i = 0; i < n; ++i) v[i] = float(a * std::sin(2 * kPiC * hz * double(i) / sr + ph)); }
double tone(const std::vector<float>& x, size_t from, size_t m, double hz, double sr = 48000.0) { double re = 0, im = 0; for (size_t i = 0; i < m; ++i) { const double p = 2 * kPiC * hz * double(from + i) / sr; re += x[from + i] * std::cos(p); im += x[from + i] * std::sin(p); } return 2 * std::sqrt(re * re + im * im) / double(m); }
double thdOf(const std::vector<float>& x, double hz, size_t from, size_t m) { const double f = tone(x, from, m, hz); double s = 0; for (int h = 2; h <= 9; ++h) { const double a = tone(x, from, m, hz * h); s += a * a; } return 20 * std::log10(std::sqrt(s) / f + 1e-12); }
double rmsDb(const std::vector<float>& x, size_t from, size_t m) { double s = 0; for (size_t i = 0; i < m; ++i) s += double(x[from + i]) * x[from + i]; return 10 * std::log10(s / double(m) + 1e-30); }
}  // namespace

void run_summer_chain() {
  const size_t N = 24000;
  // CH1 Reference with unity trims is the plain 64-bit sum, bit for bit (after the latency)
  {
    Rig g(3); chain::Settings s; s.reference = true; s.limiterOn = true; g.c.set(s);
    for (int i = 0; i < 3; ++i) { g.l[size_t(i)].resize(N); g.r[size_t(i)].resize(N); for (size_t k = 0; k < N; ++k) { g.l[size_t(i)][k] = 0.3f * rndC(); g.r[size_t(i)][k] = 0.3f * rndC(); } }
    std::vector<float> oL, oR; g.run(N, 300, oL, oR); bool same = oL.size() >= N;
    for (size_t k = 0; k < N && same; ++k) { double a = 0, b = 0; for (int i = 0; i < 3; ++i) { a += double(g.l[size_t(i)][k]); b += double(g.r[size_t(i)][k]); } same = oL[k] == float(a) && oR[k] == float(b); }
    TRUE_("CH1", "summer_chain", "Reference mode with unity trims is bit-identical to the plain 64-bit sum (3 stereo stems, 300-frame blocks)", same);
    INFO_("CH1b", "summer_chain", "chain latency (limiter lookahead + true-peak)", double(g.c.latency()), "samples");
  }
  // CH2 a stem at 44.1 kHz is resampled to 48 kHz and an impulse keeps its time
  {
    std::vector<float> in(4410, 0.f); in[1000] = 1.f; chain::Stem st; const bool ok = chain::prepareStem(in.data(), in.size(), 1, 44100, 48000, st);
    size_t pk = 0; float best = 0; for (size_t i = 0; i < st.l.size(); ++i) if (std::fabs(st.l[i]) > best) { best = std::fabs(st.l[i]); pk = i; }
    TRUE_("CH2a", "summer_chain", "44.1 to 48 kHz: output length is round(frames * 48000/44100)", ok && st.l.size() == size_t(4410.0 * 48000.0 / 44100.0 + 0.5));
    MAX_("CH2b", "summer_chain", "an impulse at 1000/44100 s lands within 1 frame of 1088 at 48 kHz", std::fabs(double(pk) - 1088.0), 1.0, "frames");
    std::vector<float> in2(9600, 0.f); in2[2000] = 1.f; chain::Stem s2; chain::prepareStem(in2.data(), in2.size(), 1, 96000, 48000, s2); size_t p2 = 0; float b2 = 0; for (size_t i = 0; i < s2.l.size(); ++i) if (std::fabs(s2.l[i]) > b2) { b2 = std::fabs(s2.l[i]); p2 = i; }
    MAX_("CH2c", "summer_chain", "96 to 48 kHz: an impulse at 2000 lands within 1 frame of 1000", std::fabs(double(p2) - 1000.0), 1.0, "frames");
    TRUE_("CH2d", "summer_chain", "bad arguments (null, zero frames, 3 channels, rate 0) are refused", !chain::prepareStem(nullptr, 5, 1, 44100, 48000, st) && !chain::prepareStem(in.data(), 0, 1, 44100, 48000, st) && !chain::prepareStem(in.data(), 5, 3, 44100, 48000, st) && !chain::prepareStem(in.data(), 5, 1, 0, 48000, st));
  }
  // CH3 a mono source is centred with the -3 dB pan law; stereo balance at centre is unity
  {
    Rig g(1); chain::Settings s; s.reference = true; g.c.set(s); chain::StemSettings ss; ss.monoSource = true; g.c.setStem(0, ss); fillSine(g.l[0], N, 1000, -12);
    std::vector<float> oL, oR; g.run(N, 256, oL, oR);
    MAX_("CH3a", "summer_chain", "mono source at pan 0 sits at -3.01 dB in both channels", std::fabs(rmsDb(oL, 4800, 9600) - rmsDb(g.l[0], 4800, 9600) + 3.0103) + std::fabs(rmsDb(oR, 4800, 9600) - rmsDb(oL, 4800, 9600)), 0.01, "dB");
    Rig h(1); h.c.set(s); chain::StemSettings sb; sb.pan = 1.f; h.c.setStem(0, sb); h.l[0] = g.l[0]; h.r[0] = g.l[0]; std::vector<float> aL, aR; h.run(N, 256, aL, aR);
    TRUE_("CH3b", "summer_chain", "stereo balance hard right silences the left channel and leaves the right at unity", rmsDb(aL, 4800, 9600) < -250 + 0 || tone(aL, 4800, 9600, 1000) < 1e-9);
    MAX_("CH3c", "summer_chain", "stereo balance hard right leaves the right channel at unity", std::fabs(rmsDb(aR, 4800, 9600) - rmsDb(g.l[0], 4800, 9600)), 0.001, "dB");
  }
  // CH4 project length and delayed reads
  {
    chain::Stem s; s.l.assign(1000, 0.5f); s.r.assign(1000, 0.25f); float a[8], b[8]; chain::fetchDelayed(s, 3, 0, 8, a, b); const bool lead = a[0] == 0.f && a[2] == 0.f && a[3] == 0.5f && b[3] == 0.25f;
    chain::fetchDelayed(s, 0, 996, 8, a, b); const bool tail = a[3] == 0.5f && a[4] == 0.f && b[7] == 0.f; chain::fetchDelayed(s, -5, 0, 4, a, b);
    TRUE_("CH4a", "summer_chain", "fetchDelayed: zeros before a delayed start and after the end, advance for negative delay", lead && tail && a[0] == 0.5f);
    TRUE_("CH4b", "summer_chain", "project length is the longest stem including its delay, never negative", chain::projectLength({1000, 2500, 40}, {0, -100, 0}) == 2400 && chain::projectLength({10}, {-50}) == 0 && chain::projectLength({}, {}) == 0);
  }
  // CH5 solo and mute
  {
    Rig g(3); chain::Settings s; s.reference = true; g.c.set(s); for (int i = 0; i < 3; ++i) { fillSine(g.l[size_t(i)], N, 500.0 * (i + 1), -20); }
    chain::StemSettings a, b, c; b.solo = true; g.c.setStem(0, a); g.c.setStem(1, b); g.c.setStem(2, c); std::vector<float> oL, oR; g.run(N, 256, oL, oR);
    double err = 0; for (size_t k = 0; k < N; ++k) err = std::max(err, double(std::fabs(oL[k] - g.l[1][k])));
    TRUE_("CH5a", "summer_chain", "solo wins: only the soloed stem is heard", err < 1e-7);
    b.mute = true; g.c.setStem(1, b); g.run(N, 256, oL, oR); double mx = 0; for (size_t k = 0; k < N; ++k) mx = std::max(mx, double(std::fabs(oL[k])));
    TRUE_("CH5b", "summer_chain", "a muted soloed stem is silent and the other stems stay silent", mx == 0.0);
    a.solo = false; b.solo = false; b.mute = false; c.mute = true; g.c.setStem(0, a); g.c.setStem(1, b); g.c.setStem(2, c); g.run(N, 256, oL, oR); err = 0; for (size_t k = 0; k < N; ++k) err = std::max(err, double(std::fabs(oL[k] - (g.l[0][k] + g.l[1][k]))));
    TRUE_("CH5c", "summer_chain", "mute removes only that stem", err < 1e-6);
  }
  // CH6 mono-below keeps the mono sum intact and removes low side energy
  {
    Rig g(1); chain::Settings s; s.reference = true; g.c.set(s); chain::StemSettings ss; ss.monoBelowHz = 200.f; g.c.setStem(0, ss);
    std::vector<float> m, sd; fillSine(m, N, 1000, -20); fillSine(sd, N, 50, -20); g.l[0].resize(N); g.r[0].resize(N); for (size_t k = 0; k < N; ++k) { g.l[0][k] = m[k] + sd[k]; g.r[0][k] = m[k] - sd[k]; }
    std::vector<float> oL, oR; g.run(N, 256, oL, oR); double e = 0; for (size_t k = 0; k < N; ++k) e = std::max(e, double(std::fabs((oL[k] + oR[k]) - (g.l[0][k] + g.r[0][k]))));
    MAX_("CH6a", "summer_chain", "mono-below leaves the mono sum (L+R) unchanged", e, 1e-5, "");
    std::vector<float> side(N); for (size_t k = 0; k < N; ++k) side[k] = 0.5f * (oL[k] - oR[k]);
    MIN_("CH6b", "summer_chain", "side content at 50 Hz drops by at least 12 dB with mono-below at 200 Hz", 20 * std::log10(0.1 * 0.5 / (tone(side, 12000, 12000, 50) + 1e-12) * 2.0 / 2.0), 12.0, "dB");
    MAX_("CH6c", "summer_chain", "the side signal at 1 kHz is untouched by mono-below 200 Hz (no side there: mono tone stays in the mono sum)", std::fabs(tone(oL, 12000, 12000, 1000) - tone(g.l[0], 12000, 12000, 1000)), 0.005, "");
  }
  // CH7 limiter: the output stays below the ceiling, measured at 8x
  {
    Rig g(2, 48000.0, 4); chain::Settings s; s.ceilingDb = -1.f; s.limiterOn = true; g.c.set(s); g.c.setGainDb(0.0, true);
    for (int i = 0; i < 2; ++i) { g.l[size_t(i)].resize(N * 2); g.r[size_t(i)].resize(N * 2); }
    for (size_t k = 0; k < N * 2; ++k) { const double t = double(k) / 48000.0; const float x = float(0.9 * std::sin(2 * kPiC * 997 * t) + 0.5 * std::sin(2 * kPiC * 17000 * t)); g.l[0][k] = x; g.r[0][k] = x * 0.9f; g.l[1][k] = 0.8f * rndC(); g.r[1][k] = 0.8f * rndC(); }
    std::vector<float> oL, oR; g.run(N * 2, 512, oL, oR);
    resample::Polyphase up; up.init(48000, 384000, 128); std::vector<float> st(oL.size() * 2); for (size_t k = 0; k < oL.size(); ++k) { st[2 * k] = oL[k]; st[2 * k + 1] = oR[k]; }
    std::vector<float> o(up.outCapacityFor(oL.size()) * 2 + 64); const size_t cnt = up.process(st.data(), oL.size(), o.data(), o.size() / 2); double pk = 0; for (size_t k = 2000 * 8; k < cnt * 2; ++k) pk = std::max(pk, double(std::fabs(o[k])));
    double sp = 0; for (size_t k = 0; k < oL.size(); ++k) sp = std::max(sp, double(std::max(std::fabs(oL[k]), std::fabs(oR[k]))));
    MAX_("CH7a", "summer_chain", "sample peak of a hot mix never exceeds the -1 dBFS ceiling", 20 * std::log10(sp + 1e-12), -1.0 + 1e-4, "dBFS");
    MAX_("CH7b", "summer_chain", "true peak (8x polyphase) stays within 0.2 dB of the -1 dBFS ceiling", 20 * std::log10(pk + 1e-12), -0.8, "dBTP");
  }
  // CH8 all-zero stems: all-zero out, no NaN, report clean
  {
    Rig g(4); chain::Settings s; s.iron = s.tube = s.eqOn = s.voicingOn = s.dynOn = s.compOn = s.tapeOn = s.widthOn = true; s.width = 1.5f; g.c.set(s);
    for (int i = 0; i < 4; ++i) { g.l[size_t(i)].assign(N, 0.f); } std::vector<float> oL, oR; g.run(N, 256, oL, oR); bool z = true; for (size_t k = 0; k < oL.size(); ++k) z = z && std::fabs(oL[k]) < 1e-20f && std::fabs(oR[k]) < 1e-20f;
    TRUE_("CH8", "summer_chain", "all-zero stems with every stage on give silence, no NaN", z);
  }
  // CH9 a stem with NaN and Inf does not contaminate the sum and is flagged
  {
    Rig g(2); chain::Settings s; s.iron = s.compOn = true; g.c.set(s); fillSine(g.l[0], N, 440, -18); fillSine(g.l[1], N, 880, -18); g.l[1][5000] = NAN; g.l[1][5001] = INFINITY;
    std::vector<float> oL, oR; g.run(N, 256, oL, oR); bool fin = true; for (size_t k = 0; k < oL.size(); ++k) fin = fin && std::isfinite(oL[k]) && std::isfinite(oR[k]);
    TRUE_("CH9a", "summer_chain", "NaN and Inf in one stem leave a finite output", fin);
    TRUE_("CH9b", "summer_chain", "the report flags the bad stem and not the good one", g.c.report().stem[1].nonFinite >= 2 && g.c.report().stem[0].nonFinite == 0);
  }
  // CH10 correlation guard reports a polarity-opposed pair
  {
    Rig g(3); chain::Settings s; s.reference = true; g.c.set(s); g.l[0].resize(N); g.l[1].resize(N); g.l[2].resize(N); for (size_t k = 0; k < N; ++k) { const float x = 0.3f * rndC(); g.l[0][k] = x; g.l[1][k] = -x; g.l[2][k] = 0.3f * rndC(); }
    std::vector<float> oL, oR; g.run(N, 256, oL, oR); const chain::Report r = g.c.finishReport();
    TRUE_("CH10", "summer_chain", "an inverted copy is reported as the minimum pair correlation < -0.8 for stems 1 and 2", r.minPairCorr < -0.8 && r.pairA == 0 && r.pairB == 1);
  }
  // CH11 calibration level: stems at different levels see the same colour when calibrated to their level
  {
    double t[2];
    for (int k = 0; k < 2; ++k) {
      const double lvl = k == 0 ? -30.0 : -6.0; Rig g(1); chain::Settings s; s.calLevelDbfs = lvl; s.limiterOn = false; g.c.set(s);
      chain::StemSettings ss; ss.depth = stage::Depth::Medium; ss.clipGainDb = 6.f; g.c.setStem(0, ss); fillSine(g.l[0], 48000, 1000, lvl); std::vector<float> oL, oR; g.run(48000, 256, oL, oR); t[k] = thdOf(oL, 1000, 24000, 24000);
    }
    MAX_("CH11", "summer_chain", "clip-stage THD of a -30 dBFS stem (cal -30) and a -6 dBFS stem (cal -6) agree within 3 dB at the same clip gain", std::fabs(t[0] - t[1]), 3.0, "dB");
    INFO_("CH11b", "summer_chain", "THD at cal -30 / cal -6 (+6 dB clip gain, Medium op-amp)", t[0], "dB");
  }
  // CH12 delay estimation: 37 samples recovered, subtraction cancels
  {
    const size_t n = 8000; std::vector<float> a(n), b(n, 0.f); for (size_t k = 0; k < n; ++k) a[k] = rndC(); for (size_t k = 37; k < n; ++k) b[k] = a[k - 37];
    double conf = 0; const int d = chain::estimateOffset(a.data(), b.data(), n, 2048, &conf); chain::Stem sb; sb.l = b; sb.r = b; std::vector<float> fl(n), fr(n); chain::fetchDelayed(sb, -d, 0, n, fl.data(), fr.data());
    double res = 0; for (size_t k = 0; k < n - 100; ++k) res = std::max(res, double(std::fabs(fl[k] - a[k])));
    TRUE_("CH12a", "summer_chain", "a stem delayed by 37 samples is recovered as +37", d == 37);
    MAX_("CH12b", "summer_chain", "advancing the stem by the estimate cancels against the reference", res, 1e-6, "");
    std::vector<float> c2(n, 0.f); for (size_t k = 0; k + 55 < n; ++k) c2[k] = a[k + 55];
    TRUE_("CH12c", "summer_chain", "a stem that leads by 55 samples is recovered as -55", chain::estimateOffset(a.data(), c2.data(), n, 2048) == -55);
  }
  // CH13 uncorrelated stems report no confident offset
  {
    std::vector<float> a(8000), b(8000), z(8000, 0.f); for (size_t k = 0; k < 8000; ++k) { a[k] = rndC(); b[k] = rndC(); }
    double conf = 0; const int d = chain::estimateOffset(a.data(), b.data(), 8000, 2048, &conf);
    TRUE_("CH13a", "summer_chain", "uncorrelated noise gives no confident offset", d == chain::kNoOffset);
    TRUE_("CH13b", "summer_chain", "silence and null input give no offset", chain::estimateOffset(a.data(), z.data(), 8000, 100) == chain::kNoOffset && chain::estimateOffset(nullptr, b.data(), 8000, 100) == chain::kNoOffset);
    INFO_("CH13c", "summer_chain", "peak normalised correlation of independent noise at +-2048 lags", conf, "");
  }
  // CH14 resampler quality: residual of in-band tones and rejection of out-of-band tones
  {
    double worstRes = -999, worstAlias = -999; const struct { uint32_t in; double hz; bool inBand; } cases[] = {{44100, 1000, true}, {44100, 10000, true}, {44100, 18000, true}, {44100, 20000, true}, {96000, 1000, true}, {96000, 18000, true}, {96000, 30000, false}, {96000, 40000, false}, {88200, 30000, false}};
    for (const auto& cs : cases) {
      const size_t n = size_t(cs.in) * 2; std::vector<float> in(n); for (size_t k = 0; k < n; ++k) in[k] = float(0.5 * std::sin(2 * kPiC * cs.hz * double(k) / double(cs.in))); chain::Stem st; chain::prepareStem(in.data(), n, 1, cs.in, 48000, st);
      const size_t from = 20000, m = 48000;
      if (cs.inBand) {
        // best-fit sine at cs.hz (phase free): residual power relative to the tone
        double re = 0, im = 0; for (size_t i = 0; i < m; ++i) { const double p = 2 * kPiC * cs.hz * double(from + i) / 48000.0; re += st.l[from + i] * std::cos(p); im += st.l[from + i] * std::sin(p); } re *= 2.0 / double(m); im *= 2.0 / double(m);
        double res = 0, sig = 0; for (size_t i = 0; i < m; ++i) { const double p = 2 * kPiC * cs.hz * double(from + i) / 48000.0; const double fit = re * std::cos(p) + im * std::sin(p); const double d = st.l[from + i] - fit; res += d * d; sig += fit * fit; }
        const double db = 10 * std::log10(res / sig + 1e-30); worstRes = std::max(worstRes, db);
      } else {
        double e = 0; for (size_t i = 0; i < m; ++i) e += double(st.l[from + i]) * st.l[from + i]; const double db = 10 * std::log10(e / double(m) / (0.5 * 0.25) + 1e-30); worstAlias = std::max(worstAlias, db);
      }
    }
    INFO_("CH14a", "summer_chain", "worst residual (distortion + images + noise) of in-band tones through the resampler", worstRes, "dB");
    INFO_("CH14b", "summer_chain", "worst alias level of out-of-band tones (30 and 40 kHz into 48 kHz)", worstAlias, "dB");
    MAX_("CH14c", "summer_chain", "in-band tones come out with residual below -60 dB", worstRes, -60.0, "dB");
    MAX_("CH14d", "summer_chain", "out-of-band tones are rejected by at least 60 dB", worstAlias, -60.0, "dB");
  }
  // CH15 Amount 0 equals the reference sum
  {
    chain::Settings s; s.amount = 0.f; s.iron = s.tube = s.eqOn = s.voicingOn = s.compOn = s.tapeOn = s.dynOn = true; s.voicing.amount = 1.f; s.ceilingDb = 0.f; s.busMode = bus::Mode::Voltage; s.eq.a.lowBoost = 6;
    Rig g(3); g.c.set(s); chain::StemSettings ss; ss.depth = stage::Depth::Strong; ss.clipGainDb = 6.f; for (int i = 0; i < 3; ++i) { g.c.setStem(i, ss); fillSine(g.l[size_t(i)], N, 300.0 * (i + 1), -20); g.r[size_t(i)] = g.l[size_t(i)]; }
    Rig h(3); chain::Settings sr; sr.reference = true; h.c.set(sr); for (int i = 0; i < 3; ++i) { h.l[size_t(i)] = g.l[size_t(i)]; h.r[size_t(i)] = g.r[size_t(i)]; }
    std::vector<float> aL, aR, bL, bR; g.run(N, 256, aL, aR); h.run(N, 256, bL, bR); double e = 0, p = 0; for (size_t k = 2000; k < N; ++k) { e += double(aL[k] - bL[k]) * (aL[k] - bL[k]); p += double(bL[k]) * bL[k]; }
    MAX_("CH15", "summer_chain", "Amount 0 with every colour stage on matches the Reference sum within 0.01 dB (error power vs signal)", 10 * std::log10(e / (p + 1e-30) + 1e-30), -58.8, "dB");
  }
  // CH16 3-band dynamics off is exact bypass; on at amount 0 too
  {
    chain::Settings a; a.limiterOn = false; Rig g(1); g.c.set(a); fillSine(g.l[0], N, 1000, -10); std::vector<float> oA, oR; g.run(N, 256, oA, oR);
    chain::Settings b = a; b.dynOn = true; b.dynAmount = 0.f; Rig h(1); h.c.set(b); h.l[0] = g.l[0]; std::vector<float> oB; h.run(N, 256, oB, oR);
    bool same = true; for (size_t k = 0; k < N; ++k) same = same && oA[k] == oB[k];
    TRUE_("CH16", "summer_chain", "dynamics with amount 0 is bit-identical to dynamics off", same);
  }
  // CH17 crossover bands sum flat below threshold
  {
    double worst = 0; for (double f : {60.0, 100.0, 150.0, 220.0, 1000.0, 2500.0, 3000.0, 3600.0, 8000.0}) {
      chain::Settings a; a.limiterOn = false; a.dynOn = true; a.dynAmount = 1.f; Rig g(1); g.c.set(a); chain::StemSettings ss; g.c.setStem(0, ss);
      fillSine(g.l[0], 96000, f, -50); std::vector<float> oL, oR; g.run(96000, 256, oL, oR);
      Rig ref(1); chain::Settings rs; rs.limiterOn = false; ref.c.set(rs); ref.l[0] = g.l[0]; std::vector<float> rL; ref.run(96000, 256, rL, oR);
      worst = std::max(worst, std::fabs(20 * std::log10(tone(oL, 48000, 24000, f) / tone(rL, 48000, 24000, f))));
    }
    MAX_("CH17", "summer_chain", "with dynamics on and the signal below threshold, 60 Hz..8 kHz come out within 0.1 dB of the dynamics-off path (the clip stage is common to both)", worst, 0.1, "dB");
  }
  // CH18 width: mono sum unchanged, mid-band side widened, bass side untouched; master mono-below
  {
    chain::Settings a; a.limiterOn = false; a.widthOn = true; a.width = 2.f; Rig g(1); g.c.set(a);
    std::vector<float> m, s1, s2; fillSine(m, 48000, 700, -20); fillSine(s1, 48000, 1000, -26); fillSine(s2, 48000, 50, -26); g.l[0].resize(48000); g.r[0].resize(48000);
    for (size_t k = 0; k < 48000; ++k) { g.l[0][k] = m[k] + s1[k] + s2[k]; g.r[0][k] = m[k] - s1[k] - s2[k]; }
    chain::Settings r0 = a; r0.widthOn = false; Rig h(1); h.c.set(r0); h.l[0] = g.l[0]; h.r[0] = g.r[0]; std::vector<float> oL, oR, pL, pR; g.run(48000, 256, oL, oR); h.run(48000, 256, pL, pR);
    double e = 0; for (size_t k = 0; k < 48000; ++k) e = std::max(e, double(std::fabs((oL[k] + oR[k]) - (pL[k] + pR[k])))); MAX_("CH18a", "summer_chain", "width leaves the mono sum unchanged", e, 1e-5, "");
    std::vector<float> so(48000), sp(48000); for (size_t k = 0; k < 48000; ++k) { so[k] = 0.5f * (oL[k] - oR[k]); sp[k] = 0.5f * (pL[k] - pR[k]); }
    const double gain1k = 20 * std::log10(tone(so, 24000, 24000, 1000) / tone(sp, 24000, 24000, 1000)), gain50 = 20 * std::log10(tone(so, 24000, 24000, 50) / tone(sp, 24000, 24000, 50));
    INFO_("CH18b", "summer_chain", "side gain at 1 kHz with width 2 (inside 250 Hz..6 kHz)", gain1k, "dB");
    MIN_("CH18c", "summer_chain", "width 2 raises the 1 kHz side by at least 4.5 dB", gain1k, 4.5, "dB");
    MAX_("CH18d", "summer_chain", "the 50 Hz side signal moves by less than 0.5 dB (bass stays as it was)", std::fabs(gain50), 0.5, "dB");
    chain::Settings mb = r0; mb.masterMonoBelowHz = 150.f; Rig k(1); k.c.set(mb); k.l[0] = g.l[0]; k.r[0] = g.r[0]; std::vector<float> qL, qR; k.run(48000, 256, qL, qR); std::vector<float> sq(48000); for (size_t i = 0; i < 48000; ++i) sq[i] = 0.5f * (qL[i] - qR[i]);
    MIN_("CH18e", "summer_chain", "master mono-below 150 Hz removes at least 12 dB of 50 Hz side", 20 * std::log10(tone(sp, 24000, 24000, 50) / (tone(sq, 24000, 24000, 50) + 1e-12)), 12.0, "dB");
  }
  // CH19 adaptive limiter: ceiling never exceeded, release faster for sparse peaks than for dense material
  {
    chain::AdaptiveLimiter sparse, dense; sparse.prepare(48000.0, -1.f, true, 4); dense.prepare(48000.0, -1.f, true, 4); double pkS = 0, pkD = 0; const double ceil = std::pow(10.0, -1.0 / 20.0);
    for (size_t k = 0; k < 48000 * 6; ++k) {
      const double t = double(k) / 48000.0; const bool burst = (k % 48000) < 144;
      float l = float((burst ? 1.4 : 0.1) * std::sin(2 * kPiC * 1000 * t)), r = l; sparse.process(l, r); if (k > 4000) pkS = std::max(pkS, double(std::fabs(l)));
      float a = 1.5f * rndC(), b = 1.5f * rndC(); dense.process(a, b); if (k > 4000) pkD = std::max(pkD, double(std::max(std::fabs(a), std::fabs(b))));
    }
    MAX_("CH19a", "summer_chain", "sparse-peak material never exceeds the ceiling", pkS, ceil + 1e-6, "");
    MAX_("CH19b", "summer_chain", "dense, hot material never exceeds the ceiling", pkD, ceil + 1e-6, "");
    INFO_("CH19c", "summer_chain", "adaptive release after sparse peaks", double(sparse.currentReleaseMs()), "ms");
    INFO_("CH19d", "summer_chain", "adaptive release after dense limiting", double(dense.currentReleaseMs()), "ms");
    TRUE_("CH19e", "summer_chain", "release is at least 3x faster for sparse peaks than for dense material", sparse.currentReleaseMs() * 3.f <= dense.currentReleaseMs());
  }
  // CH20 block size independence of the coloured chain
  {
    chain::Settings s; s.iron = s.tube = s.compOn = s.tapeOn = s.dynOn = s.widthOn = true; s.width = 1.3f; s.limiterOn = false; s.busMode = bus::Mode::Voltage;
    Rig a(2), b(2); a.c.set(s); b.c.set(s); chain::StemSettings ss; ss.depth = stage::Depth::Medium; ss.clipGainDb = 4.f; for (int i = 0; i < 2; ++i) { a.c.setStem(i, ss); b.c.setStem(i, ss); a.l[size_t(i)].resize(N); a.r[size_t(i)].resize(N); for (size_t k = 0; k < N; ++k) { a.l[size_t(i)][k] = 0.25f * rndC(); a.r[size_t(i)][k] = 0.25f * rndC(); } b.l[size_t(i)] = a.l[size_t(i)]; b.r[size_t(i)] = a.r[size_t(i)]; }
    std::vector<float> aL, aR, bL, bR; a.run(N, 64, aL, aR); b.run(N, 1000, bL, bR); double e = 0; for (size_t k = 0; k < N; ++k) e = std::max(e, double(std::fabs(aL[k] - bL[k])));
    MAX_("CH20", "summer_chain", "64-frame and 1000-frame blocks give the same coloured output (iron, tube, comp, tape, dynamics, width)", e, 1e-6, "");
  }
  // CH21 report: clips, peak, DC
  {
    Rig g(1); chain::Settings s; s.reference = true; g.c.set(s); g.l[0].assign(N, 0.1f); g.l[0][100] = 1.0f; g.l[0][200] = -1.2f; std::vector<float> oL, oR; g.run(N, 256, oL, oR);
    const chain::StemReport& r = g.c.report().stem[0];
    TRUE_("CH21", "summer_chain", "report counts 2 clipped frames, peak 1.2 and a DC offset near 0.1", r.clips == 2 && std::fabs(r.peak - 1.2) < 1e-6 && std::fabs(r.dc / double(r.frames) - 0.1) < 0.001);
  }
  // CH22 the exact pass-2 gain: setGainDb(6.0206) doubles the level when the limiter is off
  {
    chain::Settings s; s.limiterOn = false; Rig g(1); g.c.set(s); g.c.setGainDb(20.0 * std::log10(2.0), true); fillSine(g.l[0], N, 1000, -30);
    Rig h(1); h.c.set(s); h.l[0] = g.l[0]; std::vector<float> oL, oR, pL; g.run(N, 256, oL, oR); h.run(N, 256, pL, oR);
    MAX_("CH22", "summer_chain", "setGainDb(+6.02, immediate) doubles the level before the limiter within 0.001 dB", std::fabs(20 * std::log10(tone(oL, 12000, 12000, 1000) / tone(pL, 12000, 12000, 1000)) - 6.0206), 0.001, "dB");
  }
  // CH23 silence after noise costs no more than noise (everything on)
  {
    chain::Settings s; s.iron = s.tube = s.eqOn = s.voicingOn = s.dynOn = s.compOn = s.tapeOn = s.widthOn = true; s.width = 1.4f; s.busMode = bus::Mode::Voltage; s.eq.a.lowBoost = 4; s.eq.a.aBoost = 3;
    Rig g(4); g.c.set(s); chain::StemSettings ss; ss.depth = stage::Depth::Strong; for (int i = 0; i < 4; ++i) g.c.setStem(i, ss);
    const size_t n = 48000; std::vector<float> o1(n), o2(n); std::vector<std::vector<float>> nz(4, std::vector<float>(n)), zz(4, std::vector<float>(n * 4, 0.f)); for (auto& v : nz) for (auto& x : v) x = 0.3f * rndC();
    std::vector<const float*> pn, pz; for (int i = 0; i < 4; ++i) { pn.push_back(nz[size_t(i)].data()); pz.push_back(zz[size_t(i)].data()); }
    const auto t0 = std::chrono::steady_clock::now(); g.c.process(pn.data(), pn.data(), n, o1.data(), o2.data()); const auto t1 = std::chrono::steady_clock::now();
    std::vector<float> big1(n * 4), big2(n * 4); g.c.process(pz.data(), pz.data(), n * 4, big1.data(), big2.data()); std::vector<const float*> pz2; for (int i = 0; i < 4; ++i) pz2.push_back(zz[size_t(i)].data()); const auto t2 = std::chrono::steady_clock::now(); g.c.process(pz2.data(), pz2.data(), n, o1.data(), o2.data()); const auto t3 = std::chrono::steady_clock::now();
    const double ratio = std::chrono::duration<double>(t3 - t2).count() / std::max(1e-9, std::chrono::duration<double>(t1 - t0).count());
    bool clean = true; for (size_t k = big1.size() - 500; k < big1.size(); ++k) clean = clean && std::fabs(big1[k]) < 1e-20f;
    TRUE_("CH23a", "summer_chain", "4 s of silence after noise is clean at the output (everything on)", clean);
    MAX_("CH23b", "summer_chain", "silence costs no more than 2x noise in the full chain", ratio, 2.0, "ratio");
    INFO_("CH23c", "summer_chain", "full chain, 4 stems, Voltage bus, all stages on: seconds of CPU per second of audio (PC, one core)", std::chrono::duration<double>(t1 - t0).count(), "x realtime");
  }
  // CH24 timing sanity of reference mode: chain latency is identical in both modes so A/B lines up
  {
    Rig a(1), b(1); chain::Settings s; s.limiterOn = true; a.c.set(s); s.reference = true; b.c.set(s); fillSine(a.l[0], 9600, 1000, -30); b.l[0] = a.l[0]; std::vector<float> aL, aR, bL, bR; a.run(9600, 256, aL, aR); b.run(9600, 256, bL, bR);
    size_t ia = 0, ib = 0; for (size_t k = 0; k < aL.size(); ++k) if (std::fabs(aL[k]) > 0.01f) { ia = k; break; } for (size_t k = 0; k < bL.size(); ++k) if (std::fabs(bL[k]) > 0.01f) { ib = k; break; }
    MAX_("CH24", "summer_chain", "processed and Reference outputs start within 2 frames of each other (same latency)", std::fabs(double(ia) - double(ib)), 2.0, "frames");
  }
}
