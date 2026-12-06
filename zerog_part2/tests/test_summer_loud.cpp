// Tests for include/zerog/loudness.h: LU1-LU10. The 48 kHz coefficients are those printed in ITU-R BS.1770; sine levels are checked
// against an analytic value computed in the test from those coefficients (not against another meter).
#include <cmath>
#include <complex>
#include <vector>
#include "harness.h"
#include "zerog/loudness.h"
using namespace zerog;

static std::vector<float> sine(double sr, double f, double dbfs, double secs) {
  std::vector<float> x(size_t(sr * secs)); const double a = std::pow(10.0, dbfs / 20.0);
  for (size_t i = 0; i < x.size(); ++i) { x[i] = float(a * std::sin(2.0 * 3.14159265358979323846 * f * double(i) / sr)); }
  return x;
}
static double measure(double sr, const std::vector<float>& l, const std::vector<float>& r) { loud::Meter m; m.prepare(sr); m.feed(l.data(), r.data(), l.size()); m.flush(); return m.integrated(); }
static double mag2(const loud::Biquad& q, double f, double sr) {
  const std::complex<double> z = std::polar(1.0, -2.0 * 3.14159265358979323846 * f / sr), z2 = z * z;
  return std::norm((q.b0 + q.b1 * z + q.b2 * z2) / (1.0 + q.a1 * z + q.a2 * z2));
}

