// Tests for include/zerog/universe.h: layout, flight camera with log scale, projection, warp.
#include <cstring>
#include <string>
#include <vector>
#include "harness.h"
#include "zerog/universe.h"
using namespace zerog::universe;

static std::vector<AppKey> keys(int n, int recent = 0, const char* letters = nullptr) {
  std::vector<AppKey> k;
  for (int i = 0; i < n; ++i) {
    AppKey a; a.seed = zerog::space::hashStr(("APP" + std::to_string(i)).c_str());
    a.letter = letters ? letters[i % int(std::strlen(letters))] : char('A' + (i * 26) / std::max(n, 1));
    a.recent = i < recent; k.push_back(a);
  }
  return k;
}
static double dist(const V3d& a, const V3d& b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z)); }
static bool fin(const V3d& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
static double minClear(const Universe& u, const V3d& p) { double m = 1e300; for (auto& pl : u.planets()) m = std::min(m, dist(p, pl.pos) - pl.radius); return m; }

void run_universe() {
  // U1 layout
  { auto k = keys(500, 12); Universe a, b; a.build(k.data(), 500); b.build(k.data(), 500);
    bool same = a.planets().size() == 500 && b.planets().size() == 500; for (size_t i = 0; same && i < 500; ++i) same = a.planets()[i].pos.x == b.planets()[i].pos.x && a.planets()[i].pos.y == b.planets()[i].pos.y && a.planets()[i].pos.z == b.planets()[i].pos.z;
    TRUE_("U1a", "universe", "layout is deterministic for the same apps", same);
    double worst = 1e9; for (size_t i = 0; i < 500; ++i) for (size_t j = i + 1; j < 500; ++j) { const auto &p = a.planets()[i], &q = a.planets()[j]; worst = std::min(worst, dist(p.pos, q.pos) - p.radius - q.radius); }
    MIN_("U1b", "universe", "no two of 500 planets overlap (min surface gap, >= kMinGap)", worst, kMinGap - 1e-9, "units");
    bool recentHome = true; for (int i = 0; i < 12; ++i) recentHome = recentHome && a.planets()[size_t(i)].galaxy == 0;
    TRUE_("U1e", "universe", "recent apps live in the home galaxy and the first warp target is Recent", recentHome && !a.warpTargets().empty() && a.warpTargets()[0].label == '*');
    bool tgt = true; for (auto& t : a.warpTargets()) { tgt = tgt && t.planet >= 0 && t.planet < 500; if (t.label != '*') tgt = tgt && a.planets()[size_t(t.planet)].letter == t.label; }
    TRUE_("U1f", "universe", "every warp target points at a real planet of that letter", tgt);
    int distinct = 0; bool seen[256] = {}; for (auto& t : a.warpTargets()) { if (t.label != '*' && !seen[uint8_t(t.label)]) { seen[uint8_t(t.label)] = true; ++distinct; } }
    int letters = 0; bool has[256] = {}; for (int i = 12; i < 500; ++i) if (!has[uint8_t(k[size_t(i)].letter)]) { has[uint8_t(k[size_t(i)].letter)] = true; ++letters; }
    TRUE_("U1g", "universe", "one warp target per non-empty letter group", distinct == letters); }
  { Universe e; e.build(nullptr, 0); Universe o; auto k = keys(1); o.build(k.data(), 1);
    TRUE_("U1c", "universe", "0 and 1 apps build, home is finite, targets are valid", fin(e.home()) && fin(o.home()) && e.planets().empty() && o.planets().size() == 1 && e.warpTargets().empty()); }
  { AppKey a{1, '#', false}; Universe u; const char odd[] = {'3', '_', char(0xC3)}; std::vector<AppKey> k; for (char c : odd) { AppKey x = a; x.seed += uint32_t(k.size()); x.letter = letterOf(c); k.push_back(x); }
    bool ok = true; for (auto& x : k) ok = ok && x.letter == '#'; u.build(k.data(), int(k.size()));
    TRUE_("U1d", "universe", "digits, symbols and non-ASCII bytes fall in group #, and still get a warp target", ok && u.warpTargets().size() == 1 && u.warpTargets()[0].label == '#'); }

  // U2 flight
  { auto k = keys(40, 3); Universe u; u.build(k.data(), 40); Flight f; f.init(&u);
    FlightInput in; in.z = 1.f; const double z0 = f.pos().z; double s0 = f.scale(); for (int i = 0; i < 90; ++i) f.step(1.0 / 30, in);
    const double dzBig = f.pos().z - z0; TRUE_("U2a", "universe", "holding forward moves the camera along +z", dzBig > 0.1 && fin(f.pos()));
    // speed is proportional to scale
    Flight g; g.init(&u); FlightInput idle; for (int i = 0; i < 60; ++i) g.step(1.0 / 30, idle); in = FlightInput(); in.z = 1.f; for (int i = 0; i < 30; ++i) g.step(1.0 / 30, in);
    const double v = std::fabs(g.speed()), sc = g.scale(); NEAR_("U2a2", "universe", "speed / scale is about kBaseSpeed when moving freely", v / sc, kBaseSpeed, kBaseSpeed * 0.35, "1/s"); (void)s0; }
  { Universe u; auto k = keys(1); u.build(k.data(), 1); const Planet& pl = u.planets()[0]; Flight f; f.init(&u); f.setPos({pl.pos.x, pl.pos.y, pl.pos.z - 40});
    FlightInput idle; for (int i = 0; i < 120; ++i) f.step(1.0 / 30, idle); FlightInput in; in.z = 1.f;
    double prevL = f.logScale(); bool mono = true; double prevD = 1e9; int steps = 0;
    for (int i = 0; i < 400; ++i) { f.step(1.0 / 30, in); const double d = f.nearestSurface(); if (d < prevD - 1e-9 && f.logScale() > prevL + 0.02) mono = false; prevL = f.logScale(); prevD = d; ++steps; }
    TRUE_("U2b", "universe", "while approaching a planet the scale never grows (you shrink as you close in)", mono);
    TRUE_("U2c", "universe", "flying straight into a planet for 13 s never ends inside it (>= 1.02 radius from centre)", dist(f.pos(), pl.pos) >= pl.radius * 1.02 - 1e-9);
    in = FlightInput(); for (int i = 0; i < 900; ++i) f.step(1.0 / 30, in); const double Lnear = f.logScale();
    in.z = -1.f; for (int i = 0; i < 300; ++i) f.step(1.0 / 30, in); TRUE_("U2b2", "universe", "backing away makes the scale grow again", f.logScale() > Lnear + 0.5); }
  { auto k = keys(30, 2); Universe u; u.build(k.data(), 30); const double dts[] = {1e-6, 0.016, 1.0, 5.0, std::nan(""), 1e9, -1.0}; bool ok = true;
    for (double dt : dts) { Flight f; f.init(&u); FlightInput in; in.sx = 1e30f; in.sy = NAN; in.z = 1.f; in.shrink = 1e30f; in.pinch = NAN; in.dragX = -1e30f;
      for (int i = 0; i < 50; ++i) f.step(dt, in);
      in = FlightInput(); in.z = 1.f;
      for (int i = 0; i < 50; ++i) f.step(dt, in);
      ok = ok && fin(f.pos()) && std::isfinite(f.logScale()) && f.logScale() >= kMinLogScale - 1e-9 && f.logScale() <= kMaxLogScale + 1e-9 && std::isfinite(f.roll()) && minClear(u, f.pos()) >= -1e-6; }
    TRUE_("U2d", "universe", "dt from 1e-6 to 1e9, negative or NaN, and NaN/huge input keep position and scale finite, clamped and outside every planet", ok); }
  { auto k = keys(30); Universe u; u.build(k.data(), 30); Flight f; f.init(&u); FlightInput idle; for (int i = 0; i < 90; ++i) f.step(1.0 / 30, idle); const double Lauto = f.logScale();
    FlightInput in; in.shrink = 1.f; for (int i = 0; i < 60; ++i) f.step(1.0 / 30, in); const double Lsh = f.logScale(); in = FlightInput(); for (int i = 0; i < 120; ++i) f.step(1.0 / 30, in);
    TRUE_("U2e", "universe", "holding shrink lowers the scale below auto, and releasing returns to auto within 4 s", Lsh < Lauto - 0.5 && std::fabs(f.logScale() - Lauto) < 0.15); }
  { auto k = keys(30); Universe u; u.build(k.data(), 30); Flight f; f.init(&u); FlightInput in; in.sx = 1.f; double mx = 0; for (int i = 0; i < 90; ++i) { f.step(1.0 / 30, in); mx = std::max(mx, std::fabs(double(f.roll()))); }
    in = FlightInput(); for (int i = 0; i < 150; ++i) f.step(1.0 / 30, in);
    TRUE_("U2f", "universe", "the camera banks into a turn, never past kBank, and levels out when released", mx > 0.05 && mx <= kBank + 1e-6 && std::fabs(f.roll()) < 0.005); }
  { Universe u; u.build(nullptr, 0); Flight f; f.init(&u); FlightInput in; in.z = 1.f; in.sx = 0.5f; for (int i = 0; i < 100; ++i) f.step(0.05, in); std::vector<DrawPlanet> it; std::vector<zerog::space::Star> st; f.project(960, 544, it, st);
    TRUE_("U2g", "universe", "empty universe: flight, projection and stars still work", fin(f.pos()) && it.empty() && !st.empty()); }

  // U3 projection
  { std::vector<AppKey> k = keys(1); Universe u; u.build(k.data(), 1); const Planet& pl = u.planets()[0]; Flight f; f.init(&u); f.setPos({pl.pos.x, pl.pos.y, pl.pos.z - 10.0});
    std::vector<DrawPlanet> it; std::vector<zerog::space::Star> st; f.project(960, 544, it, st);
    const double focal = 0.9 * 544; bool ok = it.size() == 1; if (ok) { NEAR_("U3a1", "universe", "planet radius on screen = focal * r / depth", it[0].sr, focal * pl.radius / 10.0, 1e-3, "px"); NEAR_("U3a2", "universe", "a planet straight ahead is centred", it[0].sx, 480.0, 1e-3, "px"); NEAR_("U3a3", "universe", "…vertically too", it[0].sy, 272.0, 1e-3, "px"); }
    TRUE_("U3a", "universe", "one planet ahead gives one draw item", ok);
    TRUE_("U3d", "universe", "the planet under the screen centre is focused", ok && it[0].focused);
    f.setPos({pl.pos.x, pl.pos.y, pl.pos.z + 10.0}); f.project(960, 544, it, st); TRUE_("U3b", "universe", "a planet behind the camera is culled", it.empty()); }
  { auto k = keys(60, 3); Universe u; u.build(k.data(), 60); Flight f; f.init(&u); std::vector<DrawPlanet> it; std::vector<zerog::space::Star> st; bool sorted = true, finite = true, focusOne = true;
    FlightInput in; in.z = 0.7f; in.sx = 0.3f; for (int i = 0; i < 600; ++i) { f.step(1.0 / 60, in); f.project(960, 544, it, st);
      for (size_t j = 1; j < it.size(); ++j) sorted = sorted && it[j - 1].depth >= it[j].depth;
      int fc = 0; for (auto& d : it) { finite = finite && std::isfinite(d.sx) && std::isfinite(d.sy) && std::isfinite(d.sr) && std::isfinite(d.depth) && d.alpha >= 0 && d.alpha <= 1; fc += d.focused ? 1 : 0; if (d.reachable) finite = finite && d.focused && d.sr >= 60; }
      focusOne = focusOne && fc <= 1; for (auto& s : st) finite = finite && std::isfinite(s.sx) && std::isfinite(s.sy) && std::isfinite(s.len); }
    TRUE_("U3c", "universe", "draw lists are sorted far to near and finite over a 10 s flight", sorted && finite);
    TRUE_("U3e", "universe", "at most one planet is focused, and reachable implies focused and large (>= 60 px)", focusOne && finite); }

  // U4 warp
  { auto k = keys(120, 4); Universe u; u.build(k.data(), 120); Flight f; f.init(&u); const int target = u.warpTargets().back().planet; const Planet& pl = u.planets()[size_t(target)];
    f.warpTo(target); bool started = f.warping(); double t = 0, minC = 1e300; while (f.warping() && t < 8.0) { f.step(1.0 / 60, FlightInput()); t += 1.0 / 60; minC = std::min(minC, minClear(u, f.pos())); }
    TRUE_("U4a", "universe", "warp starts and arrives within 6 s of simulated time, within 3 radii of the target", started && !f.warping() && t <= 6.01 && dist(f.pos(), pl.pos) <= pl.radius * 3.05);
    TRUE_("U4b", "universe", "the warp path never enters a planet", minC >= -1e-9);
    f.warpTo(target); FlightInput idle; for (int i = 0; i < 20; ++i) f.step(1.0 / 60, idle); FlightInput in; in.sx = 0.6f; f.step(1.0 / 60, in);
    TRUE_("U4c", "universe", "stick input cancels a warp in flight and the camera stays finite", !f.warping() && fin(f.pos()));
    f.warpTo(-1); f.warpTo(1000000); f.warpTo(int(u.planets().size())); TRUE_("U4d", "universe", "warp to an invalid index is a safe no-op", !f.warping());
    f.warpTo(target); for (int i = 0; i < 600; ++i) f.step(1.0 / 60, idle); f.warpTo(target); int n = 0; while (f.warping() && n < 1000) { f.step(1.0 / 60, idle); ++n; }
    TRUE_("U4g", "universe", "warp to the planet you are already at finishes quickly and stays outside it", !f.warping() && n < 400 && minClear(u, f.pos()) >= -1e-9);
    f.goHome(); n = 0; while (f.warping() && n < 1000) { f.step(1.0 / 60, idle); ++n; }
    TRUE_("U4e", "universe", "Home flies back to the home position", !f.warping() && dist(f.pos(), u.home()) < 1e-6 + 0.2 * (1 + std::fabs(u.home().z))); }
  { auto k = keys(200, 4); Universe u; u.build(k.data(), 200); double mx = 0, mn = 1e9; for (auto& t : u.warpTargets()) { Flight f; f.init(&u); f.warpTo(t.planet); double tt = 0; while (f.warping() && tt < 10) { f.step(1.0 / 60, FlightInput()); tt += 1.0 / 60; } mx = std::max(mx, tt); mn = std::min(mn, tt); }
    MAX_("U4f", "universe", "the longest warp across the whole universe", mx, 6.01, "s"); MIN_("U4f2", "universe", "no warp is shorter than the minimum glide", mn, 1.19, "s"); }
}
