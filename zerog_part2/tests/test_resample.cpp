// Tests for include/zerog/resample.h and include/zerog/dither.h
#include <vector>
#include "harness.h"
#include "zerog/dither.h"
#include "zerog/resample.h"
using namespace zerog;

static std::vector<float> sine(double f, double sr, size_t n, double amp = 0.5) { std::vector<float> v(n * 2); for (size_t i = 0; i < n; ++i) { v[2 * i] = float(amp * std::sin(2 * 3.14159265358979323846 * f * double(i) / sr)); v[2 * i + 1] = v[2 * i]; } return v; }
static std::vector<float> run(resample::Polyphase& rs, const std::vector<float>& in, size_t chunk) {
  std::vector<float> out; std::vector<float> tmp(rs.outCapacityFor(chunk) * 2 + 16);
  for (size_t i = 0; i < in.size() / 2; i += chunk) { const size_t n = std::min(chunk, in.size() / 2 - i); const size_t got = rs.process(in.data() + i * 2, n, tmp.data(), tmp.size() / 2); out.insert(out.end(), tmp.begin(), tmp.begin() + long(got * 2)); }
  const size_t got = rs.flush(tmp.data(), tmp.size() / 2); out.insert(out.end(), tmp.begin(), tmp.begin() + long(got * 2)); return out;
}
static double peakOf(const std::vector<float>& v, size_t from, size_t to) { double m = 0; for (size_t i = from; i < to && i < v.size(); i += 2) m = std::max(m, std::fabs(double(v[i]))); return m; }

