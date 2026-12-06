// Tests for the texture generator core: cascade.h, vault.h, vibes.h, names.h, batch.h, layer.h
#include <cmath>
#include <set>
#include <string>
#include "harness.h"
#include "zerog/batch.h"
#include "zerog/layer.h"
using namespace zerog;
using namespace zerog::gen;

static bool finiteAll(const std::vector<float>& v) { for (float x : v) if (!std::isfinite(x)) return false; return true; }

void run_texgen() {
  // ---- cascade ----
  { Cascade c; ParamSet p; const float before = p.v[kReso]; const int moved = c.turn(p, kTone, 0.9f);
    TRUE_("TG1", "texgen", "turning Tone up lowers Reso through the link", moved >= 1 && p.v[kReso] < before && p.v[kTone] == 0.9f); }
  { Cascade c; ParamSet p; c.turn(p, kMotion, 1.0f); TRUE_("TG2", "texgen", "turning Motion from 0.5 to 1 raises Rate by 0.15, Drift by 0.10 and Wobble from 0 to 0.20", std::fabs(p.v[kRate] - 0.65f) < 1e-4f && std::fabs(p.v[kDrift] - 0.60f) < 1e-4f && std::fabs(p.v[slotIndex(0)] - 0.20f) < 1e-4f); }
  { Cascade c; ParamSet p; bool ok = true; for (int i = 0; i < kParams; ++i) { c.turn(p, i, 1.f); c.turn(p, i, 0.f); c.turn(p, i, 0.37f); for (int j = 0; j < kParams; ++j) if (!(p.v[j] >= 0.f && p.v[j] <= 1.f)) ok = false; }
    TRUE_("TG3", "texgen", "any sequence of turns keeps every dial in 0..1 and never loops", ok); }
  { Cascade c; ParamSet p; TRUE_("TG4", "texgen", "bad dial numbers and NaN do nothing harmful", c.turn(p, -1, 0.5f) == 0 && c.turn(p, kParams, 0.5f) == 0 && (c.turn(p, kTone, NAN), p.v[kTone] == 0.f)); }
  // ---- vault ----
  { Vault v; v.dial[0] = 37; v.dial[1] = 81; v.dial[2] = 4; Vault w; TRUE_("TG5", "texgen", "the vault code round-trips as text", v.code() == "37-81-04" && Vault::parse("37-81-04", w) && w.dial[0] == 37 && w.dial[1] == 81 && w.dial[2] == 4 && w.seed() == v.seed()); }
  { Vault v; v.dial[0] = 1; TRUE_("TG6", "texgen", "dials wrap like a lock, and bad input is refused", v.turn(0, -2) && v.dial[0] == 99 && v.turn(1, 205) && v.dial[1] == 5 && !v.turn(3, 1) && !Vault::parse("100-1-1", v) && !Vault::parse("a", v) && !Vault::parse(nullptr, v)); }
  { Vault a, b; b.dial[2] = 1; TRUE_("TG7", "texgen", "different combinations and steps give different seeds, the same ones the same", a.seed() != b.seed() && a.stepSeed(0) != a.stepSeed(1) && a.stepSeed(5) == a.stepSeed(5) && Vault::fromEntropy(1).code() != Vault::fromEntropy(2).code()); }
  // ---- learner ----
  { Ranges r; Cascade c; Rng rng(7); ParamSet good; for (int i = 0; i < kParams; ++i) good.v[i] = 0.8f; for (int k = 0; k < 12; ++k) r.keep(good);
    TRUE_("TG8", "texgen", "keeping the same sound pulls every range toward it and narrows it", std::fabs(r.c[kTone] - 0.8f) < 0.05f && r.w[kTone] < 0.2f && r.lo(kTone) <= 0.8f && r.hi(kTone) >= 0.8f); }
  { Ranges r; Rng rng(3); bool floorOk = true; for (int k = 0; k < 3000; ++k) { ParamSet p; for (int i = 0; i < kParams; ++i) p.v[i] = rng.uniform(); if (rng.uniform() < 0.5f) r.keep(p); else r.discard(p);
      for (int i = 0; i < kParams; ++i) if (!(r.w[i] >= Ranges::kMinHalf - 1e-6f && r.hi(i) > r.lo(i) && r.c[i] >= 0.f && r.c[i] <= 1.f)) floorOk = false; }
    TRUE_("TG9", "texgen", "after 3000 random votes no range has collapsed or left 0..1", floorOk); }
  { Ranges r; ParamSet p; for (int i = 0; i < kParams; ++i) p.v[i] = 0.5f; const float before = r.c[kTone]; p.v[kTone] = 0.55f; r.discard(p); TRUE_("TG10", "texgen", "discarding a sound near the centre moves the centre away from it", r.c[kTone] < before && r.discards == 1); }
  { Ranges r; ParamSet p; for (int i = 0; i < kParams; ++i) p.v[i] = 0.2f + 0.02f * i; r.keep(p); r.keep(p); Ranges q; TRUE_("TG11", "texgen", "ranges save and load exactly, and damaged text is refused", q.parse(r.serialize()) && std::fabs(q.c[5] - r.c[5]) < 1e-3f && q.keeps == 2 && !q.parse("ranges 1 1\n0.5 0.5\n") && !q.parse("junk") && !q.parse("ranges 1 1\nnan nan\n")); }
  // ---- randomise ----
  { Ranges r; Cascade c; Rng a(99), b(99), d(100); ParamSet x = randomise(r, c, a), y = randomise(r, c, b), z = randomise(r, c, d); bool same = true, diff = false; for (int i = 0; i < kParams; ++i) { if (x.v[i] != y.v[i]) same = false; if (x.v[i] != z.v[i]) diff = true; }
    TRUE_("TG12", "texgen", "the same seed gives the same sound and another seed a different one", same && diff); }
  { Ranges r; Cascade c; ParamSet good; for (int i = 0; i < kParams; ++i) good.v[i] = 0.9f; for (int k = 0; k < 25; ++k) r.keep(good); bool in = true; Rng rng(5);
    for (int k = 0; k < 200; ++k) { ParamSet p = randomise(r, c, rng); for (int i = 0; i < kParams; ++i) if (p.v[i] < r.lo(i) - 1e-6f || p.v[i] > r.hi(i) + 1e-6f) in = false; }
    TRUE_("TG13", "texgen", "every random draw, cascade included, stays inside the learned ranges", in); }
  { Ranges r; Cascade c; Rng rng(11); double s = 0, s2 = 0; const int n = 400; for (int k = 0; k < n; ++k) { ParamSet p = randomise(r, c, rng); s += p.v[kTone]; s2 += double(p.v[kTone]) * p.v[kTone]; }
    const double m = s / n, sd = std::sqrt(s2 / n - m * m); TRUE_("TG14", "texgen", "with fresh ranges the draws spread over the dial (not stuck)", sd > 0.12 && m > 0.3 && m < 0.7); }
  // ---- names and batch ----
  { NameBook nb; std::set<std::string> seen; for (int i = 0; i < kNames; ++i) seen.insert(nb.take(uint64_t(i) * 7919u)); TRUE_("TG15", "texgen", "576 names are all different before any repeats, then the book starts over", int(seen.size()) == kNames && nb.used() == kNames && !nb.take(1).empty() && nb.used() == 1); }
  { Vault v; Ranges r; Cascade c; NameBook nb; auto b = makeBatch(v, 0, 5, r, c, nb); std::set<std::string> nm; std::set<uint64_t> sd; for (auto& k : b) { nm.insert(k.name); sd.insert(k.seed); }
    TRUE_("TG16", "texgen", "a batch of five has five names and five seeds, capped at 8", b.size() == 5 && nm.size() == 5 && sd.size() == 5 && makeBatch(v, 0, 99, r, c, nb).size() == size_t(kMaxBatch) && makeBatch(v, 0, -3, r, c, nb).empty()); }
  { Vault v; Ranges r; Cascade c; NameBook n1, n2; auto a = makeBatch(v, 3, 2, r, c, n1), b = makeBatch(v, 3, 2, r, c, n2); bool same = a[0].name == b[0].name && a[1].seed == b[1].seed; for (int i = 0; i < kParams; ++i) same = same && a[1].p.v[i] == b[1].p.v[i];
    TRUE_("TG17", "texgen", "the same vault and step recall the same candidates exactly", same); }
  { Vault v; Ranges r; Cascade c; NameBook nb; auto b = makeBatch(v, 0, 1, r, c, nb); Candidate back; const std::string t = serialize(b[0]);
    TRUE_("TG18", "texgen", "a candidate saves and loads exactly; damaged files are refused", parseCandidate(t, back) && back.name == b[0].name && back.seed == b[0].seed && std::fabs(back.p.v[kTone] - b[0].p.v[kTone]) < 1e-4f && !parseCandidate("junk", back) && !parseCandidate(t.substr(0, t.size() / 2), back) && !parseCandidate("candidate x\nseed 1\nnan\n", back)); }
  // ---- layer and mixer ----
  { Layer l; l.prepare(48000, 1); ParamSet p; float* q = p.v; q[kLevel] = 1.f; q[kPitch] = std::log2(440.f / 27.5f) / 7.f; q[kWave] = 0.f; q[kTone] = 1.f; q[kReso] = 0.f; q[kMotion] = 0.f; q[kDrift] = 0.f; q[kSub] = 0.f; q[kNoise] = 0.f; q[kSpread] = 0.f; l.set(q);
    std::vector<float> o(48000); float r; for (auto& x : o) l.process(x, r); int zc = 0; for (size_t i = 2000; i + 1 < o.size(); ++i) if (o[i] <= 0 && o[i + 1] > 0) ++zc;
    NEAR_("TG19", "texgen", "a plain sine layer at the Pitch dial for 440 Hz sounds at 440 Hz", zc * 48000.0 / (48000 - 2000), 440.0, 4.0, "Hz"); }
  { Layer l; l.prepare(48000, 1); ParamSet p; float* q = p.v; q[kLevel] = 0.f; l.set(q); float a = 1, b = 1; for (int i = 0; i < 100; ++i) l.process(a, b); TRUE_("TG20", "texgen", "Level zero is silent", a == 0.f && b == 0.f); }
  { bool ok = true; Rng rng(21); Ranges r; Cascade c; for (int k = 0; k < 30 && ok; ++k) { ParamSet p = randomise(r, c, rng); Mixer m; m.prepare(48000, 5); m.setActive(kMaxTracks); for (int t = 0; t < kMaxTracks; ++t) m.setTrack(t, p);
      std::vector<float> l(4096), rr(4096); for (int b = 0; b < 12; ++b) m.process(l.data(), rr.data(), 4096); ok = finiteAll(l) && finiteAll(rr); float pk = 0; for (float x : l) pk = std::max(pk, std::fabs(x)); if (pk > 12.f) ok = false; }
    TRUE_("TG21", "texgen", "30 random sounds on 4 tracks stay finite and bounded", ok); }
  { Ranges r; Cascade c; Rng rng(2); ParamSet p = randomise(r, c, rng); Mixer a, b; a.prepare(48000, 9); b.prepare(48000, 9); a.setActive(2); b.setActive(2); a.setTrack(0, p); b.setTrack(0, p); a.setTrack(1, p); b.setTrack(1, p);
    std::vector<float> l1(2048), r1(2048), l2(2048), r2(2048); a.process(l1.data(), r1.data(), 2048); b.process(l2.data(), r2.data(), 2048); bool same = true; for (int i = 0; i < 2048; ++i) if (l1[i] != l2[i] || r1[i] != r2[i]) same = false;
    TRUE_("TG22", "texgen", "the same settings and seed give identical audio", same); }
  { ParamSet p[4]; for (int t = 0; t < 4; ++t) for (int s = 0; s < kSlots; ++s) p[t].v[slotIndex(s)] = 1.f; Mixer m; m.prepare(48000, 1); m.setActive(4);
    const float full = m.costPct444(p, 4); const int fit = Mixer::maxTracksFor(60.f, p, 4); const int fitSmall = Mixer::maxTracksFor(10.f, p, 4); ParamSet q[4]; const float light = Mixer::maxTracksFor(60.f, q, 4);
    TRUE_("TG23", "texgen", "the cost estimate grows with tracks and switched-on textures and the budget limits the track count", full > 100.f && fit >= 1 && fit < 4 && fitSmall == 0 && light >= fit); }
  { Mixer m; m.prepare(48000, 1); ParamSet p; for (int s = 0; s < kSlots; ++s) p.v[slotIndex(s)] = 0.f; p.v[kLevel] = 1.f; m.setTrack(0, p); m.setMix(0, 1.f, 0.5f, true); std::vector<float> l(512), r(512); m.process(l.data(), r.data(), 512); bool silent = true; for (float x : l) if (x != 0.f) silent = false;
    m.setMix(0, 1.f, 0.5f, false); m.setMix(9, 1, 1, false); m.setTrack(-1, p); m.setActive(99); TRUE_("TG24", "texgen", "a muted track is silent and bad track numbers are ignored", silent && m.active() == kMaxTracks); }
}

