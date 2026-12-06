// ZERO-G COMBOS PROBE app: shows how to run the probe plugin once, and shows what it logged. It changes no settings.
// Controls: up/down scroll the log, Triangle reload, Square clear the log (hold 1 s), hold Circle 1 s quit.
#include <psp2/ctrl.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <vector>
#include <vita2d.h>
#include "../../common/vitafs.h"
#include "zerog/fastscroll.h"
#include "zerog/palette.h"

namespace pal = zerog::pal;
static const char* kLog = "ux0:data/zerog_combos/probe.txt";

static const char* kHelp[] = {
    "1. Copy zgprobe.suprx to ur0:tai/.",
    "2. In ur0:tai/config.txt (or ux0:tai/config.txt if you use that one) add the line",
    "   ur0:tai/zgprobe.suprx   under *main, and optionally also under *ALL.",
    "3. Reboot. Open a game. Press a few buttons, then hold L + R + DOWN for 1 second",
    "   in the game AND on the LiveArea. (VitaShell may open: that is one of the tests.)",
    "4. Come back here and send the log, or the file ux0:data/zerog_combos/probe.txt.",
    "5. Remove the line again and reboot. The probe stops logging after 5 minutes anyway.",
    "If the Vita does not start: hold L while powering on, then remove the line.",
};

static std::vector<std::string> readLines() {
  std::vector<std::string> v; std::string s; if (!zgfs::readAll(kLog, s, 512 * 1024)) return v;
  size_t i = 0; while (i < s.size()) { size_t j = s.find('\n', i); if (j == std::string::npos) j = s.size(); v.push_back(s.substr(i, j - i)); i = j + 1; }
  return v;
}

int main(int, char**) {
  vita2d_init(); vita2d_set_clear_color(pal::graphite); vita2d_pgf* font = vita2d_load_default_pgf(); sceCtrlSetSamplingMode(SCE_CTRL_MODE_DIGITAL);
  std::vector<std::string> lines = readLines(); int top = std::max(0, int(lines.size()) - 10);
  zerog::FastScroll scr; unsigned prev = 0; float quitHold = 0.f, clearHold = 0.f; bool cleared = false; uint64_t last = sceKernelGetProcessTimeWide(); bool quit = false;
  while (!quit) {
    const uint64_t now = sceKernelGetProcessTimeWide(); const float dt = std::min(0.1f, float(now - last) / 1e6f); last = now;
    SceCtrlData pad; memset(&pad, 0, sizeof pad); sceCtrlPeekBufferPositive(0, &pad, 1); const unsigned down = pad.buttons & ~prev; prev = pad.buttons;
    top = std::max(0, std::min(std::max(0, int(lines.size()) - 1), top + scr.step(pad.buttons & SCE_CTRL_DOWN, pad.buttons & SCE_CTRL_UP, down & SCE_CTRL_DOWN, down & SCE_CTRL_UP, dt, down & SCE_CTRL_RTRIGGER, down & SCE_CTRL_LTRIGGER)));
    if (down & SCE_CTRL_TRIANGLE) { lines = readLines(); top = std::max(0, int(lines.size()) - 10); }
    if (pad.buttons & SCE_CTRL_SQUARE) { clearHold += dt; if (clearHold >= 1.f && !cleared) { cleared = true; sceIoRemove(kLog); lines.clear(); top = 0; } } else { clearHold = 0.f; cleared = false; }
    if (pad.buttons & SCE_CTRL_CIRCLE) { quitHold += dt; if (quitHold >= 1.f) quit = true; } else quitHold = 0.f;

    vita2d_start_drawing(); vita2d_clear_screen();
    vita2d_pgf_draw_text(font, 60, 60, pal::rubellite, 1.2f, "Combos probe");
    for (int i = 0; i < 8; ++i) vita2d_pgf_draw_text(font, 60, 92 + i * 22, i == 7 ? pal::orange : pal::dim, 0.72f, kHelp[i]);
    vita2d_draw_rectangle(60, 272, 840, 2, pal::panel);
    if (lines.empty()) vita2d_pgf_draw_text(font, 60, 310, pal::dim, 0.85f, "No log yet. The plugin writes it after the next boot.");
    for (int i = 0; i < 10 && top + i < int(lines.size()); ++i) vita2d_pgf_draw_text(font, 60, 300 + i * 22, pal::text, 0.7f, lines[size_t(top + i)].c_str());
    vita2d_pgf_draw_text(font, 16, 534, pal::dim, 0.7f, "up/down scroll   triangle reload   hold square clear log   hold circle quit");
    if (quitHold > 0.f) vita2d_draw_rectangle(0, 538, 960.f * quitHold, 6, pal::rubellite);
    vita2d_end_drawing(); vita2d_swap_buffers();
  }
  vita2d_free_pgf(font); vita2d_fini(); sceKernelExitProcess(0); return 0;
}
