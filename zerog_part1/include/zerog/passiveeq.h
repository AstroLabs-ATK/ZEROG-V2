// Passive-style EQ for ZERO-G SUMMER (approach B). Every section is an R/L/C netlist solved by circ:: (exact nodal maths, trapezoidal
// discretisation) and followed by a make-up gain, the way a passive equaliser is a loss network plus a gain stage. Behaviour is Pultec-style
// and Massive-Passive-style in spirit only: the component values and topologies below are MY OWN models, chosen for the properties in
// the comments, and are not measurements or copies of any unit.
//
//  Shelf block (LF block and HF block): in -R0-> out, with two shunt branches to ground sharing the node:
//     "HF-loss" branch  Rb + 1/(sCb)   (admittance 0 at DC, 1/Rb at HF)   corner fb = 1/(2 pi Rb Cb)
//     "LF-loss" branch  Ra + sLa       (admittance 1/Ra at DC, 0 at HF)   corner fa = Ra/(2 pi La)
//     H = 1/(1 + R0 (Yb + Ya)).  Low "boost" = HF-loss, low "atten" = LF-loss (both at the shared low corner); high "boost" = LF-loss with
//     its own corner, high "atten" = HF-loss with its own corner. Because both branches sit on the same node their admittances add, so
//     setting boost and atten together is not the sum of the two curves. Note: boost and atten at the SAME corner and SAME depth are exact
//     duals (constant-resistance pair) and cancel to flat, so the low atten corner is 2.5x the low boost corner (kLowAttenRatio): boost 6 dB
//     with atten 4 dB gives a lift below the corner and a dip above it, the classic "boost and cut" trick (test PE3). Depth: R = R0 / (10^(dB/20) - 1).
//  Bell block (two of them): in -R0-> n2 -[Rx || series RLC]-> n3 -[RL || series RLC]-> ground. The series-arm RLC passes at its resonance
//     while Rx loses everything else (boost bell); the shunt RLC dips at its resonance (cut bell). Rx and Rc are solved by bisection on the
//     exact analytic response so the stated depth is met; bandwidth sets the loop resistance (nominal Q 0.7 .. 4).
//  Filters: 2nd-order passive high-pass (series C, shunt L) and low-pass (series L, shunt C) driven from R0, Q about 0.7.
// Make-up gain = 1 / |H(pivot)| per block, so each block is 0 dB at its pivot (LF block 1 kHz, HF block 200 Hz, bell f/12) and the loss shows
// up as boost on the other side. Make-up is clean, or runs through the tube stage (chr::Tube) once at the end.
// Threading: set() allocates and must not run at the same time as process(). A detent change crossfades old to new over 12 ms (raised cosine);
// the new system is warmed up on the last 2048 input samples so it starts in the right state. Platform-free; tests: tests/test_summer_eq.cpp.
#pragma once
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <vector>
#include "zerog/charrack.h"
#include "zerog/circuit.h"

