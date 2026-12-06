// Tests for include/zerog/artcache.h
#include <vector>
#include "harness.h"
#include "zerog/artcache.h"
using namespace zerog::art;
using zerog::universe::DrawPlanet;

static DrawPlanet dp(int i, float sr, bool foc = false) { DrawPlanet d; d.index = i; d.sr = sr; d.focused = foc; return d; }
// Applies loads as the app would (everything succeeds, Large = 1.6 MB) and returns the number of Large loads requested.
static int settle(Cache& c, const std::vector<DrawPlanet>& v, uint64_t& frame, int frames, int* downgradeCount = nullptr, bool failLarge = false) {
  int largeLoads = 0; std::vector<Request> L, D;
  for (int f = 0; f < frames; ++f, ++frame) { c.update(v.data(), int(v.size()), frame, L, D); if (downgradeCount) *downgradeCount += int(D.size());
    for (auto& r : L) { if (r.level == Large) ++largeLoads; if (r.level == Large && failLarge) c.onFailed(r.index, Large); else c.onLoaded(r.index, r.level, r.level == Large ? 1600000u : 65536u); } }
  return largeLoads;
}

void run_artcache() {
  const size_t budget = 7u * 1024 * 1024;
  { Cache c; c.init(10, budget, 4); uint64_t fr = 0; int dg = 0; std::vector<DrawPlanet> v = {dp(0, 162, true)}; settle(c, v, fr, 5, &dg);
    int large = 0; for (int k = 0; k < 100; ++k) { v[0].sr = (k % 2) ? 158.f : 162.f; large += settle(c, v, fr, 1, &dg); }
    TRUE_("A1a", "art", "a planet wobbling around the Large threshold gets Large once and never flickers", c.resident(0) == Large && large == 0 && dg == 0); }
  { Cache c; c.init(50, budget * 10, 40); std::vector<DrawPlanet> v; for (int i = 0; i < 50; ++i) v.push_back(dp(i, 300, i == 0)); std::vector<Request> L, D; bool ok = true;
    for (uint64_t f = 0; f < 40; ++f) { c.update(v.data(), 50, f, L, D); int big = 0; for (auto& r : L) { big += r.level == Large; c.onLoaded(r.index, r.level, 1600000u); } ok = ok && big <= 1; }
    TRUE_("A1b", "art", "at most one Large load is requested per frame", ok); }
  { Cache c; c.init(60, budget, 4); uint64_t fr = 0; bool ok = true, bytesOk = true, focusKept = true; std::vector<Request> L, D; uint32_t rng = 7;
    for (int round = 0; round < 400; ++round) { std::vector<DrawPlanet> v; const int focus = int(rng % 60); rng = rng * 1664525u + 1013904223u;
      for (int i = 0; i < 60; ++i) { rng = rng * 1664525u + 1013904223u; v.push_back(dp(i, float(rng % 400), i == focus)); }
      c.update(v.data(), 60, fr++, L, D); for (auto& r : L) c.onLoaded(r.index, r.level, r.level == Large ? 1600000u : 65536u);
      ok = ok && c.residentLarge() <= 4; bytesOk = bytesOk && c.residentBytes() <= budget; for (auto& d : D) focusKept = focusKept && !(d.index == focus && d.level == Icon); }
    TRUE_("A1c", "art", "random flight: never more than maxLarge Large resident and bytes stay within budget", ok && bytesOk);
    TRUE_("A1c2", "art", "the focused planet's Large is never the one evicted", focusKept); }
  { Cache c; c.init(3, budget, 4); uint64_t fr = 0; std::vector<DrawPlanet> v = {dp(0, 300, true)}; const int first = settle(c, v, fr, 3, nullptr, true); const int again = settle(c, v, fr, 60, nullptr, true);
    TRUE_("A1d", "art", "a Large load that fails is asked for once and never retried", first == 1 && again == 0);
    TRUE_("A1d2", "art", "the planet keeps its Icon after the Large failure", c.resident(0) == Icon); }
  { Cache c; c.init(3, budget, 4); uint64_t fr = 0; std::vector<DrawPlanet> v = {dp(0, 300, true)}; settle(c, v, fr, 5); const bool had = c.resident(0) == Large;
    v[0] = dp(0, 10, false); int dg = 0; settle(c, v, fr, 60, &dg); TRUE_("A1e", "art", "a planet that leaves range drops Large after the hold time, to Icon", had && c.resident(0) != Large && dg >= 1);
    std::vector<DrawPlanet> none; settle(c, none, fr, 200); TRUE_("A1e2", "art", "and drops to Far once off screen, never below Far", c.resident(0) == Far); }
  { Cache c; c.init(0, budget, 4); std::vector<Request> L, D; DrawPlanet d = dp(5, 300, true); c.update(&d, 1, 1, L, D); c.onLoaded(-1, Large, 1); c.onFailed(99, Icon);
    Cache e; e.init(4, budget, 4); DrawPlanet bad[2] = {dp(-3, 300), dp(99, 300)}; e.update(bad, 2, 1, L, D); e.update(nullptr, 0, 2, L, D);
    TRUE_("A1f", "art", "empty cache, nullptr and out-of-range indices are safe", c.resident(5) == None && e.resident(-1) == None); }
  { Cache c; c.init(100, budget, 4); uint64_t fr = 0; std::vector<DrawPlanet> none; std::vector<Request> L, D; int maxFar = 0; for (int f = 0; f < 20; ++f) { c.update(none.data(), 0, fr++, L, D); int far = 0; for (auto& r : L) { far += r.level == Far; c.onLoaded(r.index, r.level, 16384); } maxFar = std::max(maxFar, far); }
    bool all = true; for (int i = 0; i < 100; ++i) all = all && c.resident(i) >= Far;
    TRUE_("A1g", "art", "Far art loads for every app, at most 8 per frame, so startup does not hitch", maxFar <= kMaxFarPerFrame && all); }
}
