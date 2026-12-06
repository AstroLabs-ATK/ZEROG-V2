// ZERO-G COMBOS PROBE: a throwaway user plugin that answers the questions the real Combos plugin depends on, and writes the
// answers to ux0:data/zerog_combos/probe.txt (one file per process it is loaded into, appended).
//   1. Can this process see the buttons while another app (a game) is in front?  -> "buttons" lines with time stamps.
//   2. May this process launch another app?  -> hold L + R + DOWN for 1 s: logs the result code of sceAppMgrLaunchAppByUri
//      for VitaShell (if it is allowed, VitaShell opens or the Vita asks to close the running game).
//   3. May it read the volume and the brightness limit?  -> result codes of sceAVConfigGetSystemVol / GetDisplayMaxBrightness.
// It changes nothing, and stops logging after 5 minutes. Load it under *main (and optionally *ALL) for ONE boot, then remove it.
// Recovery if anything goes wrong: hold L while powering on (taiHEN skips plugins), then remove the line from config.txt.
#include <psp2/appmgr.h>
#include <psp2/avconfig.h>
#include <psp2/ctrl.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#define ZG_PLUGIN_HEAP_BYTES (4 * 1024)
#include "../common/plugin_rt.h"

// No printf family here (newlib is not started in a -nostartfiles plugin): a tiny line builder instead.
struct Line {
  char b[192]; int n = 0;
  void s(const char* t) { while (*t && n < int(sizeof b) - 2) b[n++] = *t++; }
  void u(unsigned long long v) { char t[24]; int k = 0; do { t[k++] = char('0' + v % 10); v /= 10; } while (v && k < 24); while (k && n < int(sizeof b) - 2) b[n++] = t[--k]; }
  void x(unsigned v) { s("0x"); for (int i = 7; i >= 0; --i) { const unsigned d = (v >> (4 * i)) & 15u; if (n < int(sizeof b) - 2) b[n++] = char(d < 10 ? '0' + d : 'A' + d - 10); } }
  void i(int v) { if (v < 0) { s("-"); u((unsigned long long)(-(long long)v)); } else u((unsigned long long)v); }
};

static char g_id[16];
static int g_shell = 0;   // 1 when no title id could be read: most likely SceShell (the LiveArea process)
static SceUID g_thread = -1;
static volatile int g_run = 0;

static void logLine(Line& l) {
  l.b[l.n++] = '\n';
  SceUID fd = sceIoOpen("ux0:data/zerog_combos/probe.txt", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0666);
  if (fd >= 0) { sceIoWrite(fd, l.b, (SceSize)l.n); sceIoClose(fd); }
}
static void prefix(Line& l, unsigned long long ms) { l.s("["); l.s(g_id); l.s(" t="); l.u(ms); l.s("ms] "); }

static int probeThread(SceSize, void*) {
  const unsigned long long t0 = sceKernelGetProcessTimeWide();
  { Line l; prefix(l, 0); l.s("probe started"); logLine(l); }
  unsigned last = 0; int lines = 0; unsigned long long comboSince = 0; int comboDone = 0;
  while (g_run) {
    const unsigned long long ms = (sceKernelGetProcessTimeWide() - t0) / 1000ull;
    if (ms > 5ull * 60ull * 1000ull) { Line l; prefix(l, ms); l.s("5 minutes over: probe stops"); logLine(l); break; }
    SceCtrlData pad; pad.buttons = 0;
    const int rc = sceCtrlPeekBufferPositive(0, &pad, 1);
    if (pad.buttons != last && lines < 300) { Line l; prefix(l, ms); l.s("buttons="); l.x(pad.buttons); l.s(" rc="); l.i(rc); logLine(l); ++lines; last = pad.buttons; }
    const unsigned want = SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER | SCE_CTRL_DOWN;
    if ((pad.buttons & want) == want) {
      if (!comboSince) comboSince = ms;
      if (!comboDone && ms - comboSince >= 1000) {
        comboDone = 1;
        if (g_shell) {   // SceAVConfig is only certain to be loaded in SceShell; in a game a missing weak import could crash
          int vol = -1, maxb = -1;
          const int rv = sceAVConfigGetSystemVol(&vol), rb = sceAVConfigGetDisplayMaxBrightness(&maxb);
          Line l; prefix(l, ms); l.s("combo: getSystemVol rc="); l.x(unsigned(rv)); l.s(" vol="); l.i(vol); l.s(" getMaxBrightness rc="); l.x(unsigned(rb)); l.s(" max="); l.i(maxb); logLine(l);
        } else { Line l; prefix(l, ms); l.s("combo: volume/brightness not tried inside a game"); logLine(l); }
        const int rl = sceAppMgrLaunchAppByUri(0xFFFFF, "psgm:play?titleid=VITASHELL");
        { Line l; prefix(l, ms); l.s("combo: launch VitaShell rc="); l.x(unsigned(rl)); logLine(l); }
      }
    } else { comboSince = 0; comboDone = 0; }
    sceKernelDelayThread(100 * 1000);
  }
  return 0;
}

extern "C" int module_start(SceSize, const void*) {
  for (unsigned k = 0; k < sizeof g_id; ++k) g_id[k] = 0;
  if (sceAppMgrAppParamGetString(0, 12, g_id, sizeof g_id) < 0 || !g_id[0]) { g_id[0] = 'S'; g_id[1] = 'h'; g_id[2] = 'e'; g_id[3] = 'l'; g_id[4] = 'l'; g_id[5] = '?'; g_id[6] = 0; g_shell = 1; }
  sceIoMkdir("ux0:data/zerog_combos", 0777);
  g_run = 1;
  g_thread = sceKernelCreateThread("zgprobe", probeThread, 0xA0, 0x2000, 0, 0, nullptr);   // low priority, small stack
  if (g_thread >= 0) sceKernelStartThread(g_thread, 0, nullptr);
  return SCE_KERNEL_START_SUCCESS;
}
extern "C" int module_stop(SceSize, const void*) {
  g_run = 0;
  if (g_thread >= 0) { sceKernelWaitThreadEnd(g_thread, nullptr, nullptr); sceKernelDeleteThread(g_thread); }
  return SCE_KERNEL_STOP_SUCCESS;
}
