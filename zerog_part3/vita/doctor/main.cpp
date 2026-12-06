// ZERO-G BOOT DOCTOR: checks the taiHEN plugin list for entries that slow down boot and app launch, or that cannot work,
// and fixes the safe ones on request. Rules are in include/zerog/taicfg.h (PC-tested).
//
// Safety: it edits only the config taiHEN really uses (ux0:tai/config.txt if present, else ur0:tai/config.txt); never edits
// *KERNEL lines or henkaku lines; never deletes a line (a fix comments it out with "# zerog-doctor: "); never deletes a plugin
// file (moving to ur0: copies it and leaves the original). Every change first saves a backup in ur0:data/zerog_doctor/backup/,
// and "Undo last change" restores it. If the Vita does not start after a change: hold L while powering on (taiHEN then skips
// plugins), open Boot Doctor and undo.
//
// Controls: up/down choose, Cross open / hold Cross 1.5 s to apply, Circle back, hold Circle 1 s quit.
#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <vector>
#include <vita2d.h>
#include "../common/cfgedit.h"
#include "../common/vitafs.h"
#include "zerog/palette.h"
#include "zerog/taicfg.h"
#include "zerog/fastscroll.h"

namespace pal = zerog::pal;
namespace tc = zerog::taicfg;

static const char* kUx0Cfg = "ux0:tai/config.txt";
static const char* kUr0Cfg = "ur0:tai/config.txt";
static const char* kBackupDir = "ur0:data/zerog_doctor/backup";

static std::string gPath, gBytes, gSummary, gWarn;
static tc::Config gCfg;
static std::vector<tc::Finding> gFind;

static bool pathExists(const std::string& p) { return zgfs::exists(p.c_str()); }

static void load() {
  gPath.clear(); gBytes.clear(); gFind.clear(); gSummary.clear(); gWarn.clear();
  const bool ux = zgfs::exists(kUx0Cfg), ur = zgfs::exists(kUr0Cfg); const int live = tc::liveConfig(ux, ur);
  if (live == 0) { gWarn = "No taiHEN config found in ux0:tai/ or ur0:tai/. Nothing to check."; return; }
  gPath = live == 1 ? kUx0Cfg : kUr0Cfg;
  if (ux && ur) gWarn = "Both ux0:tai/config.txt and ur0:tai/config.txt exist. taiHEN uses the ux0 one; the ur0 one is ignored.";
  if (!zgfs::readAll(gPath.c_str(), gBytes, 256 * 1024)) { gWarn = "Could not read " + gPath + "."; gPath.clear(); return; }
  gCfg = tc::parse(gBytes); gFind = tc::analyze(gCfg, pathExists);
  std::vector<std::string> names; const auto n = tc::sectionCounts(gCfg, names);
  gSummary = "Using " + gPath + ":  "; for (size_t i = 0; i < n.size() && i < 8; ++i) gSummary += "*" + names[i] + " " + std::to_string(n[i]) + "   ";
}

// Backup, temporary file and swap live in vita/common/cfgedit.h (shared with ZERO-G PLUGINS).
static std::string writeWithBackup(const std::string& target, const std::string& oldBytes, const std::string& newBytes) { return zgcfg::writeWithBackup(kBackupDir, target, oldBytes, newBytes); }

static std::string applyOne(const tc::Finding& f) {
  tc::Config c = gCfg; std::string np;
  if (!tc::applyFix(c, f, np)) return "This finding cannot be fixed automatically.";
  if (!np.empty()) {   // move to ur0: copy the plugin first, never overwrite a different file
    if (zgfs::exists(np.c_str())) {   // only reuse it when it is byte-for-byte the same plugin
      std::string a, b;
      if (!zgfs::readAll(f.path.c_str(), a, 8u << 20) || !zgfs::readAll(np.c_str(), b, 8u << 20) || a != b)
        return np + " already exists and is not the same file. Nothing was changed.";
    } else {
      zgfs::mkdirs("ur0:tai");
      if (!zgfs::copyFile(f.path.c_str(), np.c_str())) return "Could not copy the plugin to " + np + ". Nothing was changed.";
    }
  }
  const std::string err = writeWithBackup(gPath, gBytes, tc::serialize(c));
  if (!err.empty()) return err;
  load();
  return "Done. Reboot to use it. If the Vita does not start: hold L while powering on, then undo here.";
}

static std::string undoLast() { bool ok = false; const std::string m = zgcfg::undoLast(kBackupDir, kUx0Cfg, kUr0Cfg, &ok); if (ok) load(); return m; }

