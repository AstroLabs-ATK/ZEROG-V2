// ZERO-G STORAGE TIDY: finds leftover installer files, temporary files, empty data folders and data of titles that are not
// installed, and moves the ones you tick into ux0:zerog_trash/<time>/ (with a manifest), so they can be put back.
// Only "Empty trash" deletes, and only after a 1.5 s hold. Large files are listed for you to judge; they are never offered.
// Rules (what is offered, what is protected) are in include/zerog/tidy.h (PC-tested).
//
// Controls (list): up/down choose, Cross tick, hold Square 0.5 s move ticked to trash, Triangle trash screen, hold Circle 1 s quit.
// Controls (trash): Cross restore, hold Square 1.5 s empty that batch for good, Circle back.
#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <set>
#include <string>
#include <vector>
#include <vita2d.h>
#include "../common/vitafs.h"
#include "zerog/fastscroll.h"
#include "zerog/palette.h"
#include "zerog/tidy.h"

namespace pal = zerog::pal;
namespace td = zerog::tidy;

static const char* kTrash = "ux0:zerog_trash";
static vita2d_pgf* gFont = nullptr;

static void progress(const char* what, const std::string& detail) {
  vita2d_start_drawing(); vita2d_clear_screen();
  vita2d_pgf_draw_text(gFont, 60, 70, pal::rubellite, 1.25f, "Storage Tidy");
  vita2d_pgf_draw_text(gFont, 60, 250, pal::text, 1.1f, what);
  vita2d_pgf_draw_text(gFont, 60, 290, pal::dim, 0.8f, detail.c_str());
  vita2d_end_drawing(); vita2d_swap_buffers();
}

static void addIds(const char* dir, std::set<std::string>& ids) {
  std::vector<zgfs::DirEntry> v; if (zgfs::listDir(dir, v)) for (const auto& e : v) if (e.dir) ids.insert(e.name);
}
static void filesIn(const std::string& dir, std::vector<td::Entry>& out) {
  std::vector<zgfs::DirEntry> v; if (!zgfs::listDir(dir.c_str(), v)) return;
  for (const auto& e : v) if (!e.dir) out.push_back({zgfs::join(dir, e.name), e.bytes, false, false});
}
static void largeFiles(const std::string& dir, int depth, std::vector<td::Entry>& out) {
  if (depth <= 0) return;
  std::vector<zgfs::DirEntry> v; if (!zgfs::listDir(dir.c_str(), v)) return;
  for (const auto& e : v) { const std::string p = zgfs::join(dir, e.name);
    if (e.dir) largeFiles(p, depth - 1, out); else if (e.bytes >= td::kLargeBytes) out.push_back({p, e.bytes, false, false}); }
}

struct Row { td::Item item; bool ticked; };
static std::vector<Row> gRows;
static void scan() {
  gRows.clear(); std::set<std::string> ids;
  progress("Looking for installed titles...", "ux0:app, ur0:app, uma0:app, cartridge, PSP games");
  for (const char* d : {"ux0:app", "ur0:app", "uma0:app", "gro0:app", "grw0:app", "ux0:pspemu/PSP/GAME"}) addIds(d, ids);
  std::vector<td::Entry> files; std::vector<zgfs::DirEntry> data;
  if (zgfs::listDir("ux0:data", data)) for (const auto& e : data) if (e.dir) {
    const std::string p = zgfs::join("ux0:data", e.name); progress("Measuring data folders...", p);
    std::vector<zgfs::DirEntry> inner; zgfs::listDir(p.c_str(), inner, 2);
    files.push_back({p, zgfs::treeBytes(p), true, inner.empty()});
  }
  progress("Looking for installers and temporary files...", "ux0:downloads, ux0:download, ux0:, ux0:temp");
  for (const char* d : {"ux0:downloads", "ux0:download", "ux0:", "ux0:temp"}) filesIn(d, files);
  progress("Looking for large files...", "ux0:data");
  largeFiles("ux0:data", 6, files);
  for (const td::Item& it : td::classify(files, ids)) gRows.push_back({it, it.preselect});
}

static std::string moveTicked() {
  const std::string st = zgfs::stamp(), base = std::string(kTrash) + "/" + st, man = base + "/manifest.txt";
  int moved = 0, failed = 0; uint64_t bytes = 0;
  for (Row& r : gRows) {
    if (!r.ticked || !r.item.offered) continue;
    const std::string dst = td::trashPath(st, r.item.path); zgfs::mkdirs(td::parentOf(dst));
    if (sceIoRename(r.item.path.c_str(), dst.c_str()) < 0) { ++failed; continue; }
    if (!zgfs::appendText(man.c_str(), td::manifestLine(r.item.path, dst))) {   // never keep anything in the trash that the list does not name
      sceIoRename(dst.c_str(), r.item.path.c_str()); ++failed; continue; }
    ++moved; bytes += r.item.bytes;
  }
  scan();
  return "Moved " + std::to_string(moved) + " item(s), " + zgfs::humanBytes(bytes) + ", to the trash." + (failed ? " " + std::to_string(failed) + " could not be moved and were left alone." : "");
}