namespace zerog {
namespace eq {

constexpr double kR0 = 600.0, kRL = 3000.0;
constexpr double kLowAttenRatio = 2.5;   // low atten corner = 2.5 x the low boost corner (my choice; see the interaction note above)
constexpr int kDepths = 11, kLowCorners = 4, kBellAFreqs = 11, kBellBFreqs = 13, kBellQs = 5, kHiBoostCorners = 7, kHiAttenCorners = 3, kHpfs = 6, kLpfs = 5;
constexpr double kDepthDb[kDepths] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
constexpr double kLowCornerHz[kLowCorners] = {20, 30, 60, 100};
constexpr double kBellAHz[kBellAFreqs] = {30, 45, 60, 80, 100, 150, 200, 300, 400, 600, 800};
constexpr double kBellBHz[kBellBFreqs] = {400, 600, 800, 1000, 1500, 2000, 3000, 4000, 6000, 8000, 10000, 12000, 16000};
constexpr double kBellQ[kBellQs] = {0.7, 1.0, 1.5, 2.5, 4.0};
constexpr double kHiBoostHz[kHiBoostCorners] = {3000, 4000, 5000, 8000, 10000, 12000, 16000};
constexpr double kHiAttenHz[kHiAttenCorners] = {5000, 10000, 20000};
constexpr double kHpfHz[kHpfs] = {0, 20, 30, 40, 60, 80};          // index 0 = off
constexpr double kLpfHz[kLpfs] = {0, 8000, 12000, 16000, 20000};   // index 0 = off

struct Set {
  int lowBoost = 0, lowAtten = 0, lowCorner = 2;
  int aFreq = 5, aBw = 2, aBoost = 0, aCut = 0;
  int bFreq = 3, bBw = 2, bBoost = 0, bCut = 0;
  int hiBoost = 0, hiBoostCorner = 3, hiAtten = 0, hiAttenCorner = 1;
  int hpf = 0, lpf = 0;
};
enum class Makeup { Clean, Tube };
struct Settings { Set a, b; bool midSide = false; Makeup makeup = Makeup::Clean; };   // Stereo: both channels use `a`; MidSide: mid uses `a`, side uses `b`

namespace detail {
inline int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline double ratio(double db) { return std::pow(10.0, db / 20.0); }
constexpr double kTwoPi = 6.283185307179586;

struct Built { circ::Netlist net; double pivotHz = 1000.0; bool active = false; };

inline Built shelfNet(double bDb, double bHz, double aDb, double aHz, double pivotHz) {
  Built out; out.pivotHz = pivotHz; if (bDb <= 0.0 && aDb <= 0.0) return out;
  circ::Netlist n(5); n.in = 1; n.out = 2; n.addR(1, 2, kR0);
  if (bDb > 0.0) { const double Rb = kR0 / (ratio(bDb) - 1.0); n.addR(2, 3, Rb); n.addC(3, 0, 1.0 / (kTwoPi * bHz * Rb)); }
  if (aDb > 0.0) { const double Ra = kR0 / (ratio(aDb) - 1.0); n.addR(2, 4, Ra); n.addL(4, 0, Ra / (kTwoPi * aHz)); }
  out.net = circ::compact(n); out.active = true; return out;
}
// bell: nodes 1 in, 2, 3 (output), internal chain nodes. boostDb / cutDb 0 = branch absent.
inline Built bellNet(double f, double q, double boostDb, double cutDb) {
  Built out; out.pivotHz = std::max(5.0, f / 12.0); if (boostDb <= 0.0 && cutDb <= 0.0) return out;
  const double Z0 = 6.0 * (kR0 + kRL), w0 = kTwoPi * f, L = Z0 / w0, C = 1.0 / (w0 * Z0), Rq = std::max(50.0, Z0 / q - (kR0 + kRL));
  auto build = [&](double Rx, double Rc) {
    circ::Netlist n(9); n.in = 1; n.out = 3; n.addR(1, 2, kR0);
    if (Rx > 0.0) { n.addR(2, 3, Rx); n.addR(2, 4, Rq); n.addL(4, 5, L); n.addC(5, 3, C); } else { n.addR(2, 3, 1e-3); }
    n.addR(3, 0, kRL);
    if (Rc > 0.0) { n.addR(3, 6, Rc); n.addL(6, 7, L); n.addC(7, 0, C); }
    return n;
  };
  auto depthOf = [&](const circ::Netlist& raw) { const circ::Netlist n = circ::compact(raw); return 20.0 * std::log10(std::abs(circ::analytic(n, f)) / std::abs(circ::analytic(n, f / 60.0))); };
  double Rx = 0.0, Rc = 0.0;
  if (boostDb > 0.0) { double lo = 1.0, hi = 1e8; for (int i = 0; i < 80; ++i) { const double mid = std::sqrt(lo * hi); (depthOf(build(mid, 0.0)) < boostDb ? lo : hi) = mid; } Rx = std::sqrt(lo * hi); }
  if (cutDb > 0.0) { double lo = 1.0, hi = 1e8; for (int i = 0; i < 80; ++i) { const double mid = std::sqrt(lo * hi); (-depthOf(build(0.0, mid)) > cutDb ? lo : hi) = mid; } Rc = std::sqrt(lo * hi); }
  out.net = circ::compact(build(Rx, Rc)); out.active = true; return out;
}
inline Built hpfNet(double fc) {
  Built out; out.pivotHz = 10000.0; if (fc <= 0.0) return out;
  const double w0 = kTwoPi * fc, Q = 0.7071; circ::Netlist n(4); n.in = 1; n.out = 3;
  n.addR(1, 2, kR0); n.addC(2, 3, Q / (w0 * kR0)); n.addL(3, 0, kR0 / (w0 * Q));
  out.net = circ::compact(n); out.active = true; return out;
}
inline Built lpfNet(double fc) {
  Built out; out.pivotHz = 20.0; if (fc <= 0.0) return out;
  const double w0 = kTwoPi * fc, Q = 0.7071; circ::Netlist n(4); n.in = 1; n.out = 3;
  n.addR(1, 2, kR0); n.addL(2, 3, kR0 / (w0 * Q)); n.addC(3, 0, Q / (w0 * kR0));
  out.net = circ::compact(n); out.active = true; return out;
}
}  // namespace detail

// Netlists of every section for a set of indices (also used by the tests to compare against the exact maths).
inline detail::Built hpfBlock(const Set& s) { return detail::hpfNet(kHpfHz[detail::clampi(s.hpf, 0, kHpfs - 1)]); }
inline detail::Built lfBlock(const Set& s) {
  const double fc = kLowCornerHz[detail::clampi(s.lowCorner, 0, kLowCorners - 1)];
  return detail::shelfNet(kDepthDb[detail::clampi(s.lowBoost, 0, kDepths - 1)], fc, kDepthDb[detail::clampi(s.lowAtten, 0, kDepths - 1)], fc * kLowAttenRatio, 1000.0);
}
inline detail::Built bellA(const Set& s) {
  return detail::bellNet(kBellAHz[detail::clampi(s.aFreq, 0, kBellAFreqs - 1)], kBellQ[detail::clampi(s.aBw, 0, kBellQs - 1)], kDepthDb[detail::clampi(s.aBoost, 0, kDepths - 1)], kDepthDb[detail::clampi(s.aCut, 0, kDepths - 1)]);
}
inline detail::Built bellB(const Set& s) {
  return detail::bellNet(kBellBHz[detail::clampi(s.bFreq, 0, kBellBFreqs - 1)], kBellQ[detail::clampi(s.bBw, 0, kBellQs - 1)], kDepthDb[detail::clampi(s.bBoost, 0, kDepths - 1)], kDepthDb[detail::clampi(s.bCut, 0, kDepths - 1)]);
}
inline detail::Built hfBlock(const Set& s) {
  // boost = LF-loss branch at its corner; atten = HF-loss branch at its corner (separate corners, so shelfNet is fed a, b swapped)
  detail::Built out; const double bDb = kDepthDb[detail::clampi(s.hiAtten, 0, kDepths - 1)], aDb = kDepthDb[detail::clampi(s.hiBoost, 0, kDepths - 1)];
  const double bHz = kHiAttenHz[detail::clampi(s.hiAttenCorner, 0, kHiAttenCorners - 1)], aHz = kHiBoostHz[detail::clampi(s.hiBoostCorner, 0, kHiBoostCorners - 1)];
  return detail::shelfNet(bDb, bHz, aDb, aHz, 200.0);
}
inline detail::Built lpfBlock(const Set& s) { return detail::lpfNet(kLpfHz[detail::clampi(s.lpf, 0, kLpfs - 1)]); }

class PassiveEq {
 public:
  static constexpr int kBlocks = 6;     // hpf, low shelf, bell A, bell B, high shelf, lpf
  void prepare(double sr) {
    sr_ = sr > 8000.0 ? sr : 48000.0; fadeLen_ = std::max(1, int(0.012 * sr_)); tube_.prepare(sr_); tube_.setAmount(0.35f); tube_.setEnabled(false);
    for (auto& bank : bank_) for (auto& b : bank) { b = Blk(); b.ring.assign(kRing, 0.0); }
    builds_ = 0; settings_ = Settings(); applySettings(Settings(), true);
  }
  void set(const Settings& s) { applySettings(s, false); }
  void setNow(const Settings& s) { applySettings(s, true); }   // not realtime: allocates; jumps without a crossfade (use before audio starts)
  int builds() const { return builds_; }
  // Exact digital response of channel `ch` (0 or 1) at f Hz including make-up (not the tube).
  std::complex<double> response(double f, int ch = 0) const {
    std::complex<double> h(1.0, 0.0);
    for (const Blk& b : bank_[ch & 1]) if (b.cur.on) h *= b.cur.sys.response(f) * b.cur.gain;
    return h;
  }
  bool statesClean() const { for (const auto& bank : bank_) for (const Blk& b : bank) if (!b.cur.sys.stateClean() || !b.prev.sys.stateClean()) return false; return true; }
  void process(float* l, float* r, size_t n) {
    for (size_t i = 0; i < n; ++i) {
      double x0 = clean(l[i]), x1 = clean(r[i]);
      if (settings_.midSide) { const double m = 0.5 * (x0 + x1), s = 0.5 * (x0 - x1); x0 = m; x1 = s; }
      x0 = run(0, x0); x1 = run(1, x1);
      if (settings_.midSide) { const double m = x0, s = x1; x0 = m + s; x1 = m - s; }
      float yl = float(x0), yr = float(x1); tube_.process(yl, yr); l[i] = yl; r[i] = yr;
    }
  }
 // ---- realtime-safe changes: build() on any thread (allocates, about 0.7 ms on a PC), install() on the audio thread (no allocation) -------------
  struct Slot { circ::System sys; double gain = 1.0; bool on = false; };
  struct Plan { Settings s; Slot slots[2][kBlocks]; int key[2][kBlocks][5]; };
  // Design every section for `in`. Reads only the sample rate, so it is safe next to process() as long as prepare() is not running.
  void build(const Settings& in, Plan& p) const {
    p.s = in; if (!p.s.midSide) p.s.b = p.s.a;
    for (int c = 0; c < 2; ++c) {
      const Set& s = c == 0 ? p.s.a : p.s.b;
      auto put = [&](int k, const int* key, const detail::Built& bl) { for (int q = 0; q < 5; ++q) p.key[c][k][q] = key[q]; p.slots[c][k] = makeSlot(bl, sr_); };
      { const int k[5] = {s.hpf, 0, 0, 0, 0}; put(0, k, hpfBlock(s)); }
      { const int k[5] = {s.lowBoost, s.lowAtten, s.lowCorner, 0, 0}; put(1, k, lfBlock(s)); }
      { const int k[5] = {s.aFreq, s.aBw, s.aBoost, s.aCut, 0}; put(2, k, bellA(s)); }
      { const int k[5] = {s.bFreq, s.bBw, s.bBoost, s.bCut, 0}; put(3, k, bellB(s)); }
      { const int k[5] = {s.hiBoost, s.hiBoostCorner, s.hiAtten, s.hiAttenCorner, 0}; put(4, k, hfBlock(s)); }
      { const int k[5] = {s.lpf, 0, 0, 0, 0}; put(5, k, lpfBlock(s)); }
    }
  }
  // Audio thread: take over the sections whose settings changed (old ones are swapped back into the plan so the builder frees them).
  // Unchanged sections keep running untouched. No allocation, no locks.
  void install(Plan& p) {
    settings_ = p.s; tube_.setEnabled(p.s.makeup == Makeup::Tube);
    for (int c = 0; c < 2; ++c) for (int k = 0; k < kBlocks; ++k) {
      Blk& b = bank_[c][k]; bool same = true; for (int q = 0; q < 5; ++q) same = same && b.key[q] == p.key[c][k][q];
      if (same) continue;
      for (int q = 0; q < 5; ++q) b.key[q] = p.key[c][k][q];
      Slot& ns = p.slots[c][k];
      if (ns.on) { for (size_t i = 0; i < kRing; ++i) ns.sys.process(b.ring[(b.rp + i) & (kRing - 1)]); }
      std::swap(b.prev, b.cur); std::swap(b.cur, ns); b.fade = 0; ++builds_;
    }
  }
 private:
  static constexpr size_t kRing = 2048;
  struct Blk { Slot cur, prev; int fade = 0; int key[5] = {-1, -1, -1, -1, -1}; std::vector<double> ring; size_t rp = 0; };
  static double clean(float v) { return (v == v && std::fabs(v) < 1e6f) ? double(v) : 0.0; }
  double run(int ch, double x) {
    for (Blk& b : bank_[ch]) {
      b.ring[b.rp] = x; b.rp = (b.rp + 1) & (kRing - 1);
      if (!b.cur.on && !b.prev.on) continue;
      const double yn = b.cur.on ? b.cur.sys.process(x) * b.cur.gain : x;
      if (b.fade < fadeLen_) {
        const double yo = b.prev.on ? b.prev.sys.process(x) * b.prev.gain : x;
        ++b.fade; const double w = 0.5 - 0.5 * std::cos(3.14159265358979323846 * double(b.fade) / double(fadeLen_));
        x = w * yn + (1.0 - w) * yo; if (b.fade >= fadeLen_) b.prev.on = false;   // keep the memory: freeing here would allocate on the audio thread
      } else x = yn;
    }
    return x;
  }
  static Slot makeSlot(const detail::Built& bl, double sr) {
    Slot s; if (!bl.active) return s;
    s.sys = circ::System::build(bl.net, sr); if (!s.sys.ok()) return Slot();
    const double m = std::abs(s.sys.response(std::min(bl.pivotHz, 0.4 * sr))); s.gain = m > 1e-9 ? 1.0 / m : 1.0; s.on = true; return s;
  }
  void apply(Blk& b, const int* key, const detail::Built& bl, bool instant) {
    bool same = true; for (int k = 0; k < 5; ++k) same = same && b.key[k] == key[k];
    if (same) return;
    for (int k = 0; k < 5; ++k) b.key[k] = key[k];
    Slot ns = makeSlot(bl, sr_); ++builds_;
    if (ns.on) { for (size_t i = 0; i < kRing; ++i) ns.sys.process(b.ring[(b.rp + i) & (kRing - 1)]); }   // warm up on the last 2048 inputs, oldest first
    if (instant) { b.cur = ns; b.prev = Slot(); b.fade = fadeLen_; } else { b.prev = b.cur; b.cur = ns; b.fade = 0; }
  }
  void applySettings(const Settings& in, bool instant) {
    settings_ = in; if (settings_.midSide == false) settings_.b = settings_.a;
    tube_.setEnabled(in.makeup == Makeup::Tube);
    for (int c = 0; c < 2; ++c) {
      const Set& s = c == 0 ? settings_.a : settings_.b; auto& bk = bank_[c];
      { const int k[5] = {s.hpf, 0, 0, 0, 0}; apply(bk[0], k, hpfBlock(s), instant); }
      { const int k[5] = {s.lowBoost, s.lowAtten, s.lowCorner, 0, 0}; apply(bk[1], k, lfBlock(s), instant); }
      { const int k[5] = {s.aFreq, s.aBw, s.aBoost, s.aCut, 0}; apply(bk[2], k, bellA(s), instant); }
      { const int k[5] = {s.bFreq, s.bBw, s.bBoost, s.bCut, 0}; apply(bk[3], k, bellB(s), instant); }
      { const int k[5] = {s.hiBoost, s.hiBoostCorner, s.hiAtten, s.hiAttenCorner, 0}; apply(bk[4], k, hfBlock(s), instant); }
      { const int k[5] = {s.lpf, 0, 0, 0, 0}; apply(bk[5], k, lpfBlock(s), instant); }
    }
  }
  double sr_ = 48000.0; int fadeLen_ = 576, builds_ = 0; Settings settings_;
  Blk bank_[2][kBlocks]; chr::Tube tube_;
};

}  // namespace eq
}  // namespace zerog
