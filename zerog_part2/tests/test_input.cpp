#include "harness.h"
#include "zerog/input.h"

using namespace zerog;

static Vec3 atAngle(float deg, float dist = 2.f) {
  float r = deg * kPi / 180.f;
  return {std::sin(r) * dist, 0.f, std::cos(r) * dist};
}

void run_input() {
  // I1 aim cone
  {
    Aimer a;
    Vec3 o{0, 0, 0}, dir{0, 0, 1};
    std::vector<Vec3> ps = {atAngle(3.f), atAngle(40.f)};
    NEAR_("I1a", "aim", "planet 3 deg off aim is picked", a.update(o, dir, ps), 0, 0, "idx");
    Aimer b;
    NEAR_("I1b", "aim", "nothing inside the cone: -1", b.update(o, dir, {atAngle(12.f)}), -1, 0, "idx");
    // stickiness
    Aimer s;
    s.update(o, atAngle(0.f, 1.f), {atAngle(3.f)});
    float ok9 = float(s.update(o, atAngle(-6.f, 1.f), {atAngle(3.f)}));  // 9 deg away
    float gone = float(s.update(o, atAngle(-8.5f, 1.f), {atAngle(3.f)}));  // 11.5 deg
    NEAR_("I1c", "aim", "sticky: still locked at 9 deg (stay 10)", ok9, 0, 0, "idx");
    NEAR_("I1d", "aim", "releases at 11.5 deg", gone, -1, 0, "idx");
    // two close planets: no flicker, switch only with a clear margin
    Aimer t;
    std::vector<Vec3> two = {atAngle(0.f), atAngle(11.f)};
    t.update(o, atAngle(0.f, 1.f), two);                                   // locks planet 0
    NEAR_("I1e", "aim", "margin: stays on planet 0 when only 1 deg better", t.update(o, atAngle(6.0f, 1.f), two), 0, 0, "idx");
    NEAR_("I1f", "aim", "switches to planet 1 when clearly closer", t.update(o, atAngle(7.5f, 1.f), two), 1, 0, "idx");
    // no flicker over a sweep: count switches while aim drifts slowly between two planets
    Aimer u;
    int switches = 0, last = -2;
    for (float ang = -2.f; ang <= 13.f; ang += 0.05f) {
      int c = u.update(o, atAngle(ang, 1.f), two);
      if (c != last && c >= 0 && last >= 0) ++switches;
      if (c >= 0) last = c;
    }
    NEAR_("I1g", "aim", "slow sweep across two planets: exactly one switch", switches, 1, 0, "switches");
  }
  // I2 grab
  {
    Grab g;
    g.begin(3, {0, 0, 0}, {0, 0, 2});
    Vec3 t = g.target({0, 0, 0}, {0, 1, 0});
    NEAR_("I2a", "grab", "grabbed planet follows aim at fixed distance", length(t - Vec3{0, 2, 0}), 0.0, 1e-5, "m");
    g.adjust(1.f);
    NEAR_("I2b", "grab", "push away along the ray", g.dist, 3.0, 1e-6, "m");
    g.adjust(-100.f);
    NEAR_("I2c", "grab", "distance cannot collapse to zero", g.dist, 0.1, 1e-6, "m");
  }
  // I3 cue
  {
    Cue c;
    c.level = CueLevel::Tick;
    int ticks = 0;
    for (int i = 0; i < 100; ++i) ticks += c.update(2, false, 0.01f).tick;
    NEAR_("I3a", "cue", "tick once when entering a planet, not while staying", ticks, 1, 0, "ticks");
    Cue off;
    off.level = CueLevel::Off;
    int t2 = 0;
    for (int i = 0; i < 10; ++i) t2 += off.update(i % 2 ? 1 : 2, false, 0.01f).tick;
    NEAR_("I3b", "cue", "Off: silent", t2, 0, 0, "ticks");
    Cue tb;
    tb.level = CueLevel::Lift;
    for (int i = 0; i < 50; ++i) tb.update(1, false, 0.01f);
    CueOut ot = tb.update(1, true, 0.01f);
    TRUE_("I3c", "cue", "table mode: no tick, lift drops to 0 at once", !ot.tick && ot.lift == 0.f);
    Cue lf;
    lf.level = CueLevel::Lift;
    CueOut o;
    for (int i = 0; i < 200; ++i) o = lf.update(1, false, 0.001f);
    MIN_("I3d", "cue", "lift reaches ~1 within 200 ms", o.lift, 0.95, "0..1");
    for (int i = 0; i < 300; ++i) o = lf.update(-1, false, 0.001f);
    MAX_("I3e", "cue", "lift falls below 0.1 within 300 ms of leaving", o.lift, 0.1, "0..1");
    Cue fd;
    fd.learningFade = true;
    float g0 = fd.gainFor(0);
    for (int i = 0; i < 4; ++i) fd.noteGrab(0);
    float g4 = fd.gainFor(0);
    for (int i = 0; i < 8; ++i) fd.noteGrab(0);
    float g12 = fd.gainFor(0);
    NEAR_("I3f", "cue", "learning fade: 0, 4, 12 grabs -> 1, 0.5, 0.25", std::fabs(g0 - 1.f) + std::fabs(g4 - 0.5f) + std::fabs(g12 - 0.25f), 0.0, 1e-5, "err");
    NEAR_("I3g", "cue", "learning fade leaves other planets alone", fd.gainFor(5), 1.0, 1e-6, "gain");
  }
  // I4 clutch
  {
    AxisClutch c;
    const float dt = 0.01f;
    float raw = 0.f, out = 0.f;
    c.update(raw, dt);
    for (int i = 0; i < 100; ++i) {  // slow 0 -> 0.5 rad over 1 s
      raw += 0.005f;
      out = c.update(raw, dt);
    }
    NEAR_("I4a", "clutch", "engaged: output follows tilt", out, 0.5, 1e-4, "rad");
    c.engaged = false;
    for (int i = 0; i < 150; ++i) {  // walk to 2.0 while locked
      raw += 0.01f;
      out = c.update(raw, dt);
    }
    NEAR_("I4b", "clutch", "locked: output holds", out, 0.5, 1e-4, "rad");
    c.engaged = true;
    out = c.update(raw, dt);
    NEAR_("I4c", "clutch", "unlock: no jump", out, 0.5, 1e-4, "rad");
    for (int i = 0; i < 30; ++i) {
      raw += 0.01f;
      out = c.update(raw, dt);
    }
    NEAR_("I4d", "clutch", "after unlock motion continues from the held value", out, 0.8, 1e-3, "rad");
    // rolling over: 3 rad in 0.3 s
    float before = out;
    for (int i = 0; i < 30; ++i) {
      raw += 0.1f;
      out = c.update(raw, dt);
    }
    NEAR_("I4e", "clutch", "rolling over is rejected", out, before, 1e-6, "rad");
    for (int i = 0; i < 50; ++i) out = c.update(raw, dt);  // 0.5 s calm
    NEAR_("I4f", "clutch", "calm: still no jump", out, before, 1e-6, "rad");
    for (int i = 0; i < 100; ++i) {
      raw += 0.001f;
      out = c.update(raw, dt);
    }
    NEAR_("I4g", "clutch", "then motion is accepted again", out - before, 0.1, 1e-3, "rad");
    AxisClutch w;
    float r2 = 3.0f, o2 = 0;
    w.update(r2, dt);
    for (int i = 0; i < 25; ++i) {
      r2 += 0.02f;
      if (r2 > kPi) r2 -= 2.f * kPi;
      o2 = w.update(r2, dt);
    }
    NEAR_("I4h", "clutch", "angle wrap at +-pi is handled", o2, 0.5, 1e-3, "rad");
  }
  // I5 table mode
  {
    const float dt = 0.01f;
    auto run = [&](TableDetector& d, Vec3 acc, float gyro, float secs) {
      for (int i = 0; i < int(secs / dt + 0.5f); ++i) d.update(acc, gyro, dt);
      return d.table();
    };
    TableDetector d;
    bool early = run(d, {0, 0, 1}, 0.01f, 1.4f);
    bool later = run(d, {0, 0, 1}, 0.01f, 0.3f);
    TRUE_("I5a", "table", "flat + still: not yet at 1.4 s", !early);
    TRUE_("I5b", "table", "flat + still: table mode by 1.7 s", later);
    for (int i = 0; i < 3; ++i) d.update({0, 0, 1.4f}, 0.02f, dt);  // a tap on the table
    TRUE_("I5c", "table", "tap spike does not leave table mode", d.table());
    bool g = true;
    for (int i = 0; i < 3; ++i) g = d.update({0, 0, 1}, 0.3f, dt);
    TRUE_("I5d", "table", "small gyro bump (0.3 rad/s) stays in table mode", g);
    float s18 = std::sin(18.f * kPi / 180.f), c18 = std::cos(18.f * kPi / 180.f);
    TRUE_("I5e", "table", "tilt 18 deg (between 12 and 25) stays", run(d, {s18, 0, c18}, 0.01f, 0.5f));
    float s30 = std::sin(30.f * kPi / 180.f), c30 = std::cos(30.f * kPi / 180.f);
    TRUE_("I5f", "table", "tilt 30 deg leaves table mode", !run(d, {s30, 0, c30}, 0.01f, 0.2f));
    TableDetector e;
    TRUE_("I5g", "table", "starting at 18 deg and still: does not enter (enter is 12)", !run(e, {s18, 0, c18}, 0.01f, 5.f));
    TableDetector f;
    TRUE_("I5h", "table", "flat but moving (0.1 rad/s, in bed): never enters", !run(f, {0, 0, 1}, 0.1f, 10.f));
    TableDetector h;
    TRUE_("I5i", "table", "face down: never enters", !run(h, {0, 0, -1}, 0.01f, 5.f));
    TableDetector p;
    run(p, {0, 0, 1}, 0.01f, 2.f);
    p.update({0, 0, 1}, 1.0f, dt);
    TRUE_("I5j", "table", "pick-up (1 rad/s) leaves table mode", !p.table());
  }
}
