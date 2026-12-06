// ZERO-G PERF: per-game clock and graphics profiles for the PS Vita, with a test before anything is applied.
//
// What it does NOT do: it does not change clocks itself. Clocks are applied by PSVshell (Electry) from a profile file named after the game's title id;
// resolution and FPS cap by VitaGrafix (Electry) from ux0:data/VitaGrafix/config.txt. Both are read when a game STARTS, so a change here takes effect
// the next time the game is launched. Both plugins must be installed. Nothing here is a live control, and there is no CPU-percent limit anywhere in this stack.
//
// Test: the app benchmarks itself (single-thread integer loop) at the clocks it currently runs at, saves a trial profile for ITS OWN title id, relaunches
// itself so PSVshell applies it, and benchmarks again. The change is only believed if the second score really is higher. If the device hangs or the app
// crashes during the second run, the next start sees an unfinished trial, removes the trial profile and reports it.
//
// Menu: up/down = row, left/right = change, Cross = toggle/activate, Triangle = next preset, Square = test, Start = apply, Circle = back (hold 1 s to quit).
#include <psp2/appmgr.h>
#include <psp2/ctrl.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/power.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <vector>
#include <vita2d.h>
#include "zerog/fastscroll.h"
#include "zerog/palette.h"
#include "zerog/frameadvice.h"
#include "zerog/perfprofile.h"
#include "zerog/sfo.h"
#include "zerog/xmb.h"

namespace pal = zerog::pal;
namespace pf = zerog::perf;

static const char* kRoot = "ux0:data/zerog_perf";
static const char* kTrialPath = "ux0:data/zerog_perf/trial.txt";
static const char* kOutDir = "ux0:data/zerog_perf/out";
static const char* kProfiles = "ur0:data/PSVshell/profiles/";
static const char* kVgConfig = "ux0:data/VitaGrafix/config.txt";
static const char* kVgConfigBak = "ux0:data/VitaGrafix/config.txt.zerog-backup";
static const char* kVgList = "ux0:data/VitaGrafix/patchlist.txt";
static const char* kVgPatchDir = "ux0:data/VitaGrafix/patch/";
static const char* kSelf = "ZEROPERF1";   // this app's own title id (see CMakeLists)

static bool readAll(const char* path, std::string& out, size_t maxBytes) {
  SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0); if (fd < 0) return false;
  out.clear(); char buf[4096]; int n;
  while ((n = sceIoRead(fd, buf, sizeof buf)) > 0) { out.append(buf, size_t(n)); if (out.size() > maxBytes) { sceIoClose(fd); return false; } }
  sceIoClose(fd); return n >= 0;
}
static bool writeAll(const char* path, const void* d, size_t n) {
  SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777); if (fd < 0) return false;
  const int w = sceIoWrite(fd, d, n); sceIoClose(fd); return w == int(n);
}
static bool writeText(const char* path, const std::string& s) { return writeAll(path, s.data(), s.size()); }
static std::string profilePath(const char* id) { return std::string(kProfiles) + id; }

// ---- state ---------------------------------------------------------------------------------------------------------------------------
struct Title { std::string id, name, clocks; bool gfx = false; };
static std::vector<Title> gTitles;
static pf::Template gTpl;           // learned from a profile PSVshell saved; nothing is written without it
static std::string gTplNote;        // why there is no template, if so
static std::string gVgList;         // official patch list, if installed
static bool gHavePsvshell = false, gHaveVg = false;

