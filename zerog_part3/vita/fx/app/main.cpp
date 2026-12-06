// ZERO-G FX settings app. Edits the effect settings, sends them live to the kernel mailbox (the in-game plugin picks them up
// within ~50 ms), shows the plugin's status, and saves the settings so the boot plugin can restore them after a restart.
#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <stdio.h>
#include <string.h>
#include "appmodel.h"
#include "zerog/fastscroll.h"
#include "../../common/vitafs.h"
#include "zerog/taicfg.h"
#include "../shared/zgfx_api.h"
#include "../shared/zgfx_store.h"
#ifdef HAVE_VITA2D
#include <vita2d.h>
#endif

using namespace zgfxapp;

int main() {
#ifdef HAVE_VITA2D
  vita2d_init();
  vita2d_set_clear_color(0xFF101010);
  vita2d_pgf* font = vita2d_load_default_pgf();
#endif
  fx::Params p;
  bool saved = zgfx::loadParams(p);
  p.seq++;
  // The kernel plugin is reached through syscalls. If it is not loaded, the first call crashes the app, so look first:
  // (1) a marker file left from a start that never got past that call means it crashed last time, and (2) the plugin must be in the config.
  static const char* kMarker = "ux0:data/zerog_fx/first_call.txt";
  bool bridge = true, canRetry = false; const char* why = nullptr;
  {
    std::string cfg;
    const bool haveCfg = zgfs::readAll("ux0:tai/config.txt", cfg, 65536) || zgfs::readAll("ur0:tai/config.txt", cfg, 65536);
    if (zgfs::exists(kMarker)) { bridge = false; canRetry = true; why = "Last start crashed on the first plugin call. The kernel plugin is probably not loaded. Triangle = try again."; }
    else if (!haveCfg || !zerog::taicfg::kernelPluginListed(zerog::taicfg::parse(cfg), "zgfx_kernel.skprx")) { bridge = false; why = "zgfx_kernel.skprx is not under *KERNEL in tai/config.txt, so the effects cannot work. Add it, reboot, then open this app again."; }
  }
  auto push = [&]() { if (bridge) ZeroGFxSetParams(&p, sizeof p); };
  if (bridge) {   // the marker exists only while the first call is in flight
    zgfs::mkdirs("ux0:data/zerog_fx"); zgfs::writeText(kMarker, "calling ZeroGFxSetParams\n");
    push();
    sceIoRemove(kMarker);
  }
  zerog::FastScroll scr; uint64_t lastT = sceKernelGetProcessTimeWide();
  int sel = 0, top = 0;
  uint32_t prev = 0, held = 0;
  uint64_t nextRepeat = 0;
  char msg[64];
  snprintf(msg, sizeof msg, saved ? "Loaded saved settings" : "No saved settings: defaults");
  uint64_t msgUntil = sceKernelGetProcessTimeWide() + 3000000;
  ZgfxStatusBlob st; memset(&st, 0, sizeof st);
  for (;;) {
    SceCtrlData d; memset(&d, 0, sizeof d);
    sceCtrlPeekBufferPositive(0, &d, 1);
    const uint64_t now = sceKernelGetProcessTimeWide();
    const uint32_t pressed = d.buttons & ~prev;
    prev = d.buttons;
    if (pressed & SCE_CTRL_CIRCLE) break;
    int dir = 0; bool act = false;
    { float dt = float(now - lastT) / 1e6f; if (dt > 0.1f) dt = 0.1f; lastT = now;
      const int m = scr.step(d.buttons & SCE_CTRL_DOWN, d.buttons & SCE_CTRL_UP, pressed & SCE_CTRL_DOWN, pressed & SCE_CTRL_UP, dt);
      if (pressed & (SCE_CTRL_DOWN | SCE_CTRL_UP)) sel = (sel + m % R_COUNT + R_COUNT) % R_COUNT;   // a tap wraps around
      else { sel += m; if (sel < 0) sel = 0; if (sel >= R_COUNT) sel = R_COUNT - 1; } }   // holding stops at the ends
    if (pressed & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT)) { held = d.buttons & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT); nextRepeat = now + 350000; dir = (pressed & SCE_CTRL_RIGHT) ? 1 : -1; act = true; }
    else if ((d.buttons & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT)) && held && now >= nextRepeat) { nextRepeat = now + 70000; dir = (d.buttons & SCE_CTRL_RIGHT) ? 1 : -1; act = true; }
    if (pressed & SCE_CTRL_CROSS) {
      if (kRows[sel].kind == Action) {
        if (zgfx::saveParams(p)) snprintf(msg, sizeof msg, "Saved"); else snprintf(msg, sizeof msg, "Could not save (ux0:data/zerog_fx)");
        msgUntil = now + 2500000;
      } else { adjust(p, sel, 0); push(); }
    }
    if ((pressed & SCE_CTRL_TRIANGLE) && canRetry) {   // retry: clear the marker, and the next start tries the call again
      sceIoRemove(kMarker); snprintf(msg, sizeof msg, "Close the app and open it again"); msgUntil = now + 4000000; why = nullptr; canRetry = false; }
    if (pressed & SCE_CTRL_START) { if (zgfx::saveParams(p)) snprintf(msg, sizeof msg, "Saved"); else snprintf(msg, sizeof msg, "Could not save"); msgUntil = now + 2500000; }
    if (pressed & SCE_CTRL_SELECT) { bool en = p.enabled; p = fx::defaults(); p.enabled = en; push(); snprintf(msg, sizeof msg, "Reset to defaults"); msgUntil = now + 2000000; }
    if (act && kRows[sel].kind != Action && adjust(p, sel, dir, (d.buttons & SCE_CTRL_RTRIGGER) != 0)) push();
    static uint64_t lastStatus = 0;
    if (bridge && now - lastStatus > 250000) { lastStatus = now; ZgfxStatusBlob t; if (ZeroGFxGetStatus(&t, sizeof t) == (int)sizeof t && t.magic == ZGFX_STATUS_MAGIC) st = t; }
    if (sel < top) top = sel;
    if (sel >= top + 15) top = sel - 14;
