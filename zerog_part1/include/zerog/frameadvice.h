// ZERO-G: reads the HUD's frame log (ux0:data/zerog_hud/frames.csv) and turns it into plain advice for the Perf app: clocks, render scale, FPS cap.
// Pure logic, no Vita calls, tested on the PC. The advice is a suggestion staged for the user to apply; it is never applied automatically.
//
// Honest limits: the log only shows what the game and the HUD could see. It cannot tell a CPU-bound game from a GPU-bound one by itself, so the busiest-core
// reading is used as a clue; it can be wrong. Every threshold below is a first guess. A log with few rows says so instead of guessing.
//
// Row format written by the HUD plugin (one row every 5 s while logging is on):
//   v2,TITLEID,seconds,avgFps,low1Fps,worstMs,DISPWxDISPH,RENDERWxRENDERH,armMHz,cpuBusiestPct,tempC
// Older rows without the "v2," start are ignored.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include "perfprofile.h"

namespace zerog {
namespace perf {

struct FrameRow { std::string title; int secs = 0, avg = 0, low1 = 0, worstMs = 0, mhz = 0, cpu = 0; Res disp, render; float tempC = -1.f; };

inline std::vector<FrameRow> parseFrameRows(const std::string& text, size_t maxRows = 20000) {
  std::vector<FrameRow> out; size_t pos = 0;
  while (pos < text.size()) {
    size_t e = text.find('\n', pos); if (e == std::string::npos) e = text.size();
    std::string l = text.substr(pos, e - pos); pos = e + 1; while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
    if (l.compare(0, 3, "v2,") != 0 || l.size() > 120) continue;
    char id[16] = {0}; FrameRow r; int dw, dh, rw, rh; float t; int n = 0;
    if (std::sscanf(l.c_str(), "v2,%15[A-Z0-9],%d,%d,%d,%d,%dx%d,%dx%d,%d,%d,%f%n", id, &r.secs, &r.avg, &r.low1, &r.worstMs, &dw, &dh, &rw, &rh, &r.mhz, &r.cpu, &t, &n) < 12) continue;
    if (!validTitleId(id) || r.avg < 0 || r.avg > 240 || r.low1 < 0 || r.low1 > 240 || r.worstMs < 0 || r.worstMs > 60000 || r.cpu < 0 || r.cpu > 100 || r.mhz < 0 || r.mhz > 1000) continue;
    if (!(t == t) || t < -50.f || t > 150.f) continue;
    r.title = id; r.disp = {dw, dh}; r.render = {rw, rh}; r.tempC = t; out.push_back(r);
    if (out.size() > maxRows) out.erase(out.begin(), out.begin() + long(out.size() - maxRows));
  }
  return out;
}

struct Summary {
  int rows = 0, seconds = 0, target = 0, worstMs = 0, mhz = 0; float avg = 0, low1Mean = 0, low1Min = 0, shareBelow = 0, cpuMean = 0, tempMax = -1.f; Res disp, render;
};

// The last `maxRows` rows (default 10 minutes) for one game.
inline Summary summarize(const std::vector<FrameRow>& all, const char* title, const GameCfg& cfg, size_t maxRows = 120) {
  Summary s; std::vector<const FrameRow*> v; for (const FrameRow& r : all) if (r.title == title) v.push_back(&r);
  if (v.size() > maxRows) v.erase(v.begin(), v.begin() + long(v.size() - maxRows));
  s.rows = int(v.size()); s.seconds = s.rows * 5; if (!s.rows) return s;
  std::vector<int> avgs; double a = 0, l = 0, c = 0; s.low1Min = 1e9f;
  for (const FrameRow* r : v) { a += r->avg; l += r->low1; c += r->cpu; avgs.push_back(r->avg); s.low1Min = std::min(s.low1Min, float(r->low1)); s.worstMs = std::max(s.worstMs, r->worstMs); s.tempMax = std::max(s.tempMax, r->tempC); }
  s.avg = float(a / s.rows); s.low1Mean = float(l / s.rows); s.cpuMean = float(c / s.rows); std::sort(avgs.begin(), avgs.end()); const int p90 = avgs[size_t(std::min<int>(s.rows - 1, int(0.9 * s.rows)))];
  // a game capped at 30 averages about 30 or less; anything clearly above that is a 60 fps game dropping
  s.target = cfg.fps ? cfg.fps : (p90 >= 34 ? 60 : (p90 >= 23 ? 30 : 20));
  int below = 0; for (const FrameRow* r : v) if (float(r->low1) < 0.85f * float(s.target)) ++below; s.shareBelow = float(below) / float(s.rows);
  s.disp = v.back()->disp; s.render = v.back()->render; s.mhz = v.back()->mhz; return s;
}

inline int scaleStepOf(const Res& r) { int best = 2; long bd = 1L << 40; for (int i = 0; i < kScaleN; ++i) { const long d = std::labs(long(scaleRes(i).w) - r.w); if (d < bd) { bd = d; best = i; } } return best; }

enum Kind { KindNeedData = 0, KindFine, KindCool, KindNotApplied, KindRaiseCpu, KindRaiseGpu, KindLowerScale, KindCapFps, KindTryHigher };
struct Suggestion { Kind kind = KindNeedData; std::string text; int dev = -1, mhz = 0, scaleStep = -1, fps = 0; bool stageable = false; };

inline std::vector<Suggestion> advise(const Summary& s, const Profile& prof, const GameCfg& cfg, int scaleStep) {
  std::vector<Suggestion> v; char b[200];
  if (s.rows < 6) { Suggestion x; x.kind = KindNeedData; snprintf(b, sizeof b, "Only %d s of data. Play this game for a minute or two with HUD frame logging on, then come back.", s.seconds); x.text = b; v.push_back(x); return v; }
  const bool hot = s.tempMax >= 50.f;
  if (hot) { Suggestion x; x.kind = KindCool; snprintf(b, sizeof b, "The battery reached %.0f C. Do not raise clocks now; let it cool, or lower the load.", s.tempMax); x.text = b; v.push_back(x); }
  if (cfg.ib && s.render.w > 0 && std::abs(s.render.w - cfg.ibRes.w) * 100 > 8 * cfg.ibRes.w) {
    Suggestion x; x.kind = KindNotApplied; snprintf(b, sizeof b, "Perf asks for %dx%d but the game rendered %dx%d. The render scale may not be applying to this game (check the VitaGrafix patch list).", cfg.ibRes.w, cfg.ibRes.h, s.render.w, s.render.h); x.text = b; v.push_back(x); }
  if (cfg.fps && s.avg > float(cfg.fps) * 1.15f) { Suggestion x; x.kind = KindNotApplied; snprintf(b, sizeof b, "The FPS cap is %d but the game averaged %.0f. The cap may not be applying.", cfg.fps, s.avg); x.text = b; v.push_back(x); }
  const bool struggling = s.shareBelow > 0.10f || s.low1Mean < 0.85f * float(s.target);
  if (!struggling) {
    Suggestion x; x.kind = KindFine; snprintf(b, sizeof b, "Smooth for %d s: average %.0f fps, 1%% low %.0f, target %d. Nothing needs changing.", s.seconds, s.avg, s.low1Mean, s.target); x.text = b; v.push_back(x);
    if (!hot && cfg.ib && scaleStep >= 0 && scaleStep < kScaleN - 1 && s.low1Min >= 0.95f * float(s.target) && float(s.worstMs) <= 1.5f * 1000.f / float(s.target)) {
      Suggestion y; y.kind = KindTryHigher; y.scaleStep = scaleStep + 1; y.stageable = true; snprintf(b, sizeof b, "Optional: try the render scale one step up (%s). The log cannot show how much headroom is left, so test it.", scaleName(y.scaleStep)); y.text = b; v.push_back(y); }
    return v;
  }
  snprintf(b, sizeof b, "Drops: %.0f%% of the time the 1%% low was under 85%% of %d fps (average %.0f, 1%% low %.0f, worst frame %d ms).", s.shareBelow * 100.f, s.target, s.avg, s.low1Mean, s.worstMs);
  { Suggestion x; x.kind = KindNeedData; x.text = b; x.stageable = false; v.push_back(x); }
  const bool cpuBound = s.cpuMean >= 85.f;
  if (!hot) {
    if (cpuBound) { const int cur = prof.manual[Cpu] ? prof.mhz[Cpu] : 0;
      if (cur < 444) { Suggestion x; x.kind = KindRaiseCpu; x.dev = Cpu; x.mhz = cur ? stepMhz(Cpu, cur, 1) : 444; if (x.mhz > 444) x.mhz = 444; snprintf(b, sizeof b, "The busiest core averaged %.0f%%, so the CPU may be the limit. Set the CPU to %d MHz.", s.cpuMean, x.mhz); x.text = b; x.stageable = true; v.push_back(x); }
      else { Suggestion x; x.kind = KindFine; x.text = "The CPU looks like the limit and is already at 444 MHz, the official maximum. More clock is not offered here."; v.push_back(x); } }
    else { const int cur = prof.manual[Gpu] ? prof.mhz[Gpu] : 0;
      if (cur < 222) { Suggestion x; x.kind = KindRaiseGpu; x.dev = Gpu; x.mhz = cur ? stepMhz(Gpu, cur, 1) : 222; snprintf(b, sizeof b, "The CPU was not the limit (busiest core %.0f%%), so the GPU may be. Set the GPU to %d MHz.", s.cpuMean, x.mhz); x.text = b; x.stageable = true; v.push_back(x); } }
  }
  if (scaleStep > 0) { Suggestion x; x.kind = KindLowerScale; x.scaleStep = scaleStep - 1; x.stageable = true; snprintf(b, sizeof b, "Lower the render scale one step to %s. This needs the VitaGrafix render-scale patch for this game.", scaleName(x.scaleStep)); x.text = b; v.push_back(x); }
  if (s.target == 60 && s.avg < 45.f) { Suggestion x; x.kind = KindCapFps; x.fps = 30; x.stageable = true; x.text = "The average is well under 60. A steady 30 fps cap often feels smoother than dropping between 60 and 40. Needs an FPS patch for this game."; v.push_back(x); }
  else if (s.target == 30 && s.avg < 24.f) { Suggestion x; x.kind = KindCapFps; x.fps = 20; x.stageable = true; x.text = "The average is under 24. A steady 20 fps cap may feel better than uneven frames. Needs an FPS patch for this game."; v.push_back(x); }
  return v;
}

// Puts a suggestion into the staged edit. Nothing is saved until the user applies.
inline void stage(const Suggestion& x, Profile& prof, GameCfg& cfg, int& scaleStep) {
  if (!x.stageable) return;
  if (x.dev >= 0 && x.dev < DevCount && validStep(x.dev, x.mhz)) { prof.manual[x.dev] = true; prof.mhz[x.dev] = x.mhz; }
  if (x.scaleStep >= 0 && x.scaleStep < kScaleN) { scaleStep = x.scaleStep; cfg.ib = true; cfg.ibRes = scaleRes(scaleStep); }
  if (x.fps) cfg.fps = x.fps;
}

}  // namespace perf
}  // namespace zerog