#include "zerog/planets.h"
void run_planets() {
  { Ranges r; Macros m; for (int i = 0; i < kAxisCount; ++i) m.v[i] = 0.9f; const float w0 = r.w[kTone]; leanRanges(r, m, 0.5f);
    TRUE_("TG25", "texgen", "leaning toward a bright picture moves the Tone range up and keeps its width", r.c[kTone] > 0.65f && r.w[kTone] == w0 && r.c[slotIndex(2)] > 0.65f); }
  { Ranges r; Macros m; m.v[kWeight] = 0.9f; leanRanges(r, m, 1.f); TRUE_("TG26", "texgen", "a heavy picture lowers the Pitch range (inverted) and raises Sub", r.c[kPitch] < 0.2f && r.c[kSub] > 0.8f); }
  { Ranges r; Macros m; leanRanges(r, m, 0.f); bool same = true; for (int i = 0; i < kParams; ++i) if (r.c[i] != 0.5f) same = false; leanRanges(r, m, 5.f); TRUE_("TG27", "texgen", "strength 0 changes nothing; strength above 1 is clamped, not wild", same); }
  { Features f; f.lightMean = 0.41f; f.hue = 0.33f; f.sat = 0.5f; f.detail = 0.3f; f.warm = 0.6f; f.orientation = 0.2f; f.entropy = 0.55f; f.symLR = 0.4f; Features g = f; Features h = f; h.hue = 0.8f; h.lightMean = 0.9f;
    TRUE_("TG28", "texgen", "identical features give the same loose hash and different pictures a different one", looseHash(f) == looseHash(g) && looseHash(f) != looseHash(h)); }
  { Features base; base.lightMean = 0.43f; base.hue = 0.31f; base.sat = 0.52f; base.detail = 0.33f; base.warm = 0.58f; base.orientation = 0.27f; base.entropy = 0.52f; base.symLR = 0.43f; Rng rng(4); int same = 0; const int n = 400;
    for (int k = 0; k < n; ++k) { Features g = base; g.lightMean += rng.range(-0.01f, 0.01f); g.hue += rng.range(-0.01f, 0.01f); g.sat += rng.range(-0.01f, 0.01f); g.detail += rng.range(-0.01f, 0.01f); if (looseHash(g) == looseHash(base)) ++same; }
    TRUE_("TG29", "texgen", "a 1 % change in a photo's features keeps the loose hash most of the time (measured, not guaranteed)", same >= n * 0.7); }
  { Features f; f.lightMean = 0.5f; f.detail = 0.5f; f.entropy = 0.5f; StyleControls sc; World w = generateWorld(f, sc, 0.f, 0); PlanetTracks t = assignTracks(w, 4);
    bool sorted = true; for (int i = 1; i < t.n; ++i) if (w.planets[size_t(t.idx[i])].mass > w.planets[size_t(t.idx[i - 1])].mass) sorted = false;
    TRUE_("TG30", "texgen", "the heaviest planets become the tracks, heaviest first, at most 4", t.n >= 1 && t.n <= 4 && sorted && int(w.planets.size()) >= t.n); }
  { World w; Planet a, b; a.pos = {0, 0, 1}; a.mass = 0.9f; b.pos = {1, 0, 0}; b.mass = 0.2f; w.planets = {b, a}; PlanetTracks t = assignTracks(w, 4); Aimer aim;
    TRUE_("TG31", "texgen", "aiming straight at a planet selects its track, aiming at empty space selects none", t.n == 2 && t.idx[0] == 1 && aimedTrack(w, t, {0, 0, 0}, {0, 0, 1}, aim) == 0 && (aim = Aimer(), aimedTrack(w, t, {0, 0, 0}, {0, 1, 0}, aim) == -1)); }
  { World w; PlanetTracks t = assignTracks(w, 4); Aimer aim; TRUE_("TG32", "texgen", "a world with no planets gives no tracks and no crash", t.n == 0 && aimedTrack(w, t, {0, 0, 0}, {0, 0, 1}, aim) == -1 && defaultGain(w, t, 0) == 0.8f); }
}

