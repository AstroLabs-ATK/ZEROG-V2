// Tests for include/zerog/analyzer.h
#include <vector>
#include "harness.h"
#include "zerog/analyzer.h"
using namespace zerog::analyze;

static void feed(Analyzer& a, const std::vector<float>& st, double fps) { const size_t blk = size_t(48000.0 / fps); for (size_t i = 0; i + blk <= st.size() / 2; i += blk) { a.push(st.data() + i * 2, blk); a.update(float(1.0 / fps)); } }
static std::vector<float> tone(double f, double amp, double secs, bool inv = false, double sr = 48000) { const size_t n = size_t(secs * sr); std::vector<float> v(n * 2); for (size_t i = 0; i < n; ++i) { const float s = float(amp * std::sin(2 * 3.14159265358979323846 * f * double(i) / sr)); v[2 * i] = s; v[2 * i + 1] = inv ? -s : s; } return v; }
static int loudest(const Readout& r) { int b = 0; for (int i = 1; i < kBands; ++i) if (r.bands[i] > r.bands[b]) b = i; return b; }
static int bandOf(double hz) { for (int b = 0; b < kBands; ++b) if (hz >= Analyzer::bandEdge(b) && hz < Analyzer::bandEdge(b + 1)) return b; return -1; }

void run_analyzer() {
  { Analyzer a; a.init(); feed(a, tone(1000, 0.5, 1.5), 60); const Readout& r = a.read();
    NEAR_("N1a", "analyzer", "a 1 kHz sine at -6 dBFS peak reads -6 dB peak", r.peakDb, -6.02, 0.1, "dBFS");
    NEAR_("N1b", "analyzer", "...and -9 dB RMS (3 dB below the peak)", r.rmsDb, -9.03, 0.2, "dBFS");
    TRUE_("N1c", "analyzer", "the loudest spectrum band contains 1 kHz", loudest(r) == bandOf(1000)); INFO_("N1c2", "analyzer", "1 kHz band value (0..1)", r.bands[bandOf(1000)], "");
    TRUE_("N1d", "analyzer", "peak hold is at least the peak", r.peakHoldDb >= r.peakDb - 0.01f); }
  { int prev = -1; bool rising = true, close = true; for (double f : {200.0, 500.0, 1600.0, 6400.0}) { Analyzer a; a.init(); feed(a, tone(f, 0.4, 0.6), 60); const int b = loudest(a.read()); if (b <= prev) rising = false; if (std::abs(b - bandOf(f)) > 1) close = false; prev = b; }
    TRUE_("N2a", "analyzer", "tones at 200, 500, 1600 and 6400 Hz light rising bands, each within one band of its own", rising && close); }
  { Analyzer a; a.init(); std::vector<float> m = tone(500, 0.5, 1.0); feed(a, m, 60); const float c1 = a.read().correlation, w1 = a.read().width;
    Analyzer b; b.init(); feed(b, tone(500, 0.5, 1.0, true), 60); const float c2 = b.read().correlation, w2 = b.read().width;
    Analyzer c; c.init(); std::vector<float> nz(48000 * 2 * 2); uint32_t s = 5; for (auto& x : nz) { s = s * 1664525u + 1013904223u; x = (float(s >> 8) / 8388608.f - 1.f) * 0.3f; } feed(c, nz, 60);
    TRUE_("N3a", "analyzer", "correlation is +1 for mono and -1 for an inverted copy", c1 > 0.999f && c2 < -0.999f);
    TRUE_("N3b", "analyzer", "correlation is near 0 for independent noise in the two channels", std::fabs(c.read().correlation) < 0.1f);
    TRUE_("N3c", "analyzer", "width is 0 for mono, 1 for out-of-phase, and about 0.7 for independent channels", w1 < 0.01f && w2 > 0.99f && std::fabs(c.read().width - 0.707f) < 0.08f); }
  { Analyzer a; a.init(); feed(a, tone(1000, 0.5, 1.0), 60); std::vector<float> z(48000 * 2 * 6, 0.f); feed(a, z, 60); const Readout& r = a.read(); bool low = true; for (float b : r.bands) low = low && b < 0.01f;
    TRUE_("N4a", "analyzer", "after 6 s of silence the bands are down, peak and RMS are at the floor, and everything is finite", low && r.peakDb < -60.f && r.rmsDb < -60.f && std::isfinite(r.peakHoldDb) && std::isfinite(r.correlation) && r.correlation == r.correlation); }
  { auto st = tone(1000, 0.5, 0.5); std::vector<float> z(48000 * 2, 0.f); float v30 = 0, v120 = 0; for (double fps : {30.0, 120.0}) { Analyzer a; a.init(); feed(a, st, fps); const float before = a.read().bands[bandOf(1000)];
      const size_t blk = size_t(48000.0 / fps); const int steps = int(0.25 * fps); for (int i = 0; i < steps; ++i) { a.push(z.data(), blk); a.update(float(1.0 / fps)); } (fps == 30.0 ? v30 : v120) = a.read().bands[bandOf(1000)] / before; }
    TRUE_("N5a", "analyzer", "the release ballistics do not depend on the frame rate (30 and 120 fps decay to the same fraction in 0.25 s)", std::fabs(v30 - v120) < 0.03f); INFO_("N5a2", "analyzer", "fraction left after 0.25 s", v30, ""); }
  { Analyzer a; a.init(); std::vector<float> bad = {NAN, INFINITY, -INFINITY, 1e30f, -1e30f, 0.5f, 0.5f, NAN}; a.push(bad.data(), 4); a.push(nullptr, 5); a.update(NAN); a.update(-1.f); a.update(1e9f); a.update(0.016f); const Readout& r = a.read(); bool fin = std::isfinite(r.peakDb) && std::isfinite(r.rmsDb) && std::isfinite(r.correlation) && std::isfinite(r.width); for (float b : r.bands) fin = fin && std::isfinite(b) && b >= 0.f && b <= 1.f;
    TRUE_("N6a", "analyzer", "NaN, infinity, huge samples, a null buffer and bad dt keep every reading finite and bands inside 0..1", fin); }
}
