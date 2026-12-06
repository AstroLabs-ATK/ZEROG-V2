// Tests for include/zerog/circuit.h: CS1-CS9.
#include <cmath>
#include <complex>
#include <vector>
#include "harness.h"
#include "zerog/circuit.h"
using namespace zerog;
using C = std::complex<double>;
static const double kPiC = 3.14159265358979323846;

static circ::Netlist rc(double R, double Cf) { circ::Netlist n(3); n.addR(1, 2, R); n.addC(2, 0, Cf); n.out = 2; return n; }
static circ::Netlist rlc(double R, double L, double Cf) { circ::Netlist n(4); n.addR(1, 2, R); n.addL(2, 3, L); n.addC(3, 0, Cf); n.out = 3; return n; }
static circ::Netlist dividerRc() { circ::Netlist n(4); n.addR(1, 2, 2200.0); n.addR(2, 3, 4700.0); n.addC(3, 0, 47e-9); n.addR(2, 0, 10000.0); n.out = 3; return n; }   // node 2 has no capacitor
static circ::Netlist highpass() { circ::Netlist n(4); n.addR(1, 2, 1000.0); n.addC(2, 3, 100e-9); n.addR(3, 0, 4700.0); n.addC(3, 0, 10e-9); n.out = 3; return n; }
static double warp(double f, double sr) { return sr / kPiC * std::tan(kPiC * f / sr); }
static uint32_t rs = 99u;
static double ur() { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return double(rs >> 8) / 16777216.0; }
static double logu(double lo, double hi) { return lo * std::pow(hi / lo, ur()); }