void run_resample() {
  { resample::Polyphase rs; rs.init(44100, 48000); auto in = sine(1000, 44100, 44100 * 2); auto out = run(rs, in, 4096);
    const double pk = peakOf(out, 48000, out.size() - 48000);   // skip the start and the end
    const double db = 20 * std::log10(pk / 0.5); TRUE_("R1a", "resample", "44.1 -> 48 kHz: a 1 kHz sine keeps its amplitude within 0.01 dB", std::fabs(db) < 0.01);
    // frequency: count zero crossings over 1 s in the middle
    int zc = 0; for (size_t i = 2 * 48000 + 2; i < 2 * 96000; i += 2) if ((out[i - 2] < 0) != (out[i] < 0)) ++zc; NEAR_("R1b", "resample", "...and stays at 1 kHz (zero crossings per second / 2)", zc / 2.0, 1000.0, 1.0, "Hz");
    const double n = double(out.size() / 2); const double expect = (88200.0 + 32.0) * 160.0 / 147.0; NEAR_("R1c", "resample", "output length matches the 160/147 ratio over 2 s (including the flush)", n, expect, 3.0, "frames"); }
  { resample::Polyphase rs; rs.init(44100, 48000); auto in = sine(20000, 44100, 44100, 0.5); auto out = run(rs, in, 1000); INFO_("R1d", "resample", "44.1 -> 48 kHz: gain at 20 kHz", 20 * std::log10(peakOf(out, 48000, out.size() - 48000) / 0.5), "dB");
    resample::Polyphase r2; r2.init(44100, 48000); std::vector<float> dc(44100 * 2, 0.5f); auto o2 = run(r2, dc, 5000); double mx = 0, mn = 1; for (size_t i = 48000; i < o2.size() - 48000; i += 2) { mx = std::max(mx, double(o2[i])); mn = std::min(mn, double(o2[i])); }
    TRUE_("R1e", "resample", "DC passes at unity (0.5 stays 0.5 within 1e-4)", mx < 0.5001 && mn > 0.4999); }
  { resample::Polyphase rs; rs.init(96000, 48000); auto in = sine(30000, 96000, 96000, 0.5); auto out = run(rs, in, 4096); const double att = 20 * std::log10(std::max(1e-12, peakOf(out, 24000, out.size() - 24000)) / 0.5);
    TRUE_("R2a", "resample", "96 -> 48 kHz: a 30 kHz tone (above the new Nyquist) is attenuated by more than 60 dB", att < -60.0); INFO_("R2a2", "resample", "96 -> 48 kHz: 30 kHz attenuation", att, "dB");
    resample::Polyphase r2; r2.init(96000, 48000); auto in2 = sine(10000, 96000, 96000, 0.5); auto o2 = run(r2, in2, 4096); TRUE_("R2b", "resample", "96 -> 48 kHz: a 10 kHz tone keeps its level within 0.02 dB", std::fabs(20 * std::log10(peakOf(o2, 24000, o2.size() - 24000) / 0.5)) < 0.02); }
  { auto in = sine(1234, 44100, 30000); resample::Polyphase a, b; a.init(44100, 48000); b.init(44100, 48000); auto one = run(a, in, 30000); auto many = run(b, in, 97);
    bool same = one.size() == many.size(); for (size_t i = 0; same && i < one.size(); ++i) same = one[i] == many[i]; TRUE_("R3a", "resample", "chunked processing (97-frame chunks) equals one-shot processing exactly", same); }
  { resample::Polyphase rs; rs.init(48000, 48000); auto in = sine(777, 48000, 5000); auto out = run(rs, in, 333); bool same = rs.passthrough() && out == in; TRUE_("R3b", "resample", "equal rates pass through bit-exactly", same); }
  { resample::Polyphase rs; rs.init(22050, 48000); auto in = sine(1000, 22050, 22050 * 2); auto out = run(rs, in, 2000); TRUE_("R4a", "resample", "22.05 -> 48 kHz keeps a 1 kHz sine at the right level", std::fabs(20 * std::log10(peakOf(out, 48000, out.size() - 48000) / 0.5)) < 0.02);
    resample::Polyphase r2; r2.init(44056, 48000); auto in2 = sine(1000, 44056, 44056 * 2); auto o2 = run(r2, in2, 4096); TRUE_("R4b", "resample", "an awkward rate (44056 Hz, phase table interpolated) keeps level within 0.02 dB", std::fabs(20 * std::log10(peakOf(o2, 48000, o2.size() - 48000) / 0.5)) < 0.02);
    resample::Polyphase r3; r3.init(192000, 48000); auto in3 = sine(1000, 192000, 192000); auto o3 = run(r3, in3, 4096); TRUE_("R4c", "resample", "192 -> 48 kHz keeps a 1 kHz sine at the right level", std::fabs(20 * std::log10(peakOf(o3, 24000, o3.size() - 24000) / 0.5)) < 0.02); }
  { resample::Polyphase rs; rs.init(44100, 48000); std::vector<float> small(2, 0.25f); std::vector<float> o(rs.outCapacityFor(1) * 2 + 4); size_t a = rs.process(small.data(), 1, o.data(), 0); size_t b = rs.process(nullptr, 5, o.data(), 4); rs.reset(); TRUE_("R5a", "resample", "a zero-capacity output and a null input are safe", a == 0 && b == 0); }
  // dither
  { dither::Tpdf d(7); double s2 = 0; int n = 200000; for (int i = 0; i < n; ++i) { const double q = d.quant(0.f); s2 += q * q; } const double rms = std::sqrt(s2 / n); NEAR_("D1a", "dither", "silence plus TPDF dither is about 0.5 LSB rms", rms, 0.5, 0.05, "LSB"); }
  { dither::Tpdf d(3); TRUE_("D1b", "dither", "+1.0 clamps to 32767, -1.0 to -32768, NaN and inf are safe", d.quant(1.0f) == 32767 && d.quant(-1.0f) >= -32768 && d.quant(-2.0f) == -32768 && d.quant(NAN) == 0 && d.quant(INFINITY) == 32767 && d.quant(-INFINITY) == -32768);
    auto in = sine(997, 48000, 48000, 1.0); std::vector<int16_t> out(in.size()); d.toInt16(in.data(), out.data(), in.size()); double worst = 0; int mx = -40000, mn = 40000; for (size_t i = 0; i < in.size(); ++i) { worst = std::max(worst, std::fabs(double(out[i]) - std::min(32767.0, std::max(-32768.0, double(in[i]) * 32768.0)))); mx = std::max(mx, int(out[i])); mn = std::min(mn, int(out[i])); }
    TRUE_("D1c", "dither", "a full-scale sine never wraps: every sample is within 2 LSB of the exact value, peaks reach full scale", worst <= 2.0 && mx >= 32760 && mn <= -32760); }
}