static std::string clocksText(const pf::Profile& p) {
  bool any = false; for (int d = 0; d < pf::DevCount; ++d) any = any || p.manual[d]; if (!any) return "stock";
  char b[48]; snprintf(b, sizeof b, "%d/%d/%d/%d", p.manual[0] ? p.mhz[0] : 0, p.manual[1] ? p.mhz[1] : 0, p.manual[2] ? p.mhz[2] : 0, p.manual[3] ? p.mhz[3] : 0); return b;
}
static bool loadProfile(const char* id, pf::Profile& p) {
  std::string s; p = pf::Profile(); if (!readAll(profilePath(id).c_str(), s, 64)) return false;
  pf::Template t; return pf::decode(reinterpret_cast<const uint8_t*>(s.data()), s.size(), p, t);
}
static void learnTemplate() {
  gTpl = pf::Template(); gTplNote.clear(); SceUID d = sceIoDopen(kProfiles);
  if (d < 0) { gTplNote = "PSVshell profile folder not found. Install PSVshell and open it once (SELECT+UP)."; return; }
  gHavePsvshell = true; std::vector<std::string> names; SceIoDirent e; memset(&e, 0, sizeof e);
  while (sceIoDread(d, &e) > 0) { if (!SCE_S_ISDIR(e.d_stat.st_mode)) names.push_back(e.d_name); memset(&e, 0, sizeof e); }
  sceIoDclose(d);
  std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) { return a == "global" ? b != "global" : false; });
  int tried = 0;
  for (const std::string& n : names) { if (n == kSelf) continue; ++tried; std::string s; if (!readAll(profilePath(n.c_str()).c_str(), s, 64)) continue;
    pf::Profile p; pf::Template t; if (pf::decode(reinterpret_cast<const uint8_t*>(s.data()), s.size(), p, t)) { gTpl = t; return; } }
  gTplNote = tried ? "PSVshell profiles here are in a format this app does not know (PSVshellPlus?). Nothing will be written." : "Save one profile in PSVshell first (SELECT+UP, X on 'save profile'). The app copies its file layout.";
}
static void refreshTitle(Title& t) {
  pf::Profile p; t.clocks = loadProfile(t.id.c_str(), p) ? clocksText(p) : "stock";
  std::string cfg; t.gfx = readAll(kVgConfig, cfg, 1 << 20) && (pf::readConfig(cfg, t.id.c_str()).ib || pf::readConfig(cfg, t.id.c_str()).fb || pf::readConfig(cfg, t.id.c_str()).fps);
}
static void scanTitles() {
  gTitles.clear(); SceUID d = sceIoDopen("ux0:app"); if (d < 0) return; SceIoDirent e; memset(&e, 0, sizeof e);
  while (sceIoDread(d, &e) > 0 && gTitles.size() < 600) {
    if (SCE_S_ISDIR(e.d_stat.st_mode) && strlen(e.d_name) == 9 && strncmp(e.d_name, "NPXS", 4) != 0 && strcmp(e.d_name, kSelf) != 0) {
      Title t; t.id = e.d_name; t.name = t.id; std::string s; const std::string sfo = std::string("ux0:app/") + t.id + "/sce_sys/param.sfo";
      char title[96]; if (readAll(sfo.c_str(), s, 16384) && zerog::sfo::getString(reinterpret_cast<const uint8_t*>(s.data()), s.size(), "TITLE", title, sizeof title)) t.name = title;
      refreshTitle(t); gTitles.push_back(t); }
    memset(&e, 0, sizeof e);
  }
  sceIoDclose(d);
  std::sort(gTitles.begin(), gTitles.end(), [](const Title& a, const Title& b) { return a.name < b.name; });
}

// ---- benchmark -----------------------------------------------------------------------------------------------------------------------
// Iterations per millisecond of a dependent integer chain. It tracks the CPU clock, not memory or GPU. Returns 0 if stopped for heat.
static double benchmark(int ms, bool& hot) {
  hot = false; volatile uint32_t sink = 0; uint32_t x = 2463534242u; uint64_t iters = 0; const uint64_t t0 = sceKernelGetProcessTimeWide(); uint64_t lastTemp = t0, now = t0;
  do { for (int k = 0; k < 20000; ++k) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; x = x * 1664525u + 1013904223u; } iters += 20000; now = sceKernelGetProcessTimeWide();
    if (now - lastTemp > 250000) { lastTemp = now; if (pf::tempStop(scePowerGetBatteryTemp())) { hot = true; return 0.0; } }
  } while (now - t0 < uint64_t(ms) * 1000u);
  sink = x; (void)sink; return double(iters) / (double(now - t0) / 1000.0);
}

// ---- app -----------------------------------------------------------------------------------------------------------------------------
struct Detail { pf::Profile prof; pf::GameCfg cfg; int scale = -1; int features = 0; int preset = 0; };   // scale -1 = off, else ladder step
static bool sameProfile(const pf::Profile& a, const pf::Profile& b) { for (int d = 0; d < pf::DevCount; ++d) if (a.manual[d] != b.manual[d] || (a.manual[d] && a.mhz[d] != b.mhz[d])) return false; return true; }

