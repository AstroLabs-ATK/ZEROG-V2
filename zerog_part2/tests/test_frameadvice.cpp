// Tests for include/zerog/frameadvice.h
#include <string>
#include "harness.h"
#include "zerog/frameadvice.h"
using namespace zerog::perf;

static std::string row(const char* id, int secs, int avg, int low1, int worst, const char* disp, const char* render, int mhz, int cpu, float t) { char b[160]; snprintf(b, sizeof b, "v2,%s,%d,%d,%d,%d,%s,%s,%d,%d,%.1f\n", id, secs, avg, low1, worst, disp, render, mhz, cpu, t); return b; }
static std::string many(const char* id, int n, int avg, int low1, int worst, const char* render, int cpu, float t) { std::string s; for (int i = 0; i < n; ++i) s += row(id, 5 * (i + 1), avg, low1, worst, "960x544", render, 333, cpu, t); return s; }
static bool has(const std::vector<Suggestion>& v, Kind k) { for (auto& x : v) if (x.kind == k) return true; return false; }

void run_frameadvice() {
  { auto r = parseFrameRows("# comment\nold,1,2\n" + row("PCSE00120", 5, 58, 52, 20, "960x544", "960x544", 333, 40, 38.f) + "v2,bad\nv2,PCSE00120,5,58,52,20,960x544,960x544,333,40,nan\nv2,pcse00120,5,58,52,20,960x544,960x544,333,40,30.0\nv2,PCSE00120,5,999,52,20,960x544,960x544,333,40,30.0\n");
    TRUE_("FA1", "frameadvice", "only well-formed v2 rows are read; old, damaged, NaN, lower-case ids and impossible values are skipped", r.size() == 1 && r[0].title == "PCSE00120" && r[0].avg == 58 && r[0].render.w == 960 && r[0].cpu == 40); }
  { std::string s; for (int i = 0; i < 50; ++i) s += row("PCSE00120", i, 30, 30, 10, "960x544", "960x544", 333, 50, 35.f); TRUE_("FA2", "frameadvice", "the row cap keeps the newest rows", parseFrameRows(s, 20).size() == 20 && parseFrameRows(s, 20).back().secs == 49); }
  { GameCfg cfg; auto rows = parseFrameRows(many("PCSE00120", 3, 60, 58, 17, "960x544", 40, 36.f)); Summary sm = summarize(rows, "PCSE00120", cfg); auto a = advise(sm, Profile(), cfg, 2);
    TRUE_("FA3", "frameadvice", "under 30 s of data the advice is to collect more, and nothing is staged", a.size() == 1 && a[0].kind == KindNeedData && !a[0].stageable && sm.rows == 3); }
  { GameCfg cfg; auto rows = parseFrameRows(many("PCSE00120", 30, 60, 58, 18, "960x544", 40, 36.f)); Summary sm = summarize(rows, "PCSE00120", cfg); auto a = advise(sm, Profile(), cfg, 2);
    TRUE_("FA4", "frameadvice", "a smooth 60 fps game is left alone", sm.target == 60 && sm.shareBelow == 0.f && has(a, KindFine) && !has(a, KindRaiseCpu) && !has(a, KindRaiseGpu) && !has(a, KindLowerScale)); }
  { GameCfg cfg; auto rows = parseFrameRows(many("PCSE00120", 30, 40, 28, 60, "960x544", 95, 36.f)); Summary sm = summarize(rows, "PCSE00120", cfg); Profile p; auto a = advise(sm, p, cfg, 2);
    TRUE_("FA5", "frameadvice", "drops with a busy core point at the CPU first (to 444 MHz), also offer a lower scale and a 30 fps cap", has(a, KindRaiseCpu) && !has(a, KindRaiseGpu) && has(a, KindLowerScale) && has(a, KindCapFps));
    for (auto& x : a) if (x.kind == KindRaiseCpu) TRUE_("FA6", "frameadvice", "the CPU suggestion never goes past the official 444 MHz", x.mhz == 444 && x.dev == Cpu); }
  { GameCfg cfg; auto rows = parseFrameRows(many("PCSE00120", 30, 40, 28, 60, "960x544", 55, 36.f)); Summary sm = summarize(rows, "PCSE00120", cfg); Profile p; auto a = advise(sm, p, cfg, 2);
    TRUE_("FA7", "frameadvice", "drops with idle cores point at the GPU (to 222 MHz)", has(a, KindRaiseGpu) && !has(a, KindRaiseCpu)); 
    Profile q; q.manual[Gpu] = true; q.mhz[Gpu] = 166; a = advise(sm, q, cfg, 2); bool ok = false; for (auto& x : a) if (x.kind == KindRaiseGpu && x.mhz == 222) ok = true; TRUE_("FA8", "frameadvice", "an existing GPU clock moves up one step", ok); }
  { GameCfg cfg; auto rows = parseFrameRows(many("PCSE00120", 30, 40, 28, 60, "960x544", 95, 36.f)); Summary sm = summarize(rows, "PCSE00120", cfg); Profile p; p.manual[Cpu] = true; p.mhz[Cpu] = 444; auto a = advise(sm, p, cfg, 2);
    TRUE_("FA9", "frameadvice", "a CPU-bound game already at 444 MHz is told so and offered no more clock", !has(a, KindRaiseCpu) && has(a, KindFine)); }
  { GameCfg cfg; auto rows = parseFrameRows(many("PCSE00120", 30, 40, 28, 60, "960x544", 95, 52.f)); Summary sm = summarize(rows, "PCSE00120", cfg); auto a = advise(sm, Profile(), cfg, 2);
    TRUE_("FA10", "frameadvice", "when the battery is at 50 C or more the advice is to cool down and no clock increase is offered", has(a, KindCool) && !has(a, KindRaiseCpu) && !has(a, KindRaiseGpu)); }
  { GameCfg cfg; cfg.ib = true; cfg.ibRes = {720, 408}; auto rows = parseFrameRows(many("PCSE00120", 30, 60, 58, 18, "960x544", 40, 36.f)); Summary sm = summarize(rows, "PCSE00120", cfg); auto a = advise(sm, Profile(), cfg, 1);
    TRUE_("FA11", "frameadvice", "a requested 720x408 that the game renders at 960x544 is reported as not applied", has(a, KindNotApplied)); }
  { GameCfg cfg; cfg.fps = 30; auto rows = parseFrameRows(many("PCSE00120", 30, 58, 55, 18, "960x544", 40, 36.f)); Summary sm = summarize(rows, "PCSE00120", cfg); auto a = advise(sm, Profile(), cfg, 2);
    TRUE_("FA12", "frameadvice", "a 30 fps cap with a 58 fps average is reported as not applied", has(a, KindNotApplied) && sm.target == 30); }
  { GameCfg cfg; cfg.ib = true; cfg.ibRes = {960, 544}; auto rows = parseFrameRows(many("PCSE00120", 30, 60, 60, 16, "960x544", 40, 36.f)); Summary sm = summarize(rows, "PCSE00120", cfg); auto a = advise(sm, Profile(), cfg, 2); bool up = false; for (auto& x : a) if (x.kind == KindTryHigher && x.scaleStep == 3) up = true;
    TRUE_("FA13", "frameadvice", "a perfectly steady game with a known scale may be offered one step up, labelled as a test", up); }
  { Profile p; GameCfg cfg; int step = 2; Suggestion x; x.kind = KindRaiseGpu; x.dev = Gpu; x.mhz = 222; x.stageable = true; stage(x, p, cfg, step); Suggestion y; y.kind = KindLowerScale; y.scaleStep = 1; y.stageable = true; stage(y, p, cfg, step);
    Suggestion z; z.kind = KindCapFps; z.fps = 30; z.stageable = true; stage(z, p, cfg, step); Suggestion n; n.kind = KindFine; n.dev = Cpu; n.mhz = 444; stage(n, p, cfg, step);
    TRUE_("FA14", "frameadvice", "staging changes only the edit: GPU 222, scale step 1 (720x408), 30 fps; a non-stageable suggestion changes nothing", p.manual[Gpu] && p.mhz[Gpu] == 222 && step == 1 && cfg.ib && cfg.ibRes.w == 720 && cfg.fps == 30 && !p.manual[Cpu]); }
  { Suggestion bad; bad.stageable = true; bad.dev = Gpu; bad.mhz = 777; Profile p; GameCfg cfg; int step = 2; stage(bad, p, cfg, step); bad.dev = 99; bad.scaleStep = 99; stage(bad, p, cfg, step); TRUE_("FA15", "frameadvice", "an invalid clock, device or scale step is ignored", !p.manual[Gpu] && step == 2 && !cfg.ib); }
  { std::vector<FrameRow> none; Summary sm = summarize(none, "PCSE00120", GameCfg()); auto a = advise(sm, Profile(), GameCfg(), -1); TRUE_("FA16", "frameadvice", "no rows at all gives the collect-more advice, not a crash", sm.rows == 0 && a.size() == 1 && a[0].kind == KindNeedData); }
  { std::string s = many("PCSE00120", 20, 60, 58, 18, "960x544", 40, 36.f) + many("PCSF00001", 20, 25, 15, 90, "720x408", 99, 36.f); auto rows = parseFrameRows(s); Summary a = summarize(rows, "PCSE00120", GameCfg()), b = summarize(rows, "PCSF00001", GameCfg());
    TRUE_("FA17", "frameadvice", "games in one log are summarised separately", a.rows == 20 && b.rows == 20 && a.target == 60 && b.target == 30 && a.shareBelow == 0.f && b.shareBelow > 0.5f); }
  { int d = scaleStepOf({720, 408}); int e = scaleStepOf({960, 544}); int f = scaleStepOf({1900, 1000}); TRUE_("FA18", "frameadvice", "a resolution maps to the nearest scale step", d == 1 && e == 2 && f == 5); }
}

