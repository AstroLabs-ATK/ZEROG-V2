// ZERO-G Setup: puts the ZERO-G plugins in ur0:tai/ and adds them to taiHEN's config.txt in the right sections.
// It exists because copying a .suprx "into" config.txt does nothing: the file goes into ur0:tai/, and only its PATH goes into config.txt,
// under *ALL (user plugins) or *KERNEL (kernel plugins). A .suprx under *KERNEL is silently never loaded.
// Input: the folder ux0:data/zerog_pack (copy the 'zerog_pack' folder from the build there with any file transfer; ux0: is always writable).
// Needs "Enable unsafe homebrew" in HENkaku Settings (it writes to ur0:). It backs up config.txt first and never creates one from nothing.
// The logic is in include/zerog/setuplogic.h (PC-tested with an in-memory file system). Only the thin file layer below is Vita code.
// NOT built with the VitaSDK or run on a Vita as of this writing.
#include <psp2/ctrl.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include "zerog/setuplogic.h"
#ifdef HAVE_VITA2D
#include <vita2d.h>
#endif

using namespace zerog;

struct VitaFs : setup::Fs {
  bool exists(const std::string& p) override { SceIoStat st; memset(&st, 0, sizeof st); return sceIoGetstat(p.c_str(), &st) >= 0; }
  bool read(const std::string& p, std::string& out) override {
    SceUID f = sceIoOpen(p.c_str(), SCE_O_RDONLY, 0); if (f < 0) return false;
    out.clear(); char buf[16384]; for (;;) { const int n = sceIoRead(f, buf, sizeof buf); if (n < 0) { sceIoClose(f); return false; } if (n == 0) break; out.append(buf, size_t(n)); }
    sceIoClose(f); return true;
  }
  int write(const std::string& p, const std::string& d) override {
    SceUID f = sceIoOpen(p.c_str(), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777); if (f < 0) return f;
    size_t off = 0; while (off < d.size()) { const int n = sceIoWrite(f, d.data() + off, d.size() - off); if (n <= 0) { sceIoClose(f); return n < 0 ? n : -1; } off += size_t(n); }
    sceIoClose(f); return 0;
  }
  int mkdir(const std::string& p) override { const int rc = sceIoMkdir(p.c_str(), 0777); return (rc < 0 && exists(p)) ? 0 : rc; }
  int rename(const std::string& a, const std::string& b) override { return sceIoRename(a.c_str(), b.c_str()); }
  int remove(const std::string& p) override { return sceIoRemove(p.c_str()); }
};

static std::vector<std::string> gLines;
static void saveLog() {
  sceIoMkdir("ux0:data", 0777); sceIoMkdir("ux0:data/zerog", 0777);
  std::string s; for (const auto& l : gLines) { s += l; s += "\n"; }
  FILE* f = fopen("ux0:data/zerog/setup_log.txt", "w"); if (f) { fwrite(s.data(), 1, s.size(), f); fclose(f); }
}
static void show(const setup::Report& r, const char* title) {
  gLines.clear(); gLines.push_back(std::string("== ") + title + (r.ok ? "  [OK]" : "  [not done]")); for (const auto& l : r.lines) gLines.push_back(l); saveLog();
}

int main() {
  VitaFs fs;
#ifndef HAVE_VITA2D
  show(setup::install(fs), "Install (no screen build: ran automatically)");
  sceKernelDelayThread(500000); sceKernelExitProcess(0); return 0;
#else
  vita2d_init(); vita2d_set_clear_color(0xFF101010); vita2d_pgf* font = vita2d_load_default_pgf();
  static const char* kMenu[] = {"Check (look only)", "Install / repair", "Remove our lines from config.txt", "Undo: restore the original config.txt", "Restart the Vita"};
  int sel = 0, scroll = 0, confirm = -1; uint32_t prev = 0;
  gLines.push_back("Copy the 'zerog_pack' folder to ux0:data/ first, then choose Install / repair.");
  gLines.push_back("Cross = run   Up/Down = menu   L/R = scroll the report   Circle = exit");
  for (;;) {
    SceCtrlData d; memset(&d, 0, sizeof d); sceCtrlPeekBufferPositive(0, &d, 1);
    const uint32_t pressed = d.buttons & ~prev; prev = d.buttons;
    if (pressed & SCE_CTRL_CIRCLE) break;
    if (pressed & SCE_CTRL_DOWN) { sel = (sel + 1) % 5; confirm = -1; }
    if (pressed & SCE_CTRL_UP) { sel = (sel + 4) % 5; confirm = -1; }
    if (pressed & SCE_CTRL_LTRIGGER) { if (scroll > 0) --scroll; }
    if (pressed & SCE_CTRL_RTRIGGER) { if (scroll + 12 < int(gLines.size())) ++scroll; }
    if (pressed & SCE_CTRL_CROSS) {
      scroll = 0;
      if (sel == 0) { show(setup::check(fs), "Check"); confirm = -1; }
      else if (sel == 4) {
        if (confirm == sel) scePowerRequestColdReset(); else { confirm = sel; gLines.assign(1, "Press Cross again to restart the Vita now."); }
      } else if (confirm != sel) { confirm = sel; gLines.assign(1, "Press Cross again to confirm. config.txt is backed up first."); }
      else {
        confirm = -1;
        if (sel == 1) show(setup::install(fs), "Install / repair");
        else if (sel == 2) show(setup::uninstall(fs), "Remove our lines");
        else show(setup::undo(fs), "Undo");
      }
    }
    vita2d_start_drawing(); vita2d_clear_screen();
    vita2d_pgf_draw_text(font, 20, 30, 0xFFFFFFFF, 1.2f, "ZERO-G Setup");
    for (int i = 0; i < 5; ++i) vita2d_pgf_draw_text(font, 30, 80 + i * 32, i == sel ? 0xFF80E0FF : 0xFFB0B0B0, 1.0f, kMenu[i]);
    for (int i = 0; i < 12 && scroll + i < int(gLines.size()); ++i) vita2d_pgf_draw_text(font, 30, 270 + i * 20, 0xFFD8D8D8, 0.7f, gLines[size_t(scroll + i)].c_str());
    vita2d_end_drawing(); vita2d_swap_buffers();
  }
  vita2d_fini(); vita2d_free_pgf(font);
  sceKernelExitProcess(0);
  return 0;
#endif
}
