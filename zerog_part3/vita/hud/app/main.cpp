// ZERO-G HUD settings app: edits ux0:data/zerog_hud/config.bin, which the HUD plugin re-reads every ~10 s.
#include <psp2/ctrl.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <stdio.h>
#include <string.h>
#include "hudmodel.h"
#include "zerog/fastscroll.h"
#ifdef HAVE_VITA2D
#include <vita2d.h>
#endif
using namespace zghudapp;
static bool save(const Config& c) {
  sceIoMkdir("ux0:data", 0777); sceIoMkdir("ux0:data/zerog_hud", 0777);
  SceUID f = sceIoOpen("ux0:data/zerog_hud/config.bin", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
  if (f < 0) return false;
  int n = sceIoWrite(f, &c, sizeof c);
  sceIoClose(f);
  return n == (int)sizeof c;
}
int main() {
  Config c; SceUID f = sceIoOpen("ux0:data/zerog_hud/config.bin", SCE_O_RDONLY, 0);
  if (f >= 0) { Config t; if (sceIoRead(f, &t, sizeof t) == (int)sizeof t) c = t; sceIoClose(f); }
  zerog::hud::sanitize(c);
#ifdef HAVE_VITA2D
  vita2d_init(); vita2d_set_clear_color(0xFF101010); vita2d_pgf* font = vita2d_load_default_pgf();
#endif
  zerog::FastScroll scr; uint64_t lastT = sceKernelGetProcessTimeWide();
  int sel = 0; unsigned prev = 0; char msg[48] = ""; uint64_t until = 0;
  for (;;) {
    SceCtrlData d; memset(&d, 0, sizeof d); sceCtrlPeekBufferPositive(0, &d, 1);
    const unsigned pr = d.buttons & ~prev; prev = d.buttons; const uint64_t now = sceKernelGetProcessTimeWide();
    if (pr & SCE_CTRL_CIRCLE) break;
    { float dt = float(now - lastT) / 1e6f; if (dt > 0.1f) dt = 0.1f; lastT = now;
      const int m = scr.step(d.buttons & SCE_CTRL_DOWN, d.buttons & SCE_CTRL_UP, pr & SCE_CTRL_DOWN, pr & SCE_CTRL_UP, dt);
      if (pr & (SCE_CTRL_DOWN | SCE_CTRL_UP)) sel = (sel + m + R_COUNT) % R_COUNT;   // a tap wraps around
      else { sel += m; if (sel < 0) sel = 0; if (sel >= R_COUNT) sel = R_COUNT - 1; } }   // holding stops at the ends
    int dir = (pr & SCE_CTRL_RIGHT) ? 1 : ((pr & SCE_CTRL_LEFT) ? -1 : 0);
    if ((pr & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT | SCE_CTRL_CROSS)) && sel != R_SAVE) adjust(c, sel, dir);
    if (((pr & SCE_CTRL_CROSS) && sel == R_SAVE) || (pr & SCE_CTRL_START)) { snprintf(msg, sizeof msg, save(c) ? "Saved (HUD reloads within 10 s)" : "Could not save"); until = now + 3000000; }
#ifdef HAVE_VITA2D
    vita2d_start_drawing(); vita2d_clear_screen();
    vita2d_pgf_draw_text(font, 20, 30, 0xFFFFFFFF, 1.2f, "ZERO-G HUD");
    for (int i = 0; i < R_COUNT; ++i) { const int y = 80 + i * 32; char v[32]; valueText(c, i, v, sizeof v);
      if (i == sel) vita2d_draw_rectangle(10, float(y - 22), 700, 30, 0xFF403020);
      vita2d_pgf_draw_text(font, 24, y, i == sel ? 0xFFFFFFFF : 0xFFC0C0C0, 1.0f, kNames[i]); vita2d_pgf_draw_text(font, 360, y, 0xFFFFE080, 1.0f, v); }
    vita2d_pgf_draw_text(font, 20, 500, 0xFF80FFFF, 0.9f, now < until ? msg : "In a game: hold L+R+SELECT 1 s = show/hide HUD.  L+R+START 1 s = resolution page");
    vita2d_pgf_draw_text(font, 20, 528, 0xFF808080, 0.8f, "up/down row   left/right or cross change   start save   circle exit");
    vita2d_end_drawing(); vita2d_swap_buffers();
#else
    sceKernelDelayThread(16000); (void)msg; (void)until;
#endif
  }
#ifdef HAVE_VITA2D
  vita2d_fini(); vita2d_free_pgf(font);
#endif
  sceKernelExitProcess(0); return 0;
}
