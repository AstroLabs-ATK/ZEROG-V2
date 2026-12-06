#include "harness.h"
#include "zerog/orbit.h"

using namespace zerog;

void run_orbit() {
  // O1 Kepler: speed ratio aphelion/perihelion = (1-e)/(1+e)
  {
    Orbit o;
    o.a = 1.f;
    o.e = 0.5f;
    o.period = 4.f;
    auto speed = [&](double t) {
      double h = 1e-5;
      Orbit::State s0 = o.at(t - h), s1 = o.at(t + h);
      return std::hypot(s1.x - s0.x, s1.y - s0.y) / (2 * h);
    };
    double ratio = speed(2.0) / speed(4.0);  // t=2 aphelion, t=4 perihelion (M0 = 0)
    NEAR_("O1a", "orbit", "speed ratio aphelion/perihelion = (1-e)/(1+e)", ratio, (1 - 0.5) / (1 + 0.5), 0.005, "ratio");
    NEAR_("O1b", "orbit", "perihelion radius a(1-e)", o.at(0.0).r, 0.5, 1e-9, "a");
    NEAR_("O1c", "orbit", "aphelion radius a(1+e)", o.at(2.0).r, 1.5, 1e-9, "a");
    // equal areas in equal times (Kepler's second law)
    auto area = [&](double t0, double dur) {
      double A = 0;
      const int n = 20000;
      Orbit::State prev = o.at(t0);
      for (int i = 1; i <= n; ++i) {
        Orbit::State s = o.at(t0 + dur * i / n);
        A += 0.5 * (prev.x * s.y - s.x * prev.y);
        prev = s;
      }
      return A;
    };
    double expect = kPiD * 1.0 * 1.0 * std::sqrt(1.0 - 0.25) * 0.2 / 4.0;
    NEAR_("O1d", "orbit", "area swept in 0.2 s near perihelion", area(-0.1, 0.2), expect, expect * 1e-4, "a^2");
    NEAR_("O1e", "orbit", "area swept in 0.2 s near aphelion", area(1.9, 0.2), expect, expect * 1e-4, "a^2");
    NEAR_("O1f", "orbit", "area swept in 0.2 s mid-orbit", area(0.9, 0.2), expect, expect * 1e-4, "a^2");
  }
  // O2 hover: exact lost time, independent of step size
  {
    Hover h;
    h.trigger();
    double wall = 0, eff = 0;
    while (h.active()) {
      eff += h.advance(0.013);
      wall += 0.013;
    }
    NEAR_("O2a", "hover", "lost time = rampDown/2 + hold + rampUp/2 (dt 13 ms)", wall - eff, 0.1 + 0.5 + 0.15, 1e-9, "s");
    Hover h2;
    h2.trigger();
    double w2 = 0, e2 = 0;
    while (h2.active()) {
      e2 += h2.advance(0.0007);
      w2 += 0.0007;
    }
    NEAR_("O2b", "hover", "lost time (dt 0.7 ms) same", w2 - e2, 0.75, 1e-9, "s");
  }
  // O3 hovering orbit: stops at aphelion, never jumps, loses exactly the hover time
  {
    HoveringOrbit ho;
    ho.orbit.a = 1.f;
    ho.orbit.e = 0.5f;
    ho.orbit.period = 4.f;
    const double dt = 0.001;
    Orbit::State prev = ho.step(dt);
    double maxStep = 0, maxHoldStep = 0, wall = dt;
    int guard = 0;
    while ((ho.hoverEvents < 3 || ho.hover.active()) && guard++ < 100000) {
      bool inHold = ho.hover.phase == Hover::Hold;
      Orbit::State s = ho.step(dt);
      wall += dt;
      double d = std::hypot(s.x - prev.x, s.y - prev.y);
      maxStep = std::max(maxStep, d);
      if (inHold && ho.hover.phase == Hover::Hold) maxHoldStep = std::max(maxHoldStep, d);
      prev = s;
    }
    NEAR_("O3a", "hover", "three hovers happened", ho.hoverEvents, 3, 0, "count");
    NEAR_("O3b", "hover", "time lost = 3 x 0.75 s", ho.lost, 3 * 0.75, 2e-3, "s");
    MAX_("O3c", "hover", "no movement during hold", maxHoldStep, 1e-9, "a");
    double vperi = 1.0 * (2.0 * kPiD / 4.0) * std::sqrt((1 + 0.5) / (1 - 0.5));
    MAX_("O3d", "hover", "no jump: max step <= perihelion speed * dt", maxStep, vperi * dt * 1.02, "a");
    NEAR_("O3e", "hover", "orbit time = wall time - lost", ho.tEff, wall - ho.lost, 2e-3, "s");
  }
  // O4 micro-timing
  {
    Orbit o;
    o.a = 2.f;
    o.e = 0.4f;
    NEAR_("O4a", "timing", "perihelion = early (-amount)", microOffsetMs(o, 2.0 * 0.6, 10.f), -10.0, 1e-4, "ms");
    NEAR_("O4b", "timing", "aphelion = late (+amount)", microOffsetMs(o, 2.0 * 1.4, 10.f), 10.0, 1e-4, "ms");
    NEAR_("O4c", "timing", "mean radius = on the grid", microOffsetMs(o, 2.0, 10.f), 0.0, 1e-4, "ms");
    bool mono = true;
    float prev = -1e9f;
    for (double r = 1.2; r <= 2.8; r += 0.05) {
      float v = microOffsetMs(o, r, 10.f);
      if (v < prev) mono = false;
      prev = v;
    }
    TRUE_("O4d", "timing", "offset grows with distance", mono);
    Orbit circ;
    circ.e = 0.f;
    NEAR_("O4e", "timing", "circular orbit: no offset", microOffsetMs(circ, 1.0, 10.f), 0.0, 0, "ms");
  }
  // O5 tumbler
  {
    auto drive = [](Tumbler& t, float from, float to, std::vector<Tumbler::Event>& ev, float step = 1.f) {
      float a = from;
      float dir = to > from ? 1.f : -1.f;
      while ((to - a) * dir > 0) {
        a += dir * std::min(step, std::fabs(to - a));
        float w = std::fmod(a, 360.f);
        if (w < 0) w += 360.f;
        auto e = t.update(w);
        if (e != Tumbler::None) ev.push_back(e);
      }
    };
    std::vector<Tumbler::Step> combo = {{30.f, 5.f}, {270.f, 5.f}, {100.f, 5.f}};
    {
      Tumbler t(combo);
      std::vector<Tumbler::Event> ev;
      t.update(0.f);
      drive(t, 0, 30, ev);
      drive(t, 30, -90, ev);    // reverse at 30 -> confirm 1
      drive(t, -90, 100, ev);   // reverse at 270 -> confirm 2
      drive(t, 100, 97, ev);    // reverse at 100 -> unlock
      bool ok = ev.size() == 3 && ev[0] == Tumbler::Confirm && ev[1] == Tumbler::Confirm && ev[2] == Tumbler::Unlock;
      TRUE_("O5a", "tumbler", "right 30, left 270, right 100 unlocks", ok);
    }
    {
      Tumbler t(combo);
      std::vector<Tumbler::Event> ev;
      t.update(0.f);
      drive(t, 0, 40, ev);      // wrong number
      drive(t, 40, 37, ev);
      NEAR_("O5b", "tumbler", "wrong first number: nothing confirmed", t.progress(), 0, 0, "step");
    }
    {
      Tumbler t(combo);
      std::vector<Tumbler::Event> ev;
      t.update(0.f);
      drive(t, 0, 30, ev);
      drive(t, 30, -160, ev);   // 200 instead of 270
      drive(t, -160, -157, ev);
      bool reset = !ev.empty() && ev.back() == Tumbler::Reset && t.progress() == 0;
      TRUE_("O5c", "tumbler", "wrong second number resets", reset);
    }
    {
      Tumbler t(combo);
      Rng r(5);
      int events = 0;
      t.update(100.f);
      for (int i = 0; i < 5000; ++i) events += t.update(100.f + (r.uniform() - 0.5f) * 0.8f) != Tumbler::None;
      NEAR_("O5d", "tumbler", "dial jitter inside hysteresis fires nothing", events, 0, 0, "events");
    }
    {
      Tumbler t(combo);
      std::vector<Tumbler::Event> ev;
      t.update(0.f);
      drive(t, 0, 30, ev);
      drive(t, 30, -90, ev);
      drive(t, -90, 100, ev);
      drive(t, 100, 97, ev);
      ev.clear();
      drive(t, 97, 30, ev);     // keeps going left: a second unlock must not fire
      NEAR_("O5e", "tumbler", "no repeat unlock without a new sequence", ev.size(), 0, 0, "events");
    }
  }
  // O6 gears and escapement
  {
    NEAR_("O6a", "gear", "12 -> 36 teeth turns a third, reversed", gearOut(90.f, 12, 36), -30.0, 1e-5, "deg");
    NEAR_("O6b", "gear", "two-gear chain restores direction", gearOut(gearOut(90.f, 12, 36), 36, 18), 60.0, 1e-4, "deg");
    Escapement e(15.f);
    int t = e.update(0.f);
    t += e.update(100.f);
    NEAR_("O6c", "escapement", "forward 0 -> 100 deg: 6 ticks of 15", t, 6, 0, "ticks");
    int back = e.update(50.f) + e.update(100.f);
    NEAR_("O6d", "escapement", "ratchet: going back then forward adds nothing", back, 0, 0, "ticks");
    NEAR_("O6e", "escapement", "past the old maximum: +2 ticks at 120 deg", e.update(120.f), 2, 0, "ticks");
  }
}