void run_summer_circuit() {
  // CS1 RC low-pass: analytic equals the closed form 1 / (1 + j w R C)
  {
    const double R = 1000.0, Cf = 159.1549e-9; double worst = 0;
    for (double f : {20.0, 200.0, 1000.0, 5000.0, 20000.0}) { const C expect = 1.0 / (C(1.0) + C(0, 2 * kPiC * f * R * Cf)); worst = std::max(worst, std::abs(circ::analytic(rc(R, Cf), f) - expect)); }
    MAX_("CS1", "summer_circuit", "RC low-pass analytic response equals the closed form (max complex error)", worst, 1e-12, "");
  }
  // CS2 digital response equals the analytic response at the warped frequency, at three sample rates and four circuits
  {
    double worst = 0; int built = 0;
    const circ::Netlist nets[4] = {rc(1000.0, 159.1549e-9), rlc(100.0, 0.05, 0.5e-6), dividerRc(), highpass()};
    for (double sr : {44100.0, 48000.0, 96000.0}) for (const auto& n : nets) {
      circ::System s = circ::System::build(n, sr); if (!s.ok()) continue; ++built;
      for (double f : {30.0, 150.0, 700.0, 2500.0, 9000.0}) { if (f > 0.4 * sr) continue; const C a = circ::analytic(n, warp(f, sr)), d = s.response(f); worst = std::max(worst, std::abs(d - a) / std::max(1e-9, std::abs(a))); }
    }
    TRUE_("CS2a", "summer_circuit", "all 12 circuit/sample-rate combinations build", built == 12);
    MAX_("CS2b", "summer_circuit", "digital response equals analytic at the bilinear-warped frequency (max relative error)", worst, 1e-6, "");
    double worstDb = 0; circ::System s = circ::System::build(rc(1000.0, 159.1549e-9), 96000.0);
    for (double f : {50.0, 200.0, 800.0, 2000.0, 5000.0}) worstDb = std::max(worstDb, std::fabs(20 * std::log10(std::abs(s.response(f)) / std::abs(circ::analytic(rc(1000.0, 159.1549e-9), f)))));
    MAX_("CS2c", "summer_circuit", "at 96 kHz, 1 kHz RC: digital within 0.2 dB of the true analog response up to 5 kHz (fs/19)", worstDb, 0.2, "dB");
  }
  // CS3 series RLC low-pass: resonance frequency and peak height
  {
    const double R = 20.0, L = 0.01, Cf = 2.533e-6, f0 = 1.0 / (2 * kPiC * std::sqrt(L * Cf)), Q = std::sqrt(L / Cf) / R; circ::System s = circ::System::build(rlc(R, L, Cf), 96000.0);
    double bestF = 0, best = 0; for (double f = 0.5 * f0; f < 1.5 * f0; f *= 1.0005) { const double m = std::abs(s.response(f)); if (m > best) { best = m; bestF = f; } }
    TRUE_("CS3a", "summer_circuit", "series RLC builds and is stable", s.ok() && s.stable());
    // For a series-RLC low-pass taken across C the magnitude peaks below f0: f0 * sqrt(1 - 1/(2 Q^2)), with height Q / sqrt(1 - 1/(4 Q^2)).
    const double fp = f0 * std::sqrt(1.0 - 1.0 / (2.0 * Q * Q)), hp = Q / std::sqrt(1.0 - 1.0 / (4.0 * Q * Q));
    NEAR_("CS3b", "summer_circuit", "magnitude peak sits at f0 * sqrt(1 - 1/(2Q^2)) within 0.5%", bestF / fp, 1.0, 0.005, "ratio");
    NEAR_("CS3c", "summer_circuit", "peak height is Q / sqrt(1 - 1/(4Q^2)) within 1%", best / hp, 1.0, 0.01, "ratio");
  }
  // CS4 100 random passive ladders: all build and every pole is inside the unit circle
  {
    int ok = 0, stable = 0, damped = 0; double maxDamp = 0; const int total = 100;
    for (int t = 0; t < total; ++t) {
      const int stages = 2 + int(ur() * 6); circ::Netlist n(stages + 2); n.addR(1, 2, logu(100, 100000));
      for (int k = 2; k <= stages + 1; ++k) { n.addC(k, 0, logu(1e-9, 1e-5)); if (ur() < 0.5) n.addR(k, 0, logu(1000, 1e6)); if (k < stages + 1) { if (ur() < 0.5) n.addR(k, k + 1, logu(100, 100000)); else n.addL(k, k + 1, logu(1e-3, 1.0)); } }
      n.out = stages + 1; circ::System s = circ::System::build(n, 48000.0); if (s.ok()) { ++ok; if (s.stable()) ++stable; if (s.dampedBy() > 0.0) { ++damped; maxDamp = std::max(maxDamp, s.dampedBy()); } }
    }
    NEAR_("CS4a", "summer_circuit", "100 random passive ladders all build", ok, total, 0, "of 100");
    INFO_("CS4d", "summer_circuit", "ladders that needed rounding damping (of 100)", damped, "count");
    INFO_("CS4e", "summer_circuit", "largest rounding damping added (ln per sample)", maxDamp, "ln/sample");
    NEAR_("CS4b", "summer_circuit", "100 random passive ladders are all stable (poles inside the unit circle)", stable, total, 0, "of 100");
  }
  // CS4c stable() really tells growth from decay (state-space built directly)
  {
    const double A1[4] = {0.9, 0.0, 0.0, 0.8}, A2[4] = {1.01, 0.0, 0.0, 0.5}, A3[4] = {0.6, 0.9, 0.0, 0.6}, A4[4] = {0.9, 0.0, 0.0, NAN}, A5[4] = {0.99, 0.0, 0.0, 0.99}; const double g[2] = {1, 1}, c[2] = {1, 1};
    const bool a = circ::System::fromState(2, A1, g, c, 0, 48000.0).stable(), b = circ::System::fromState(2, A2, g, c, 0, 48000.0).stable(), d = circ::System::fromState(2, A3, g, c, 0, 48000.0).stable();
    const bool n = circ::System::fromState(2, A4, g, c, 0, 48000.0).stable(), e = circ::System::fromState(2, A5, g, c, 0, 48000.0).stable();
    TRUE_("CS4c", "summer_circuit", "stable() accepts decaying systems (also non-normal) and refuses growing and NaN ones", a && !b && d && !n && e);
  }
  // CS5 impulse response decays to exactly zero (flushed), no denormal state left
  {
    circ::System s = circ::System::build(rlc(100.0, 0.01, 1e-6), 48000.0); double y = s.process(1.0), tail = 0;
    for (int i = 0; i < 48000; ++i) { y = s.process(0.0); }
    tail = std::fabs(y);
    TRUE_("CS5", "summer_circuit", "impulse response is exactly 0 after 1 s (below 1e-30 flushed) and no denormal state remains", tail == 0.0 && s.stateClean());
  }
  // CS6 bad netlists are refused with a message, never solved
  {
    int refused = 0, withMsg = 0; auto chk = [&](circ::Netlist n) { circ::System s = circ::System::build(n, 48000.0); if (!s.ok()) { ++refused; if (!s.error().empty()) ++withMsg; } };
    { circ::Netlist n(4); n.addR(1, 2, 1000.0); n.addC(2, 0, 1e-7); n.out = 2; chk(n); }                      // node 3 has nothing: floating
    { circ::Netlist n(4); n.addR(1, 2, 1000.0); n.addC(2, 0, 1e-7); n.addR(3, 0, 1000.0); n.out = 3; chk(n); }  // probe only touches ground
    { circ::Netlist n(3); n.addC(1, 2, 1e-7); n.addR(2, 0, 1000.0); n.out = 2; chk(n); }                         // capacitor on the source node
    { circ::Netlist n(3); n.addR(1, 2, 0.0); n.addC(2, 0, 1e-7); n.out = 2; chk(n); }                           // zero resistor
    { circ::Netlist n(4); n.addR(1, 2, 100.0); n.addL(2, 3, 0.01); n.addL(3, 0, 0.01); n.out = 3; chk(n); }     // inductor-only junction
    { circ::Netlist n(3); n.addR(1, 2, 100.0); n.addR(2, 0, 100.0); n.out = 2; chk(n); }                         // nothing stores energy
    { circ::Netlist n(3); n.addR(1, 2, std::nan("")); n.addC(2, 0, 1e-7); n.out = 2; chk(n); }                  // NaN value
    TRUE_("CS6a", "summer_circuit", "7 bad netlists are all refused", refused == 7);
    TRUE_("CS6b", "summer_circuit", "every refusal carries an error message", withMsg == 7);
    circ::Netlist bad(4); bad.addR(1, 2, 1000.0); bad.addC(2, 0, 1e-7); bad.out = 3;
    TRUE_("CS6c", "summer_circuit", "analytic() of a refused netlist returns 0, not garbage", std::abs(circ::analytic(bad, 1000.0)) == 0.0);
  }
  // CS7 time-domain process() agrees with the frequency response (steady-state sine gain and phase)
  {
    const double sr = 48000.0, f = 1200.0; circ::System s = circ::System::build(rlc(200.0, 0.02, 0.5e-6), sr); const C H = s.response(f);
    double re = 0, im = 0; const int N = 48000;
    for (int i = 0; i < N + 20000; ++i) { const double y = s.process(std::sin(2 * kPiC * f * i / sr)); if (i >= 20000) { re += y * std::sin(2 * kPiC * f * i / sr); im += y * std::cos(2 * kPiC * f * i / sr); } }
    const C meas(2 * re / N, 2 * im / N);
    MAX_("CS7", "summer_circuit", "steady-state sine through process() matches response(f) (complex error)", std::abs(meas - H), 2e-4, "");
  }
  // CS8 NaN / huge input does not poison the state
  {
    circ::System s = circ::System::build(rc(1000.0, 159.1549e-9), 48000.0); s.process(NAN); s.process(INFINITY); s.process(1e30);
    double y = 0; for (int i = 0; i < 100; ++i) y = s.process(0.5);
    TRUE_("CS8", "summer_circuit", "NaN, Inf and 1e30 inputs leave a finite, correct state", std::isfinite(y) && y > 0.0 && y < 0.5);
  }
  // CS9 a source-node probe is a straight wire
  {
    circ::Netlist n(3); n.addR(1, 2, 1000.0); n.addC(2, 0, 1e-7); n.out = 1; circ::System s = circ::System::build(n, 48000.0);
    TRUE_("CS9", "summer_circuit", "probing the source node returns the input unchanged", s.ok() && std::fabs(s.process(0.3) - 0.3) < 1e-15 && std::abs(circ::analytic(n, 500.0) - C(1, 0)) == 0.0);
  }
}