#include "zerog/stream.h"
void run_stream() {
  using namespace zerog::gen;
  Vault v; Vault::parse("12-34-56", v); Cascade cas; NameBook names; Ranges learned;
  { Stream s; s.reset(); const Candidate a = s.next(v, learned, cas, names); const Candidate b = s.next(v, learned, cas, names);
    TRUE_("ST1", "texgen", "each next() is a new sound with its own name and seed", a.seed != b.seed && a.name != b.name && s.size() == 2 && s.position() == 1);
    const Candidate* p = s.back(); TRUE_("ST2", "texgen", "back() returns the earlier sound exactly", p && p->seed == a.seed && p->p.v[0] == a.p.v[0] && s.position() == 0);
    const Candidate again = s.next(v, learned, cas, names); TRUE_("ST3", "texgen", "next() after stepping back replays the following sound instead of making a new one", again.seed == b.seed && s.size() == 2);
    TRUE_("ST4", "texgen", "back() at the first sound says so", s.back() != nullptr && s.back() == nullptr); }
  { Stream s; s.reset(); Stream t; t.reset(); NameBook n2; const Candidate a = s.next(v, learned, cas, names); const Candidate b = t.next(v, learned, cas, n2);
    TRUE_("ST5", "texgen", "the same vault gives the same first sound", a.seed == b.seed && a.p.v[5] == b.p.v[5]); }
  { Stream s; s.reset(); s.setStyle(Style::kFree); float lo = 1.f, hi = 0.f; for (int i = 0; i < 60; ++i) { const Candidate& c = s.next(v, learned, cas, names); lo = std::min(lo, c.p.v[kLevel]); hi = std::max(hi, c.p.v[kLevel]); }
    Stream n; n.reset(); n.setStyle(Style::kNear); ParamSet anchor; for (int i = 0; i < kParams; ++i) anchor.v[i] = 0.5f; n.setAnchor(anchor); float mx = 0.f; for (int i = 0; i < 60; ++i) { const Candidate& c = n.next(v, learned, cas, names); for (int k = 0; k < kParams; ++k) mx = std::max(mx, std::fabs(c.p.v[k] - 0.5f)); }
    TRUE_("ST6", "texgen", "free draws spread over the dial, near stays inside its window around the sound", hi - lo > 0.5f && mx <= n.nearHalf() + 1e-4f); }
  { Stream s; s.reset(); s.setStyle(Style::kLearned); Ranges narrow; for (int i = 0; i < kParams; ++i) { narrow.c[i] = 0.8f; narrow.w[i] = 0.06f; } bool in = true; for (int i = 0; i < 40; ++i) { const Candidate& c = s.next(v, narrow, cas, names); for (int k = 0; k < kParams; ++k) if (c.p.v[k] < 0.74f - 1e-4f || c.p.v[k] > 0.86f + 1e-4f) in = false; }
    TRUE_("ST7", "texgen", "learned style stays inside the learned ranges", in); }
  { Stream s; s.reset(); s.setStyle(Style::kNear); const Candidate& c = s.next(v, learned, cas, names); (void)c; TRUE_("ST8", "texgen", "near with no sound to anchor on falls back to the whole dial rather than failing", s.size() == 1); }
  { Stream s; for (int i = 0; i < 5; ++i) s.next(v, learned, cas, names); s.widen(1000); const float hi = s.nearHalf(); s.widen(-1000); TRUE_("ST9", "texgen", "the near width is limited both ways", hi <= Stream::kNearMax + 1e-6f && s.nearHalf() >= Stream::kNearMin - 1e-6f); }
  { Stream s; for (int i = 0; i < 300; ++i) s.next(v, learned, cas, names); TRUE_("ST10", "texgen", "history is capped and the position stays valid", s.size() == Stream::kMaxHistory && s.current() != nullptr && s.position() == int(s.size()) - 1); }
  { Stream s; s.next(v, learned, cas, names); const Candidate b = s.next(v, learned, cas, names); s.next(v, learned, cas, names); s.back(); s.dropCurrent(); TRUE_("ST11", "texgen", "a dropped sound is gone from the history", s.size() == 2 && s.current() && s.current()->seed != b.seed); }
  { Stream s; s.cycleStyle(); const Style a = s.style(); s.cycleStyle(); const Style b = s.style(); s.cycleStyle(); TRUE_("ST12", "texgen", "cycling goes learned, near, free, learned", a == Style::kNear && b == Style::kFree && s.style() == Style::kLearned); }
}