static int filesLeft(const std::string& p, int depth = 12) {   // files in a trash batch other than its manifest
  if (depth <= 0) return 1;
  std::vector<zgfs::DirEntry> v;
  if (!zgfs::listDir(p.c_str(), v)) return 0;
  int n = 0;
  for (const auto& e : v) n += e.dir ? filesLeft(zgfs::join(p, e.name), depth - 1) : (e.name == "manifest.txt" ? 0 : 1);
  return n;
}
static bool removeTree(const std::string& p, int depth = 12) {   // only ever called inside ux0:zerog_trash
  if (depth <= 0 || !td::under(p, kTrash) || p.size() <= strlen(kTrash) + 1) return false;
  std::vector<zgfs::DirEntry> v; if (!zgfs::listDir(p.c_str(), v)) return sceIoRemove(p.c_str()) >= 0;
  bool ok = true; for (const auto& e : v) { const std::string c = zgfs::join(p, e.name); ok = (e.dir ? removeTree(c, depth - 1) : sceIoRemove(c.c_str()) >= 0) && ok; }
  return sceIoRmdir(p.c_str()) >= 0 && ok;
}

struct Batch { std::string stamp; uint64_t bytes; int items; };
static std::vector<Batch> gBatches;
static void scanTrash() {
  gBatches.clear(); std::vector<zgfs::DirEntry> v; if (!zgfs::listDir(kTrash, v)) return;
  for (const auto& e : v) if (e.dir) { const std::string b = std::string(kTrash) + "/" + e.name; std::string m; zgfs::readAll((b + "/manifest.txt").c_str(), m, 1 << 20);
    gBatches.push_back({e.name, zgfs::treeBytes(b), int(std::count(m.begin(), m.end(), '\n'))}); }
  std::sort(gBatches.begin(), gBatches.end(), [](const Batch& a, const Batch& b) { return a.stamp > b.stamp; });
}
static std::string restore(const Batch& b) {
  const std::string base = std::string(kTrash) + "/" + b.stamp; std::string m; if (!zgfs::readAll((base + "/manifest.txt").c_str(), m, 1 << 20)) return "No manifest: restore by hand with VitaShell.";
  int ok = 0, bad = 0; size_t i = 0;
  while (i < m.size()) { size_t j = m.find('\n', i); if (j == std::string::npos) j = m.size(); std::string src, dst;
    const std::string ln = m.substr(i, j - i);
    if (td::parseManifestLine(ln, src, dst)) {
      if (zgfs::exists(src.c_str())) ++bad;   // something new is there now: do not overwrite it
      else { zgfs::mkdirs(td::parentOf(src)); if (sceIoRename(dst.c_str(), src.c_str()) >= 0) ++ok; else ++bad; } }
    else if (!ln.empty()) ++bad;
    i = j + 1; }
  if (bad == 0 && filesLeft(base) == 0) removeTree(base);   // only when nothing but empty folders and the manifest is left
  scanTrash();
  return "Put back " + std::to_string(ok) + " item(s)." + (bad ? " " + std::to_string(bad) + " could not be put back (the place is taken or the move failed); they stay in the trash." : "");
}