#include "zerog/hud.h"
void run_bestwindow() {
  using namespace zerog::hud;
  auto mk = [](int secs, int avg, int low1, int worst, int cpu) { LogRow r; r.secs = secs; r.avg = avg; r.low1 = low1; r.worstMs = worst; r.dispW = 960; r.dispH = 544; r.rw = 720; r.rh = 408; r.mhz = 444; r.cpu = cpu; r.tempC = 38.5f; return r; };
  { char b[160]; const int n = formatLogRow(b, sizeof b, "PCSE00120", mk(120, 58, 41, 33, 90)); auto rows = zerog::perf::parseFrameRows(std::string(b, size_t(n)));
    TRUE_("BW1", "hud", "a row the HUD writes is read back by Perf field for field", rows.size() == 1 && rows[0].title == "PCSE00120" && rows[0].secs == 120 && rows[0].avg == 58 && rows[0].low1 == 41 && rows[0].worstMs == 33 && rows[0].render.w == 720 && rows[0].render.h == 408 && rows[0].mhz == 444 && rows[0].cpu == 90 && std::fabs(rows[0].tempC - 38.5f) < 0.05f); }
  { LogRow r = mk(5, 30, 30, 10, 20); r.tempC = -100.f; char b[160]; const int n = formatLogRow(b, sizeof b, "PCSE00120", r); auto rows = zerog::perf::parseFrameRows(std::string(b, size_t(n))); TRUE_("BW2", "hud", "an unknown temperature is written as -1.0 and still reads back", rows.size() == 1 && rows[0].tempC < 0.f); }
  { char b[20]; const int n = formatLogRow(b, sizeof b, "PCSE00120", mk(5, 30, 30, 10, 20)); TRUE_("BW3", "hud", "a too-small buffer is never overrun", n < 20 && b[n < 20 ? n : 19] == 0); }
  { BestWindow w; w.reset(); bool changed = false; for (int i = 0; i < 11; ++i) changed = changed || w.add(mk(5 * i, 60, 60, 16, 40)); TRUE_("BW4", "hud", "nothing is kept before a full minute (12 rows) exists", !changed && w.count() == 0); }
  { BestWindow w; w.reset(); for (int i = 0; i < 12; ++i) w.add(mk(5 * i, 60, 60, 16, 40)); TRUE_("BW5", "hud", "the first full minute is kept", w.count() == 12 && w.row(0).secs == 0 && w.row(11).secs == 55);
    bool again = false; for (int i = 12; i < 24; ++i) again = again || w.add(mk(5 * i, 60, 60, 16, 40)); TRUE_("BW6", "hud", "an equally smooth later minute does not replace it", !again && w.row(0).secs == 0); }
  { BestWindow w; w.reset(); for (int i = 0; i < 24; ++i) w.add(mk(5 * i, 60, 60, 16, 40)); bool rep = false; for (int i = 24; i < 40; ++i) rep = w.add(mk(5 * i, 60, 28, 90, 95)) || rep;
    TRUE_("BW7", "hud", "a minute of drops and a busy core replaces the smooth one, and only rows from that intense stretch are kept", rep && w.count() == 12 && w.score() > 0.4f && w.row(0).secs >= 5 * 24 + 5 * 0 - 5 * 11); }
  { BestWindow w; w.reset(); int updates = 0; for (int i = 0; i < 400; ++i) if (w.add(mk(5 * i, 60, i % 7 == 0 ? 35 : 58, 20 + (i % 5) * 4, 40 + (i % 9)))) ++updates; TRUE_("BW8", "hud", "over 33 minutes of mixed play the kept window changes only a handful of times", updates >= 1 && updates < 40 && w.count() == 12); }
  { Config c; c.logFrames = 9; sanitize(c); TRUE_("BW9", "hud", "a damaged log mode falls back to off; 1 and 2 are kept", c.logFrames == 0 && (c.logFrames = 2, sanitize(c), c.logFrames == 2) && (c.logFrames = 1, sanitize(c), c.logFrames == 1)); }
}