void run_layering() {
  using namespace zerog::gen;
  Vault v; Vault::parse("12-34-56", v); Cascade cas; Ranges r; Mixer m; m.prepare(48000.0, 1); ParamSet s[4];
  for (int t = 0; t < 4; ++t) { zerog::Rng rng(v.stepSeed(uint32_t(t))); s[t] = randomise(r, cas, rng); m.setTrack(t, s[t]); m.setMix(t, 0.8f, 0.5f, false); }
  static float l[4096], rr[4096]; double e[5] = {0, 0, 0, 0, 0};
  for (int a = 1; a <= 4; ++a) { m.setActive(a); m.process(l, rr, 4096); for (int i = 0; i < 4096; ++i) e[a] += double(l[i]) * l[i]; }
  TRUE_("LY1", "texgen", "the mixer adds each further track: more energy with 2, 3 and 4 tracks than with one", e[2] > e[1] && e[3] > e[2] && e[4] > e[3]);
  Mixer q; q.prepare(48000.0, 1); for (int t = 0; t < 4; ++t) { q.setTrack(t, s[t]); q.setMix(t, 0.8f, 0.5f, t != 2); } q.setActive(4); double em = 0; q.process(l, rr, 4096); for (int i = 0; i < 4096; ++i) em += double(l[i]) * l[i];
  TRUE_("LY2", "texgen", "a muted track is left out of the sum", em < e[4]);
  int under = 0; for (int k = 0; k < 75; ++k) { ParamSet x[4]; for (int t = 0; t < 4; ++t) { zerog::Rng rng(v.stepSeed(uint32_t(4 * k + t))); x[t] = randomise(r, cas, rng); } if (Mixer::maxTracksFor(55.f, x, 4) < 4) ++under; }
  INFO_("LY3", "texgen", "random 4-track sets that the 55% ESTIMATE would have cut below 4 tracks (why the app no longer uses it to decide)", double(under), "of 75");
}