static void openDetail(const Title& t, Detail& d) {
  d = Detail(); loadProfile(t.id.c_str(), d.prof); std::string cfg; if (readAll(kVgConfig, cfg, 1 << 20)) d.cfg = pf::readConfig(cfg, t.id.c_str());
  if (d.cfg.ib) { d.scale = 2; for (int i = 0; i < pf::kScaleN; ++i) if (pf::scaleRes(i).w == d.cfg.ibRes.w && pf::scaleRes(i).h == d.cfg.ibRes.h) d.scale = i; }
  std::string list; if (readAll((std::string(kVgPatchDir) + t.id + ".txt").c_str(), list, 1 << 20)) d.features = 15; else d.features = pf::patchFeatures(gVgList, t.id.c_str());   // a per-game patch file: features unknown, shown as available
}

int main(int, char**) {
  sceIoMkdir("ux0:data", 0777); sceIoMkdir(kRoot, 0777); sceIoMkdir(kOutDir, 0777);
  vita2d_init(); vita2d_set_clear_color(pal::graphite); vita2d_pgf* font = vita2d_load_default_pgf(); sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
  auto frameText = [&](const char* a, const char* b) { vita2d_start_drawing(); vita2d_clear_screen(); vita2d_pgf_draw_text(font, 60, 250, pal::text, 1.1f, a); if (b) vita2d_pgf_draw_text(font, 60, 290, pal::dim, 0.9f, b); vita2d_end_drawing(); vita2d_swap_buffers(); };

  learnTemplate(); { std::string l; gHaveVg = readAll(kVgList, l, 8u << 20); if (gHaveVg) gVgList.swap(l); else { SceUID d = sceIoDopen("ux0:data/VitaGrafix"); gHaveVg = d >= 0; if (d >= 0) sceIoDclose(d); } }
  std::string note; pf::Trial trial; { std::string s; if (readAll(kTrialPath, s, 512)) pf::parse(s, trial); }
  std::string resultLine;
  if (trial.phase == pf::Trial::Running) {   // started but never finished
    sceIoRemove(profilePath(kSelf).c_str()); trial.phase = pf::Trial::Failed; writeText(kTrialPath, pf::serialize(trial));
    note = "The last test did not finish. Clocks are back to stock. Do not apply that combination.";
  } else if (trial.phase == pf::Trial::Armed) {   // we were relaunched by a test: measure now
    trial.phase = pf::Trial::Running; writeText(kTrialPath, pf::serialize(trial)); frameText("Testing...", "Do not press the PS button or close the app. About 3 seconds.");
    const int mhz = scePowerGetArmClockFrequency(); bool hot = false; const double sc = benchmark(3000, hot); sceIoRemove(profilePath(kSelf).c_str());
    trial.trialMhz = mhz; trial.score = sc;
    if (hot) { trial.phase = pf::Trial::Failed; note = "Test stopped: the battery got too warm. Let it cool down first."; } else trial.phase = pf::Trial::Done;
    writeText(kTrialPath, pf::serialize(trial));
  }
  if (trial.phase == pf::Trial::Done) { const pf::Verdict v = pf::judge(trial.base, trial.score, trial.baseMhz, trial.trialMhz); char b[160];
    snprintf(b, sizeof b, "Last test: %s  (%d MHz %.0f -> %d MHz %.0f)", pf::verdictText(v), trial.baseMhz, trial.base, trial.trialMhz, trial.score); resultLine = b; }
  scanTitles();

  zerog::xmb::Menu list, rows; list.setColumns({int(gTitles.size())}); rows.setColumns({11});
  std::vector<pf::Suggestion> adv; pf::Summary advSum; std::string advNote; int advSel = 0;
  int screen = 0; Detail det; std::string msg = note; float msgT = note.empty() ? 0.f : 12.f, t = 0.f, quitHold = 0.f, applyHold = 0.f; bool applyDone = false; float holdTimer[2] = {0, 0};
  unsigned prev = 0; bool quit = false; uint64_t last = sceKernelGetProcessTimeWide();
  auto verdictOk = [&](const Detail& d) { if (trial.phase != pf::Trial::Done || !sameProfile(trial.asked, d.prof)) return false; const pf::Verdict v = pf::judge(trial.base, trial.score, trial.baseMhz, trial.trialMhz); return v == pf::VerdictAsExpected || v == pf::VerdictPartial; };
  auto say = [&](const std::string& s) { msg = s; msgT = 8.f; };

  while (!quit) {
    const uint64_t now = sceKernelGetProcessTimeWide(); float dt = float(now - last) / 1e6f; last = now; if (dt > 0.1f) dt = 0.1f; t += dt; if (msgT > 0.f) msgT -= dt;
    SceCtrlData pad; memset(&pad, 0, sizeof pad); sceCtrlPeekBufferPositive(0, &pad, 1); const unsigned down = pad.buttons & ~prev; prev = pad.buttons;
    auto rep = [&](unsigned mask, int idx) { if (!(pad.buttons & mask)) { holdTimer[idx] = 0; return false; } if (down & mask) { holdTimer[idx] = -0.35f; return true; } holdTimer[idx] += dt; if (holdTimer[idx] >= 0.08f) { holdTimer[idx] = 0; return true; } return false; };
    int dx = 0, dy = 0; if (rep(SCE_CTRL_RIGHT, 0)) dx = 1; if (rep(SCE_CTRL_LEFT, 0)) dx = -1; if (rep(SCE_CTRL_DOWN, 1)) dy = 1; if (rep(SCE_CTRL_UP, 1)) dy = -1;
    // Up/down accelerate like RetroArch; L/R jump a page of 10 rows (shared rule: include/zerog/fastscroll.h)
    static zerog::FastScroll scr;
    const int dySteps = scr.step(pad.buttons & SCE_CTRL_DOWN, pad.buttons & SCE_CTRL_UP, down & SCE_CTRL_DOWN, down & SCE_CTRL_UP, dt, down & SCE_CTRL_RTRIGGER, down & SCE_CTRL_LTRIGGER);

    if (screen == 0) {
      list.step(dt, 0, 0); { const int sg = dySteps < 0 ? -1 : 1; for (int k = 0; k < (dySteps < 0 ? -dySteps : dySteps); ++k) list.step(0.f, 0, sg); } const int r = list.row();
      if ((down & SCE_CTRL_CROSS) && r >= 0 && r < int(gTitles.size())) { openDetail(gTitles[size_t(r)], det); rows.select(0, 0); screen = 1; }
      if (pad.buttons & SCE_CTRL_CIRCLE) { quitHold += dt; if (quitHold >= 1.f) quit = true; } else quitHold = 0.f;
    } else if (screen == 2) {
      if (dySteps) advSel = std::max(0, std::min(int(adv.size()) - 1, advSel + (dySteps > 0 ? 1 : -1)));
      if ((down & SCE_CTRL_CROSS) && advSel >= 0 && advSel < int(adv.size())) {
        if (adv[size_t(advSel)].stageable) { pf::stage(adv[size_t(advSel)], det.prof, det.cfg, det.scale); det.preset = -1; screen = 1; say("Staged in the editor. Nothing is saved until you hold Apply."); }
        else say("That line is information only; there is nothing to stage."); }
      if (down & SCE_CTRL_CIRCLE) screen = 1;
    } else {
      const Title& ti = gTitles[size_t(list.row())]; rows.step(dt, 0, dy); const int r = rows.row(); bool changed = false;
      if (down & SCE_CTRL_TRIANGLE) { det.preset = (det.preset + 1) % pf::PresetCount; det.prof = pf::preset(det.preset); changed = true; }
      if (r == 0 && dx) { det.preset = (det.preset + (dx > 0 ? 1 : pf::PresetCount - 1)) % pf::PresetCount; det.prof = pf::preset(det.preset); changed = true; }
      if (r >= 1 && r <= 4) { const int dev = r - 1;
        if (down & SCE_CTRL_CROSS) { det.prof.manual[dev] = !det.prof.manual[dev]; if (det.prof.manual[dev] && !pf::validStep(dev, det.prof.mhz[dev])) det.prof.mhz[dev] = pf::kDefaultMhz[dev]; changed = true; }
        if (dx) { if (!det.prof.manual[dev]) { det.prof.manual[dev] = true; det.prof.mhz[dev] = pf::kDefaultMhz[dev]; } det.prof.mhz[dev] = pf::stepMhz(dev, det.prof.mhz[dev], dx); changed = true; } }
      if (r == 5 && dx) { det.scale += dx; if (det.scale < -1) det.scale = -1; if (det.scale >= pf::kScaleN) det.scale = pf::kScaleN - 1; det.cfg.ib = det.scale >= 0; if (det.cfg.ib) det.cfg.ibRes = pf::scaleRes(det.scale); }
      if (r == 6 && dx) { static const int fp[4] = {0, 20, 30, 60}; int i = 0; for (int k = 0; k < 4; ++k) if (fp[k] == det.cfg.fps) i = k; i = std::max(0, std::min(3, i + dx)); det.cfg.fps = fp[i]; }
      if (changed && r >= 1 && r <= 4) det.preset = -1;   // hand-edited clocks are no longer a preset
      const bool wantTest = (r == 7 && (down & SCE_CTRL_CROSS)) || (down & SCE_CTRL_SQUARE);
      const bool wantApply = (r == 8 && (pad.buttons & SCE_CTRL_CROSS)) || (pad.buttons & SCE_CTRL_START);
      const bool wantReset = r == 9 && (down & SCE_CTRL_CROSS);
      if (r == 10 && (down & SCE_CTRL_CROSS)) {   // advice from the HUD frame log
        std::string log; adv.clear(); advSel = 0; advNote.clear();
        const std::string sessPath = "ux0:data/zerog_hud/sessions/" + ti.id + ".csv";   // the HUD's "best minute" file for this game, tried first
        if (!readAll(sessPath.c_str(), log, 1u << 20) && !readAll("ux0:data/zerog_hud/frames.csv", log, 4u << 20)) advNote = "No frame log yet. In the HUD app set \"Frame log for Perf\" to best minute, play the game for a few minutes, then come back.";
        else { const auto rowsV = pf::parseFrameRows(log); advSum = pf::summarize(rowsV, ti.id.c_str(), det.cfg); adv = pf::advise(advSum, det.prof, det.cfg, det.scale >= 0 ? det.scale : (det.cfg.ib ? pf::scaleStepOf(det.cfg.ibRes) : 2));
          if (advSum.rows == 0) advNote = "The log has no rows for this game (HUD logging is on only while a game with the HUD plugin runs)."; }
        screen = 2; }
      if (wantTest) {
        if (gTpl.layout == pf::LayoutNone) say(gTplNote.empty() ? "No profile layout known yet." : gTplNote);
        else if (!pf::validStep(pf::Cpu, det.prof.mhz[pf::Cpu]) && det.prof.manual[pf::Cpu]) say("CPU clock is not a valid step.");
        else { frameText("Measuring the baseline...", "About 3 seconds."); bool hot = false; const double b = benchmark(3000, hot);
          if (hot) say("Battery too warm to test. Let it cool down."); else { trial = pf::Trial(); trial.base = b; trial.baseMhz = scePowerGetArmClockFrequency(); trial.asked = det.prof; trial.phase = pf::Trial::Armed;
            uint8_t buf[64]; const size_t n = pf::encode(det.prof, gTpl, buf, sizeof buf);
            if (n == 0 || !writeAll(profilePath(kSelf).c_str(), buf, n)) { trial.phase = pf::Trial::Idle; say("Could not write the trial profile (needs an unsafe-mode install, and ur0 access)."); }
            else { writeText(kTrialPath, pf::serialize(trial)); frameText("Restarting for the test...", "The app reopens by itself."); char* const av[] = {nullptr}; const int rc = sceAppMgrLoadExec("app0:eboot.bin", av, nullptr);
              if (rc < 0) { sceIoRemove(profilePath(kSelf).c_str()); trial.phase = pf::Trial::Idle; writeText(kTrialPath, pf::serialize(trial)); say("Could not restart the app for the test."); } } } }
      }
      {   // apply: a short hold, or 1.5 s when the CPU goes past the official limit
        const bool risky = pf::beyondOfficial(det.prof), holding = wantApply; const float need = risky ? 1.5f : 0.3f;
        if (!holding) { applyHold = 0.f; applyDone = false; }
        else if (!applyDone) { applyHold += dt;
          if (applyHold >= need) { applyDone = true;
            if (gTpl.layout == pf::LayoutNone) say(gTplNote.empty() ? "No profile layout known yet." : gTplNote);
            else if (risky && !verdictOk(det)) say("Above 444 MHz needs a passed test for these exact clocks. Press Square.");
            else { bool any = false; for (int d = 0; d < pf::DevCount; ++d) any = any || det.prof.manual[d]; bool ok = true; std::string how;
              if (!any) { sceIoRemove(profilePath(ti.id.c_str()).c_str()); how = "Clocks: stock. "; }
              else { uint8_t buf[64]; const size_t n = pf::encode(det.prof, gTpl, buf, sizeof buf);
                if (n && writeAll(profilePath(ti.id.c_str()).c_str(), buf, n)) how = "Clocks saved. ";
                else { ok = false; if (n) writeAll((std::string(kOutDir) + "/" + ti.id).c_str(), buf, n); how = "Could not write ur0: copy ux0:data/zerog_perf/out/" + ti.id + " to ur0:data/PSVshell/profiles/ with VitaShell. "; } }
              std::string cur, merged; readAll(kVgConfig, cur, 1 << 20);
              if (!gHaveVg && (det.cfg.ib || det.cfg.fps)) how += "VitaGrafix not found: graphics saved but inactive. ";
              if (pf::mergeConfig(cur, ti.id.c_str(), det.cfg, merged)) { std::string bak; if (!cur.empty() && !readAll(kVgConfigBak, bak, 1 << 20)) writeText(kVgConfigBak, cur);   // one backup of the user's original
                if (merged == cur || writeText(kVgConfig, merged)) how += "Graphics saved. "; else { ok = false; how += "Could not write the VitaGrafix config. "; } }
              else { ok = false; how += "Graphics values invalid. "; }
              refreshTitle(gTitles[size_t(list.row())]); say(how + (ok ? "Takes effect next time the game starts." : "")); } } }
      }
      if (wantReset) { sceIoRemove(profilePath(ti.id.c_str()).c_str()); std::string cur, merged; readAll(kVgConfig, cur, 1 << 20); pf::GameCfg none; if (pf::mergeConfig(cur, ti.id.c_str(), none, merged) && merged != cur) writeText(kVgConfig, merged);
        refreshTitle(gTitles[size_t(list.row())]); openDetail(ti, det); say("Reset: this game is back to stock clocks and no graphics override."); }
      if (down & SCE_CTRL_CIRCLE) screen = 0;
    }

    vita2d_start_drawing(); vita2d_clear_screen();
    vita2d_pgf_draw_text(font, 60, 70, pal::rubellite, 1.25f, screen == 0 ? "Performance" : (screen == 2 ? "Frame data" : gTitles[size_t(list.row())].name.c_str()));
    if (screen == 0) {
      if (gTitles.empty()) vita2d_pgf_draw_text(font, 80, 220, pal::dim, 1.0f, "No installed games found in ux0:app.");
      for (size_t i = 0; i < gTitles.size(); ++i) { const float y = 200.f + (float(i) - list.rowPos()) * 36.f; if (y < 110.f || y > 520.f) continue; const bool sel = int(i) == list.row();
        if (sel) { vita2d_draw_rectangle(60, y - 24, 840, 32, pal::panel); }
        vita2d_pgf_draw_text(font, 80, int(y), sel ? pal::text : pal::dim, 1.0f, gTitles[i].name.c_str());
        const std::string right = gTitles[i].clocks + (gTitles[i].gfx ? "  GFX" : ""); vita2d_pgf_draw_text(font, 900 - vita2d_pgf_text_width(font, 0.9f, right.c_str()), int(y), sel ? pal::citrine : pal::dim, 0.9f, right.c_str()); }
      vita2d_pgf_draw_text(font, 60, 96, gTplNote.empty() ? pal::dim : pal::orange, 0.7f, gTplNote.empty() ? (gHavePsvshell ? "PSVshell found, profile layout learned. Clocks CPU/GPU/BUS/XBAR in MHz; 0 = game default." : "") : gTplNote.c_str());
    } else if (screen == 2) {
      char b[200]; if (advSum.rows) { snprintf(b, sizeof b, "%d s logged   avg %.0f fps   1%% low %.0f   worst frame %d ms   render %dx%d   CPU %d MHz   busiest core %.0f%%", advSum.seconds, advSum.avg, advSum.low1Mean, advSum.worstMs, advSum.render.w, advSum.render.h, advSum.mhz, advSum.cpuMean); vita2d_pgf_draw_text(font, 60, 100, pal::dim, 0.65f, b); }
      if (!advNote.empty()) vita2d_pgf_draw_text(font, 60, 200, pal::citrine, 0.85f, advNote.c_str());
      for (size_t i = 0; i < adv.size(); ++i) { const float y = 150.f + float(i) * 78.f; const bool sel = int(i) == advSel; if (sel) vita2d_draw_rectangle(52, y - 28, 856, 70, pal::panel);
        const std::string& tx = adv[i].text; const size_t cut = tx.size() > 74 ? tx.rfind(' ', 74) : std::string::npos; const std::string a = cut == std::string::npos ? tx : tx.substr(0, cut), c2 = cut == std::string::npos ? std::string() : tx.substr(cut + 1);
        const uint32_t col = adv[i].stageable ? (sel ? pal::text : pal::silver) : pal::dim; vita2d_pgf_draw_text(font, 64, int(y), col, 0.8f, a.c_str()); if (!c2.empty()) vita2d_pgf_draw_text(font, 64, int(y) + 26, col, 0.8f, c2.size() > 90 ? (c2.substr(0, 88) + "..").c_str() : c2.c_str());
        if (adv[i].stageable) vita2d_pgf_draw_text(font, 800, int(y), pal::citrine, 0.7f, "stage"); }
    } else {
      const Title& ti = gTitles[size_t(list.row())]; char b[96]; const pf::Res ib = det.scale >= 0 ? pf::scaleRes(det.scale) : pf::Res();
      vita2d_pgf_draw_text(font, 60, 96, pal::dim, 0.7f, (ti.id + (pf::beyondOfficial(det.prof) ? "   CPU above 444 MHz is past Sony's limit and needs a passed test." : "")).c_str());
      for (int i = 0; i < 11; ++i) { const float y = 200.f + (float(i) - rows.rowPos()) * 36.f; if (y < 110.f || y > 520.f) continue; const bool sel = i == rows.row(); if (sel) vita2d_draw_rectangle(60, y - 24, 840, 32, pal::panel);
        uint32_t col = sel ? pal::text : pal::dim;
        if (i == 0) snprintf(b, sizeof b, "Preset: %s", pf::presetName(det.preset));
        else if (i <= 4) { const int d = i - 1; if (det.prof.manual[d]) snprintf(b, sizeof b, "%s: %d MHz", pf::devName(d), det.prof.mhz[d]); else snprintf(b, sizeof b, "%s: game default", pf::devName(d)); }
        else if (i == 5) { if (det.scale < 0) snprintf(b, sizeof b, "Render scale: off"); else snprintf(b, sizeof b, "Render scale: %s  (%dx%d)%s", pf::scaleName(det.scale), ib.w, ib.h, (det.features & 2) ? "" : "  no patch for this game"); }
        else if (i == 6) { if (det.cfg.fps) snprintf(b, sizeof b, "FPS cap: %d%s", det.cfg.fps, (det.features & 4) ? "" : "  no patch for this game"); else snprintf(b, sizeof b, "FPS cap: game default"); }
        else if (i == 7) snprintf(b, sizeof b, "Test these clocks (restarts this app)");
        else if (i == 8) { snprintf(b, sizeof b, "Apply (hold)"); if (applyHold > 0.f) vita2d_draw_rectangle(60, y - 24, 840.f * std::min(1.f, applyHold / (pf::beyondOfficial(det.prof) ? 1.5f : 0.3f)), 32, pal::withAlpha(pal::rubellite, 0.4f)); }
        else if (i == 9) snprintf(b, sizeof b, "Reset this game to stock");
        else snprintf(b, sizeof b, "Frame data advice (from the HUD log)");
        vita2d_pgf_draw_text(font, 80, int(y), col, 1.0f, b); }
      if (!resultLine.empty()) vita2d_pgf_draw_text(font, 60, 500, verdictOk(det) ? pal::emerald : pal::dim, 0.75f, resultLine.c_str());
    }
    if (msgT > 0.f) vita2d_pgf_draw_text(font, 60, 520, pal::citrine, 0.8f, msg.c_str());
    vita2d_pgf_draw_text(font, 16, 534, pal::dim, 0.7f, screen == 0 ? "cross open   hold circle quit" : screen == 2 ? "up/down choose   cross stage into the editor   circle back" : "left/right change   cross toggle   triangle preset   square test   start apply   circle back");
    if (quitHold > 0.f) vita2d_draw_rectangle(0, 538, 960.f * quitHold, 6, pal::rubellite);
    vita2d_end_drawing(); vita2d_swap_buffers();
  }
  vita2d_free_pgf(font); vita2d_fini(); sceKernelExitProcess(0); return 0;
}