int main(int, char**) {
  vita2d_init(); vita2d_set_clear_color(pal::graphite); gFont = vita2d_load_default_pgf(); sceCtrlSetSamplingMode(SCE_CTRL_MODE_DIGITAL);
  scan();
  int screen = 0, sel = 0, top = 0; float hold = 0.f, quitHold = 0.f; bool held = false; std::string msg = "Ticked items go to the trash, not away. Untick anything you are unsure about.";
  zerog::FastScroll scr; unsigned prev = 0; uint64_t last = sceKernelGetProcessTimeWide(); bool quit = false;
  while (!quit) {
    const uint64_t now = sceKernelGetProcessTimeWide(); const float dt = std::min(0.1f, float(now - last) / 1e6f); last = now;
    SceCtrlData pad; memset(&pad, 0, sizeof pad); sceCtrlPeekBufferPositive(0, &pad, 1); const unsigned down = pad.buttons & ~prev; prev = pad.buttons;
    const int n = screen == 0 ? int(gRows.size()) : int(gBatches.size());
    sel = std::max(0, std::min(std::max(0, n - 1), sel + scr.step(pad.buttons & SCE_CTRL_DOWN, pad.buttons & SCE_CTRL_UP, down & SCE_CTRL_DOWN, down & SCE_CTRL_UP, dt, down & SCE_CTRL_RTRIGGER, down & SCE_CTRL_LTRIGGER)));
    if (sel < top) top = sel;
    if (sel >= top + 9) top = sel - 8;
    if (!(pad.buttons & SCE_CTRL_SQUARE)) { hold = 0.f; held = false; }
    if (screen == 0) {
      if ((down & SCE_CTRL_CROSS) && sel < n && gRows[size_t(sel)].item.offered) gRows[size_t(sel)].ticked = !gRows[size_t(sel)].ticked;
      if (pad.buttons & SCE_CTRL_SQUARE) { hold += dt; if (hold >= 0.5f && !held) { held = true; msg = moveTicked(); sel = top = 0; } }
      if (down & SCE_CTRL_TRIANGLE) { scanTrash(); screen = 1; sel = top = 0; }
      if (pad.buttons & SCE_CTRL_CIRCLE) { quitHold += dt; if (quitHold >= 1.f) quit = true; } else quitHold = 0.f;
    } else {
      if ((down & SCE_CTRL_CROSS) && sel < n) { msg = restore(gBatches[size_t(sel)]); scan(); sel = top = 0; }
      if ((pad.buttons & SCE_CTRL_SQUARE) && sel < n) { hold += dt;
        if (hold >= 1.5f && !held) { held = true; const Batch b = gBatches[size_t(sel)];
          msg = removeTree(std::string(kTrash) + "/" + b.stamp) ? "Emptied " + zgfs::humanBytes(b.bytes) + " for good." : "Some files could not be deleted."; scanTrash(); sel = top = 0; } }
      if (down & SCE_CTRL_CIRCLE) { screen = 0; sel = top = 0; }
    }

    vita2d_start_drawing(); vita2d_clear_screen();
    vita2d_pgf_draw_text(gFont, 60, 70, pal::rubellite, 1.25f, screen == 0 ? "Storage Tidy" : "Storage Tidy: trash");
    char b[200];
    if (screen == 0) {
      uint64_t tick = 0; for (const Row& r : gRows) if (r.ticked) tick += r.item.bytes;
      snprintf(b, sizeof b, "%d found, %s ticked", int(gRows.size()), zgfs::humanBytes(tick).c_str()); vita2d_pgf_draw_text(gFont, 60, 96, pal::dim, 0.75f, b);
      if (gRows.empty()) vita2d_pgf_draw_text(gFont, 80, 170, pal::emerald, 0.95f, "Nothing to tidy.");
      for (int i = top; i < n && i < top + 9; ++i) { const Row& r = gRows[size_t(i)]; const int y = 150 + (i - top) * 38; const bool s = i == sel;
        if (s) vita2d_draw_rectangle(60, y - 24, 840, 34, pal::panel);
        vita2d_pgf_draw_text(gFont, 70, y, r.item.offered ? (r.ticked ? pal::emerald : pal::dim) : pal::silverDark, 0.9f, r.item.offered ? (r.ticked ? "[x]" : "[ ]") : " - ");
        vita2d_pgf_draw_text(gFont, 120, y, s ? pal::text : pal::dim, 0.8f, r.item.path.c_str());
        const std::string sz = zgfs::humanBytes(r.item.bytes); vita2d_pgf_draw_text(gFont, 900 - vita2d_pgf_text_width(gFont, 0.8f, sz.c_str()), y, pal::dim, 0.8f, sz.c_str()); }
      if (sel < n) vita2d_pgf_draw_text(gFont, 60, 492, pal::dim, 0.72f, td::whatText(gRows[size_t(sel)].item.what));
    } else {
      if (gBatches.empty()) vita2d_pgf_draw_text(gFont, 80, 170, pal::dim, 0.95f, "The trash is empty.");
      for (int i = top; i < n && i < top + 9; ++i) { const Batch& t = gBatches[size_t(i)]; const int y = 150 + (i - top) * 38; const bool s = i == sel;
        if (s) vita2d_draw_rectangle(60, y - 24, 840, 34, pal::panel);
        snprintf(b, sizeof b, "%s   %d item(s)   %s", t.stamp.c_str(), t.items, zgfs::humanBytes(t.bytes).c_str()); vita2d_pgf_draw_text(gFont, 80, y, s ? pal::text : pal::dim, 0.85f, b); }
      if (hold > 0.f) vita2d_draw_rectangle(60, 470, 840.f * std::min(1.f, hold / 1.5f), 8, pal::ruby);
    }
    vita2d_pgf_draw_text(gFont, 60, 515, pal::citrine, 0.72f, msg.c_str());
    vita2d_pgf_draw_text(gFont, 16, 534, pal::dim, 0.7f, screen == 0 ? "cross tick   hold square move to trash   triangle trash   hold circle quit" : "cross put back   hold square empty for good   circle back");
    if (quitHold > 0.f) vita2d_draw_rectangle(0, 538, 960.f * quitHold, 6, pal::rubellite);
    vita2d_end_drawing(); vita2d_swap_buffers();
  }
  vita2d_free_pgf(gFont); vita2d_fini(); sceKernelExitProcess(0); return 0;
}