void run_solo() {
  using namespace zerog::gen;
  TRUE_("SO1", "texgen", "with no solo everything not muted, dropped or suspended is heard", trackAudible(false, false, false, false, false) && !trackAudible(true, false, false, false, false) && !trackAudible(false, false, true, false, false) && !trackAudible(false, false, false, true, false));
  TRUE_("SO2", "texgen", "with a solo only soloed tracks are heard, and a dropped soloed track is silent", trackAudible(false, true, false, false, true) && !trackAudible(false, false, false, false, true) && !trackAudible(false, true, true, false, true));
  { const bool a[4] = {true, true, true, false}; const float c[4] = {10.f, 31.f, 12.f, 99.f}; TRUE_("SO3", "texgen", "the suspension picks the most expensive AUDIBLE track", pickSuspend(a, c, 4) == 1); }
  { const bool a[4] = {false, true, false, false}; const float c[4] = {10.f, 31.f, 12.f, 99.f}; TRUE_("SO4", "texgen", "a lone audible track is never suspended", pickSuspend(a, c, 4) == -1); }
  { Vault v; Vault::parse("12-34-56", v); Cascade cas; Ranges r; ParamSet p; zerog::Rng rng(v.stepSeed(3)); p = randomise(r, cas, rng); const float c = trackCostPct444(p); TRUE_("SO5", "texgen", "a track's cost is at least its two layers and the rack base", c >= 2 * kLayerCostPct444 + 2.0f); }
  { Vault v; Vault::parse("12-34-56", v); Cascade cas; Ranges r; Mixer m; m.prepare(48000.0, 1); ParamSet s[4]; for (int t = 0; t < 4; ++t) { zerog::Rng rng(v.stepSeed(uint32_t(t))); s[t] = randomise(r, cas, rng); m.setTrack(t, s[t]); }
    static float l[2048], rr[2048]; double e[4] = {0, 0, 0, 0}; m.setActive(4);
    for (int solo = 0; solo < 4; ++solo) { Mixer q = m; for (int t = 0; t < 4; ++t) q.setMix(t, 0.8f, 0.5f, t != solo); q.process(l, rr, 2048); for (int i = 0; i < 2048; ++i) e[solo] += double(l[i]) * l[i]; }
    TRUE_("SO6", "texgen", "each track soloed on its own gives sound, and a different amount", e[0] > 0 && e[1] > 0 && e[2] > 0 && e[3] > 0 && !(e[0] == e[1] && e[1] == e[2] && e[2] == e[3])); }
}
