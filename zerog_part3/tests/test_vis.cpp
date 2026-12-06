// Tests for include/zerog/palette.h and include/zerog/vis.h
#include <vector>
#include "harness.h"
#include "zerog/vis.h"
using namespace zerog;

static bool sane(const vis::PrimList& l) { for (int i = 0; i < l.size(); ++i) { const vis::Prim& p = l.at(i); if (!std::isfinite(p.x0) || !std::isfinite(p.y0) || !std::isfinite(p.x1) || !std::isfinite(p.y1)) return false; if (std::fabs(p.x0) > 4000 || std::fabs(p.y0) > 4000 || std::fabs(p.x1) > 4000 || std::fabs(p.y1) > 4000) return false; } return true; }
static analyze::Readout loud() { analyze::Readout r; for (int i = 0; i < analyze::kBands; ++i) r.bands[i] = 0.5f + 0.5f * std::sin(float(i)); r.peakDb = -0.5f; r.rmsDb = -8.f; r.peakHoldDb = -0.2f; r.correlation = 0.6f; r.width = 0.3f; return r; }

void run_vis() {
  TRUE_("V1a", "palette", "colours pack as ABGR (rubellite 0xB03A74 -> 0xFF743AB0, aquamarine and moonstone likewise)", pal::rubellite == 0xFF743AB0u && pal::aquamarine == pal::rgb(0x45, 0xB5, 0xAD) && ((pal::moonstone >> 24) & 255u) == 255u);
  TRUE_("V1b", "palette", "mix gives the ends at 0 and 1, a midpoint between, and survives NaN and out-of-range t", pal::mix(pal::ruby, pal::sapphire, 0) == pal::ruby && pal::mix(pal::ruby, pal::sapphire, 1) == pal::sapphire && ((pal::mix(pal::rgb(0, 0, 0), pal::rgb(200, 100, 50), 0.5f)) & 255u) == 100u && pal::mix(pal::ruby, pal::sapphire, NAN) == pal::ruby && pal::mix(pal::ruby, pal::sapphire, 9.f) == pal::sapphire);
  { vis::Synthwave sw; vis::Tunnel tu; vis::Console cn; bool ok1 = true, ok2 = true, ok3 = true; int maxN = 0; analyze::Readout silent, bad = loud(); bad.bands[3] = NAN; bad.bands[4] = 1e9f; bad.bands[5] = -5.f; const float dts[] = {0.f, 0.001f, 0.016f, 0.1f, 1.f, 1e9f, NAN, -1.f};
    for (int f = 0; f < 700; ++f) { const analyze::Readout& r = (f % 3 == 0) ? silent : ((f % 7 == 0) ? bad : loud()); const float dt = dts[f % 8];
      vis::PrimList a, b, c3; sw.frame(r, dt, a); tu.frame(r, dt, b); cn.frame(r, dt, c3); ok3 = ok3 && sane(c3) && c3.size() > 20; maxN = std::max(maxN, c3.size()); ok1 = ok1 && sane(a) && a.size() > 20; ok2 = ok2 && sane(b) && b.size() > 20; maxN = std::max(maxN, std::max(a.size(), b.size())); }
    TRUE_("V2a", "vis", "the synthwave scene emits finite coordinates for silence, loud, NaN and out-of-range bands and any frame time", ok1);
    TRUE_("V2b", "vis", "the tunnel scene does the same", ok2); TRUE_("V2d", "vis", "the console scene does the same", ok3); MAX_("V2c", "vis", "primitives per frame stay well under the 1500 cap", maxN, 1100, "prims"); }
  { analyze::Readout silent, lo = loud(); vis::Synthwave s1, s2; vis::Tunnel t1, t2; vis::PrimList l; for (int i = 0; i < 300; ++i) { l.clear(); s1.frame(silent, 0.016f, l); l.clear(); s2.frame(lo, 0.016f, l); l.clear(); t1.frame(silent, 0.016f, l); l.clear(); t2.frame(lo, 0.016f, l); }
    TRUE_("V3a", "vis", "silence keeps both scenes calm: speed well below the loud speed, but not frozen", s1.speed() < 0.5f * s2.speed() && t1.speed() < 0.5f * t2.speed() && s1.speed() > 0.05f && t1.speed() > 0.015f); }
  { vis::Tunnel a, b; vis::PrimList la, lb; const analyze::Readout r = loud(); float xs = 0, xt = 0; for (int i = 0; i < 100; ++i) { la.clear(); lb.clear(); a.frame(r, 0.016f, la); b.frame(r, 0.016f, lb); } for (int i = 0; i < la.size(); ++i) xs += la.at(i).x0 + 3 * la.at(i).y0; for (int i = 0; i < lb.size(); ++i) xt += lb.at(i).x0 + 3 * lb.at(i).y0;
    TRUE_("V3b", "vis", "scenes are deterministic: two instances given the same input draw the same frame", la.size() == lb.size() && xs == xt); }
  { vis::LedFade f; f.set({wav::LedCitrine, wav::LedCitrine}, true); const uint32_t c0 = f.depth(); f.set({wav::LedCitrine, wav::LedAquamarine}); f.update(0.15f); const uint32_t mid = f.depth(); for (int i = 0; i < 20; ++i) f.update(0.016f); const uint32_t end = f.depth();
    TRUE_("V4a", "leds", "a depth change crossfades: the colour is between old and new at 0.15 s and equal to the new one after 0.3 s", c0 == pal::withAlpha(pal::citrine, 1.f) && mid != c0 && mid != end && end == pal::withAlpha(pal::aquamarine, 1.f));
    f.set({wav::LedOff, wav::LedOff}); for (int i = 0; i < 40; ++i) f.update(0.016f); TRUE_("V4b", "leds", "both LEDs fade out for an unsupported file", ((f.rate() >> 24) & 255u) == 0u && ((f.depth() >> 24) & 255u) == 0u);
    vis::PrimList l; f.set({wav::LedGrey, wav::LedMoonstone}, true); f.draw(l, 100, 50); TRUE_("V4c", "leds", "drawing two LEDs emits a glow and a core for each and stays finite", l.size() == 4 && sane(l)); }
  { vis::PrimList l; analyze::Readout r = loud(); vis::drawSoundCheck(l, r, 100, 60, 400, 380); const int n1 = l.size(); const bool s1 = sane(l); const bool w1 = vis::monoWarn(r);
    r.correlation = -0.8f; vis::PrimList l2; vis::drawSoundCheck(l2, r, 100, 60, 400, 380); analyze::Readout q; q.correlation = -1.f; q.rmsDb = -120.f; analyze::Readout nan = loud(); nan.correlation = NAN; nan.peakDb = NAN; vis::PrimList l3; vis::drawSoundCheck(l3, nan, 0, 0, 300, 300);
    TRUE_("V5a", "soundcheck", "the overlay draws within the cap, finite, and warns only for a clearly out-of-phase signal that is audible", n1 > 40 && n1 < 260 && s1 && !w1 && vis::monoWarn(r) && !vis::monoWarn(q) && sane(l3)); }
  { std::vector<float> s(100000); for (size_t i = 0; i < s.size(); ++i) s[i] = std::sin(float(i) * 0.01f); s[7] = NAN; vis::PrimList l; vis::drawScope(l, s.data(), s.size(), 10, 10, 300, 100, pal::aquamarine); const int n = l.size(); vis::PrimList e; vis::drawScope(e, nullptr, 5, 0, 0, 1, 1, 0); vis::drawScope(e, s.data(), 0, 0, 0, 1, 1, 0); vis::drawScope(e, s.data(), 1, 0, 0, 1, 1, 0);
    TRUE_("V6a", "scope", "the scope decimates 100000 samples to at most 128 segments and handles null, empty and one-sample input", n > 0 && n <= 128 && sane(l) && e.size() == 0); }
}
