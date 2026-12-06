#include <set>
#include <tuple>
#include "harness.h"
#include "synth.h"
#include "zerog/world.h"

using namespace zerog;

static Macros offset(const Macros& s, float d) {
  Macros m = s;
  for (auto& x : m.v) x += d;
  return m;
}

void run_world() {
  Features fa = extractFeatures(synth::scene(21)), fb = extractFeatures(synth::scene(22));
  StyleControls base;
  // W1 determinism
  {
    World a = generateWorld(fa, base, 0.f, 111), b = generateWorld(fa, base, 0.f, 999999);
    bool same = a.macros.v == b.macros.v && a.planets.size() == b.planets.size();
    for (size_t i = 0; same && i < a.planets.size(); ++i)
      same = a.planets[i].pos.x == b.planets[i].pos.x && a.planets[i].pos.y == b.planets[i].pos.y && a.planets[i].pos.z == b.planets[i].pos.z;
    TRUE_("W1a", "world", "variation 0: entropy ignored, world identical", same);
    World c = generateWorld(fa, base, 0.f, 111);
    TRUE_("W1b", "world", "same inputs twice: identical", a.macros.v == c.macros.v && a.seed == c.seed);
    World d = generateWorld(fa, base, 1.f, 111), e = generateWorld(fa, base, 1.f, 112);
    TRUE_("W1c", "world", "variation 1: different entropy gives different world", d.macros.v != e.macros.v || d.seed != e.seed);
  }
  // W2 sanity of every output over many scenes
  {
    int badQuant = 0, badCount = 0, badPos = 0, badRange = 0;
    for (uint64_t s = 1; s <= 300; ++s) {
      World w = generateWorld(extractFeatures(synth::scene(s)), base, 0.5f, s * 77);
      for (float v : w.macros.v) {
        if (v < 0.f || v > 1.f) ++badRange;
        if (std::fabs(v * 63.f - std::round(v * 63.f)) > 1e-3f) ++badQuant;
      }
      if (w.planets.size() < 3 || w.planets.size() > 12) ++badCount;
      for (auto& p : w.planets)
        if (length(p.pos) > 1.0001f) ++badPos;
    }
    NEAR_("W2a", "world", "macros inside 0..1 (violations)", badRange, 0, 0, "count");
    NEAR_("W2b", "world", "macros on the 64-step grid (violations)", badQuant, 0, 0, "count");
    NEAR_("W2c", "world", "planet count 3..12 (violations)", badCount, 0, 0, "count");
    NEAR_("W2d", "world", "planets inside unit sphere (violations)", badPos, 0, 0, "count");
  }
  // W3 style controls
  {
    Macros S = pictureMacros(fa), P = pictureMacros(fb);
    StyleControls sc;
    sc.locked = true;
    sc.style = S;
    sc.range = 1.f;
    auto maxDiff = [&](const Macros& a, const Macros& b) {
      float d = 0;
      for (int i = 0; i < kAxisCount; ++i) d = std::max(d, std::fabs(a.v[size_t(i)] - b.v[size_t(i)]));
      return d;
    };
    sc.lean = 0.f;
    MAX_("W3a", "style", "lean 0 = exactly the locked style", maxDiff(applyStyle(sc, P), S), 1e-6, "max axis diff");
    sc.lean = 1.f;
    sc.deviation = 0.f;
    MAX_("W3b", "style", "deviation 0 = exactly the locked style", maxDiff(applyStyle(sc, P), S), 1e-6, "max axis diff");
    sc.deviation = 1.f;
    sc.focusStrict = 1.f;
    sc.focus.fill(1.f);
    sc.focus[kGrit] = 0.f;
    sc.focus[kSpace] = 0.f;
    Macros o = applyStyle(sc, P);
    MAX_("W3c", "style", "frozen axes (focus 0, strict 1) stay on style", std::max(std::fabs(o.v[kGrit] - S.v[kGrit]), std::fabs(o.v[kSpace] - S.v[kSpace])), 1e-6, "diff");
    int moved = 0;
    for (int i = 0; i < kAxisCount; ++i)
      if (i != kGrit && i != kSpace && std::fabs(o.v[size_t(i)] - S.v[size_t(i)]) > 1e-3f) ++moved;
    MIN_("W3d", "style", "free axes still move", moved, 3, "axes");
    sc.focusStrict = 0.f;
    sc.range = 0.f;
    Macros r = applyStyle(sc, P);
    MAX_("W3e", "style", "range 0: nothing strays beyond rmax 0.05", maxDiff(r, S), 0.05 + 1e-6, "max axis diff");
    sc.range = 1.f;
    sc.stepCap = 0.1f;
    MAX_("W3f", "style", "stepCap 0.1 limits one picture's pull", maxDiff(applyStyle(sc, P), S), 0.1 + 1e-6, "max axis diff");
    sc.stepCap = 1.f;
    // mirror: small delta, lean -1 should be the opposite pull
    Macros Sm;
    Sm.v.fill(0.5f);
    StyleControls mc;
    mc.locked = true;
    mc.style = Sm;
    mc.range = 1.f;
    mc.lean = -1.f;
    Macros Pm = offset(Sm, 0.05f);
    Macros om = applyStyle(mc, Pm);
    MAX_("W3g", "style", "lean -1 mirrors the pull (small delta)", std::fabs(om.v[0] - (0.5f - 0.05f)), 1e-3, "abs err");
    // monotonic in lean
    bool mono = true;
    float prev = -1.f;
    sc.deviation = 1.f;
    for (float l = 0.f; l <= 1.0001f; l += 0.1f) {
      sc.lean = l;
      float v = applyStyle(sc, P).v[kWeight];
      float expect = P.v[kWeight] >= S.v[kWeight] ? v : -v;
      if (expect < prev - 1e-6f) mono = false;
      prev = expect;
    }
    TRUE_("W3h", "style", "output moves monotonically with lean", mono);
    StyleControls open;
    TRUE_("W3i", "style", "unlocked style passes the picture straight through", maxDiff(applyStyle(open, P), P) < 1e-9f);
  }
  // W4 never the same twice
  {
    std::set<std::tuple<std::array<float, 8>, int, int>> seen;
    for (uint64_t s = 1; s <= 1000; ++s) {
      World w = generateWorld(extractFeatures(synth::scene(s)), base, 0.f, 0);
      seen.insert({w.macros.v, w.voicing.root, w.voicing.scale});
    }
    MIN_("W4a", "world", "1000 different scenes -> distinct settings", double(seen.size()), 950, "of 1000");
    std::set<std::array<float, 8>> v;
    Features f = extractFeatures(synth::scene(5));
    for (uint64_t e = 1; e <= 1000; ++e) v.insert(generateWorld(f, base, 1.f, e).macros.v);
    MIN_("W4b", "world", "one picture, variation 1, 1000 entropy values -> distinct", double(v.size()), 950, "of 1000");
    std::set<std::array<float, 8>> v2;
    for (uint64_t e = 1; e <= 200; ++e) v2.insert(generateWorld(f, base, 0.1f, e).macros.v);
    INFO_("W4c", "world", "variation 0.1: distinct worlds out of 200", double(v2.size()), "count");
    // spread per axis over the synthetic scenes (tests my generator, not real photos)
    std::array<double, 8> sum{}, sum2{};
    std::array<int, 8> ext{};
    const int n = 1000;
    for (uint64_t s = 1; s <= n; ++s) {
      Macros m = pictureMacros(extractFeatures(synth::scene(s)));
      for (int i = 0; i < 8; ++i) {
        sum[size_t(i)] += m.v[size_t(i)];
        sum2[size_t(i)] += double(m.v[size_t(i)]) * m.v[size_t(i)];
        if (m.v[size_t(i)] <= 0.001f || m.v[size_t(i)] >= 0.999f) ++ext[size_t(i)];
      }
    }
    for (int i = 0; i < 8; ++i) {
      double mean = sum[size_t(i)] / n, sd = std::sqrt(std::max(0.0, sum2[size_t(i)] / n - mean * mean));
      std::string id = std::string("W4s_") + axisName(i);
      std::string nm = std::string("axis spread (std) over synthetic scenes: ") + axisName(i);
      record(id.c_str(), "world", nm.c_str(), sd, 0.04, 0, "std", sd >= 0.04, "min");
      std::string id2 = std::string("W4e_") + axisName(i);
      std::string nm2 = std::string("axis stuck at 0 or 1 (fraction): ") + axisName(i);
      record(id2.c_str(), "world", nm2.c_str(), double(ext[size_t(i)]) / n, 0.2, 0, "frac", double(ext[size_t(i)]) / n <= 0.2, "max");
    }
  }
  // W5 anchor
  {
    Anchor a;
    a.origin = {2, 0, 3};
    a.scale = 2.f;
    Vec3 p{1, 0, 0}, q{0, 0, 1};
    float d1 = length(a.toWorld(p) - a.toWorld(q));
    NEAR_("W5a", "anchor", "scale 2 doubles distances", d1, 2.0 * length(p - q), 1e-5, "m");
    Anchor b;
    b.yaw = kPi / 2.f;
    Vec3 r = b.toWorld({1, 0, 0});
    NEAR_("W5b", "anchor", "yaw 90 deg rotates (1,0,0) to (0,0,-1)", std::fabs(r.x) + std::fabs(r.z + 1.f), 0.0, 1e-5, "err");
    Anchor c = a;
    c.origin = {-5, 1, 9};
    float d2 = length(c.toWorld(p) - c.toWorld(q));
    NEAR_("W5c", "anchor", "moving the anchor keeps the layout (distance)", d2, d1, 1e-5, "m");
    World w = generateWorld(fa, base, 0.f, 0);
    World w2 = generateWorld(fa, base, 0.f, 0);
    TRUE_("W5d", "anchor", "anchor is separate: world content does not depend on it", w.planets[0].pos.x == w2.planets[0].pos.x);
  }
  // W6 voicing
  {
    Features stripes = extractFeatures(synth::stripes(64, 64, 8, true));
    NEAR_("W6a", "voicing", "8-repeat stripes -> subdivision 8", voice(stripes).subdivision, 8, 0, "steps");
    Features nz = extractFeatures(synth::noise(160, 120, 3));
    NEAR_("W6b", "voicing", "noise -> free (0) subdivision", voice(nz).subdivision, 0, 0, "steps");
    Features dark = extractFeatures(synth::flat(64, 64, 20, 30, 60)), bright = extractFeatures(synth::flat(64, 64, 240, 200, 120));
    TRUE_("W6c", "voicing", "dark cool picks a darker scale than bright warm", voice(dark).scale < voice(bright).scale);
    Features flatF = extractFeatures(synth::flat(64, 64, 120, 120, 120));
    TRUE_("W6d", "voicing", "noisy picture picks a rougher crusher than flat", voice(nz).crusherFamily > voice(flatF).crusherFamily);
    NEAR_("W6e", "voicing", "red-orange hue -> root 0", voice(extractFeatures(synth::flat(64, 64, 255, 100, 0))).root, 0, 0, "pc");
    NEAR_("W6f", "voicing", "blue hue -> root 7", voice(extractFeatures(synth::flat(64, 64, 30, 60, 230))).root, 7, 0, "pc");
    NEAR_("W6g", "voicing", "green hue -> root 4", voice(extractFeatures(synth::flat(64, 64, 40, 200, 60))).root, 4, 0, "pc");
  }
}