void run_summer_loud() {
  // LU1 designed 48 kHz filters equal the published coefficients
  {
    const loud::Biquad p = loud::preFilter(48000.0), r = loud::rlbFilter(48000.0);
    double d = 0;
    d = std::max(d, std::fabs(p.b0 - 1.53512485958697)); d = std::max(d, std::fabs(p.b1 + 2.69169618940638)); d = std::max(d, std::fabs(p.b2 - 1.19839281085285));
    d = std::max(d, std::fabs(p.a1 + 1.69065929318241)); d = std::max(d, std::fabs(p.a2 - 0.73248077421585));
    double e = 0;
    e = std::max(e, std::fabs(r.a1 + 1.99004745483398)); e = std::max(e, std::fabs(r.a2 - 0.99007225036621));
    MAX_("LU1a", "summer_loud", "designed pre-filter at 48 kHz equals the published coefficients (max abs diff)", d, 1e-6, "");
    MAX_("LU1b", "summer_loud", "designed RLB filter at 48 kHz equals the published coefficients (max abs diff)", e, 1e-6, "");
  }
  // LU2 997 Hz stereo sine at -23 dBFS: analytic value from the filter response, and the well-known -23 LUFS
  {
    const double sr = 48000.0, f = 997.0; auto x = sine(sr, f, -23.0, 20.0);
    const double got = measure(sr, x, x);
    const double A2 = std::pow(10.0, -23.0 / 10.0), h = mag2(loud::preFilter(sr), f, sr) * mag2(loud::rlbFilter(sr), f, sr);
    const double expect = -0.691 + 10.0 * std::log10(A2 * h);
    NEAR_("LU2a", "summer_loud", "997 Hz -23 dBFS stereo sine reads the analytic loudness (from the filter response)", got, expect, 0.02, "LUFS");
    NEAR_("LU2b", "summer_loud", "997 Hz -23 dBFS stereo sine reads about -23 LUFS", got, -23.0, 0.1, "LUFS");
  }
  // LU3 identical channels read 3.01 dB above one channel alone
  {
    const double sr = 48000.0; auto x = sine(sr, 1000.0, -20.0, 10.0); std::vector<float> z(x.size(), 0.f);
    NEAR_("LU3", "summer_loud", "same signal in both channels reads 3.01 dB above one channel", measure(sr, x, x) - measure(sr, x, z), 3.0103, 0.02, "dB");
  }
  // LU4 gating ignores a much quieter second half
  {
    const double sr = 48000.0; auto a = sine(sr, 1000.0, -20.0, 10.0), b = sine(sr, 1000.0, -45.0, 10.0), s = a;
    const double alone = measure(sr, a, a); s.insert(s.end(), b.begin(), b.end());
    // The 400 ms windows (100 ms hop) that straddle the step hold 0.75, 0.5 and 0.25 of the loud level and pass the -10 LU gate, so the
    // loud part of 100 windows has mean energy (97 + 0.75 + 0.5 + 0.25) / 100 = 0.985 of the loud level. That is the analytic expectation.
    const double expect = alone + 10.0 * std::log10(0.985);
    NEAR_("LU4a", "summer_loud", "10 s at -20 then 10 s at -45: integrated equals the loud part with the 3 straddling windows (analytic)", measure(sr, s, s), expect, 0.01, "LUFS");
    MIN_("LU4b", "summer_loud", "the gate removes the quiet half: at least 2.5 dB above the ungated average", measure(sr, s, s) - (alone - 3.0), 2.5, "dB");
  }
  // LU5 all zeros: silence, no NaN
  {
    const double sr = 48000.0; std::vector<float> z(size_t(sr * 5), 0.f); loud::Meter m; m.prepare(sr); m.feed(z.data(), z.data(), z.size()); m.flush();
    TRUE_("LU5", "summer_loud", "all-zero input: momentary, short-term, integrated are -infinity (not NaN); range is 0; gainToReach is 0",
          std::isinf(m.integrated()) && m.integrated() < 0 && std::isinf(m.momentary()) && std::isinf(m.shortTerm()) && m.range() == 0.0 && loud::Meter::gainToReach(m.integrated(), -14.0) == 0.0);
  }
  // LU6 same signal at three rates
  {
    double v[3]; const double rates[3] = {44100.0, 48000.0, 96000.0};
    for (int k = 0; k < 3; ++k) { auto x = sine(rates[k], 997.0, -23.0, 15.0); v[k] = measure(rates[k], x, x); }
    MAX_("LU6", "summer_loud", "997 Hz -23 dBFS reads the same at 44.1, 48 and 96 kHz (spread)", std::max({v[0], v[1], v[2]}) - std::min({v[0], v[1], v[2]}), 0.1, "LU");
  }
  // LU7 constant level: range 0; two levels: range about the step
  {
    const double sr = 48000.0; auto a = sine(sr, 1000.0, -30.0, 20.0); loud::Meter m; m.prepare(sr); m.feed(a.data(), a.data(), a.size()); m.flush();
    NEAR_("LU7a", "summer_loud", "constant level has loudness range 0", m.range(), 0.0, 0.01, "LU");
    auto lo = sine(sr, 1000.0, -35.0, 15.0), hi = sine(sr, 1000.0, -20.0, 15.0); lo.insert(lo.end(), hi.begin(), hi.end());
    loud::Meter m2; m2.prepare(sr); m2.feed(lo.data(), lo.data(), lo.size()); m2.flush();
    NEAR_("LU7b", "summer_loud", "15 s at -35 then 15 s at -20 gives a range near 15 LU", m2.range(), 15.0, 1.0, "LU");
  }
  // LU8 NaN, Inf and huge values do not poison the meter
  {
    const double sr = 48000.0; auto x = sine(sr, 1000.0, -20.0, 5.0); x[1000] = NAN; x[2000] = INFINITY; x[3000] = 1e30f; const double v = measure(sr, x, x);
    TRUE_("LU8", "summer_loud", "NaN, Inf and 1e30 in the input leave a finite reading near the clean one", std::isfinite(v) && std::fabs(v - measure(sr, sine(sr, 1000.0, -20.0, 5.0), sine(sr, 1000.0, -20.0, 5.0))) < 0.2);
  }
  // LU9 material shorter than 400 ms still gets a reading
  {
    const double sr = 48000.0; auto x = sine(sr, 1000.0, -20.0, 0.2); const double v = measure(sr, x, x);
    TRUE_("LU9", "summer_loud", "a 200 ms signal reads a finite loudness near its steady value", std::isfinite(v) && std::fabs(v - (-20.0)) < 1.0);
  }
  // LU10 chunking does not change the result
  {
    const double sr = 48000.0; auto x = sine(sr, 700.0, -18.0, 7.0); const double whole = measure(sr, x, x);
    loud::Meter m; m.prepare(sr); size_t pos = 0, step = 1; while (pos < x.size()) { const size_t k = std::min(step, x.size() - pos); m.feed(x.data() + pos, x.data() + pos, k); pos += k; step = step * 3 + 1; if (step > 9973) step = 1; } m.flush();
    NEAR_("LU10", "summer_loud", "feeding in uneven chunks gives the same integrated loudness", m.integrated(), whole, 1e-9, "LUFS");
  }
}