#ifdef HAVE_VITA2D
    vita2d_start_drawing(); vita2d_clear_screen();
    vita2d_pgf_draw_text(font, 20, 28, 0xFFFFFFFF, 1.2f, "ZERO-G FX");
    vita2d_pgf_draw_text(font, 780, 28, p.enabled ? 0xFF60E060 : 0xFF808080, 1.0f, p.enabled ? "ON" : "OFF");
    for (int i = 0; i < 15 && top + i < R_COUNT; ++i) {
      const int id = top + i, y = 62 + i * 29;
      if (id == sel) vita2d_draw_rectangle(10, float(y - 21), 940, 27, 0xFF403020);
      char v[48]; valueText(p, id, v, sizeof v);
      vita2d_pgf_draw_text(font, 24, y, id == sel ? 0xFFFFFFFF : 0xFFC0C0C0, 1.0f, kRows[id].name);
      if (kRows[id].kind == Action) vita2d_pgf_draw_text(font, 600, y, 0xFF80C0FF, 1.0f, "cross = save");
      else vita2d_pgf_draw_text(font, 600, y, id == sel ? 0xFFFFE080 : 0xFFB0B0B0, 1.0f, v);
    }
    char s[160];
    snprintf(s, sizeof s, st.magic ? "plugin: %u port(s)  load %.0f%% (worst %.0f%%)  predicted %.0f%%  gain red %.1f dB  peak %.1f dBFS  shed %u  late %u"
                                  : "plugin: no status yet (start a game)", st.activePorts, st.loadEma * 100.0, st.loadWorst * 100.0, st.predictedPct, st.reductionDb, st.peakDb, st.shedLevel, st.late);
    vita2d_pgf_draw_text(font, 20, 508, 0xFFA0D0A0, 0.8f, s);
    vita2d_pgf_draw_text(font, 20, 530, 0xFF808080, 0.8f, "up/down row  left/right change (R = fine)  cross toggle  start save  select reset  circle exit");
    if (why) { vita2d_draw_rectangle(10, 440, 940, 30, 0xFF202080); vita2d_pgf_draw_text(font, 20, 462, 0xFFFFFFFF, 0.85f, why); }
    if (now < msgUntil) vita2d_pgf_draw_text(font, 20, 490, 0xFF80FFFF, 1.0f, msg);
    vita2d_end_drawing(); vita2d_swap_buffers();
#else
    sceKernelDelayThread(16000); (void)msg; (void)msgUntil;
#endif
  }
#ifdef HAVE_VITA2D
  vita2d_fini(); vita2d_free_pgf(font);
#endif
  sceKernelExitProcess(0);
  return 0;
}