int main(int, char**) {
  vita2d_init(); vita2d_set_clear_color(pal::graphite); vita2d_pgf* font = vita2d_load_default_pgf(); sceCtrlSetSamplingMode(SCE_CTRL_MODE_DIGITAL);
  load();
  int sel = 0, top = 0; bool detail = false; float hold = 0.f, quitHold = 0.f; bool held = false; std::string msg;
  zerog::FastScroll scr; unsigned prev = 0; uint64_t last = sceKernelGetProcessTimeWide(); bool quit = false;
  while (!quit) {
    const uint64_t now = sceKernelGetProcessTimeWide(); const float dt = std::min(0.1f, float(now - last) / 1e6f); last = now;
    SceCtrlData pad; memset(&pad, 0, sizeof pad); sceCtrlPeekBufferPositive(0, &pad, 1); const unsigned down = pad.buttons & ~prev; prev = pad.buttons;
    const int rowsN = int(gFind.size()) + 1;   // last row = undo
    if (!detail) {
      sel = std::max(0, std::min(rowsN - 1, sel + scr.step(pad.buttons & SCE_CTRL_DOWN, pad.buttons & SCE_CTRL_UP, down & SCE_CTRL_DOWN, down & SCE_CTRL_UP, dt, down & SCE_CTRL_RTRIGGER, down & SCE_CTRL_LTRIGGER)));
      if (sel < top) top = sel;
      if (sel >= top + 8) top = sel - 7;
      if (down & SCE_CTRL_CROSS) {
        if (sel == rowsN - 1) { msg = undoLast(); sel = std::min(sel, int(gFind.size())); }
        else { detail = true; held = true; hold = 0.f; }   // held: the press that opened this screen must be released before a hold can apply
      }
      if (pad.buttons & SCE_CTRL_CIRCLE) { quitHold += dt; if (quitHold >= 1.f) quit = true; } else quitHold = 0.f;
    } else {
      const tc::Finding& f = gFind[size_t(sel)];
      if (!(pad.buttons & SCE_CTRL_CROSS)) { held = false; hold = 0.f; }
      else if (f.fixable && !held) { hold += dt; if (hold >= 1.5f) { held = true; msg = applyOne(f); detail = false; sel = std::min(sel, int(gFind.size())); } }
      if (down & SCE_CTRL_CIRCLE) detail = false;
    }

    vita2d_start_drawing(); vita2d_clear_screen();
    vita2d_pgf_draw_text(font, 60, 70, pal::rubellite, 1.25f, "Boot Doctor");
    vita2d_pgf_draw_text(font, 60, 96, pal::dim, 0.7f, gSummary.c_str());
    if (!gWarn.empty()) vita2d_pgf_draw_text(font, 60, 120, pal::orange, 0.75f, gWarn.c_str());
    if (!detail) {
      if (gFind.empty() && !gPath.empty()) vita2d_pgf_draw_text(font, 80, 170, pal::emerald, 0.95f, "Nothing found. Your plugin list looks clean.");
      for (int i = top; i < rowsN && i < top + 8; ++i) {
        const int y = 170 + (i - top) * 42; const bool s = i == sel; if (s) vita2d_draw_rectangle(60, y - 26, 840, 38, pal::panel);
        if (i == rowsN - 1) { vita2d_pgf_draw_text(font, 80, y, s ? pal::text : pal::dim, 0.95f, "Undo last change"); continue; }
        const tc::Finding& f = gFind[size_t(i)];
        vita2d_pgf_draw_text(font, 80, y - 6, s ? pal::text : pal::dim, 0.8f, tc::kindText(f.kind));
        std::string sub = f.path.empty() ? "" : ("*" + f.section + "   " + f.path); sub += f.fixable ? "   [can fix]" : "   [info]";
        vita2d_pgf_draw_text(font, 100, y + 10, f.fixable ? pal::citrine : pal::silverDark, 0.7f, sub.c_str());
      }
    } else {
      const tc::Finding& f = gFind[size_t(sel)]; tc::Config c = gCfg; std::string np; const bool ok = tc::applyFix(c, f, np);
      vita2d_pgf_draw_text(font, 80, 170, pal::text, 0.9f, tc::kindText(f.kind));
      if (f.line >= 0) { vita2d_pgf_draw_text(font, 80, 220, pal::dim, 0.8f, ("Line " + std::to_string(f.line + 1) + " now:").c_str());
        vita2d_pgf_draw_text(font, 100, 250, pal::text, 0.85f, gCfg.lines[size_t(f.line)].text.c_str()); }
      if (ok) { vita2d_pgf_draw_text(font, 80, 300, pal::dim, 0.8f, "After the fix:"); vita2d_pgf_draw_text(font, 100, 330, pal::emerald, 0.85f, c.lines[size_t(f.line)].text.c_str());
        if (!np.empty()) vita2d_pgf_draw_text(font, 100, 360, pal::dim, 0.75f, ("The file is copied to " + np + "; the original stays where it is.").c_str());
        vita2d_pgf_draw_text(font, 80, 420, pal::citrine, 0.8f, "Hold Cross 1.5 s to apply. A backup is saved first.");
        if (hold > 0.f) vita2d_draw_rectangle(60, 440, 840.f * std::min(1.f, hold / 1.5f), 8, pal::rubellite); }
      else vita2d_pgf_draw_text(font, 80, 320, pal::dim, 0.8f, "This is information only: Boot Doctor does not change it. Edit it yourself if you want to.");
    }
    if (!msg.empty()) vita2d_pgf_draw_text(font, 60, 512, pal::citrine, 0.75f, msg.c_str());
    vita2d_pgf_draw_text(font, 16, 534, pal::dim, 0.7f, detail ? "hold cross apply   circle back" : "cross open   hold circle quit   recovery: hold L while powering on");
    if (quitHold > 0.f) vita2d_draw_rectangle(0, 538, 960.f * quitHold, 6, pal::rubellite);
    vita2d_end_drawing(); vita2d_swap_buffers();
  }
  vita2d_free_pgf(font); vita2d_fini(); sceKernelExitProcess(0); return 0;
}
