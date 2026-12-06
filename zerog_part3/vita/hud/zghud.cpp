// ZERO-G HUD: a user plugin that draws FPS, CPU load and battery temperature over the game's frame.
// Hooks _sceDisplaySetFrameBuf (SceDisplay, library 0x5ED8F994, function 0xF51523CB). Drawing happens in the game's own process,
// into the buffer being presented, so no kernel code is involved. Only ABGR8888 frames are touched.
// Resolution check (hold L + R + START): shows the size of the frame handed to the display and the sizes of the colour buffers the game
// sets up (hooked at sceGxmColorSurfaceInit, import in the game's main module). It only watches; it changes nothing.
// Honest limits: no GPU reading is shown (there is no GPU-usage counter for user code and the GPU clock stays fixed); the
// temperature is the battery's sensor, not the SoC's. Settings come from ux0:data/zerog_hud/config.bin if the game's process may read it, else defaults.
#include <psp2/display.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <psp2/ctrl.h>
#include <psp2/appmgr.h>
#ifndef SCE_APPMGR_APP_PARAM_TITLE_ID
#define SCE_APPMGR_APP_PARAM_TITLE_ID 12   // VitaSDK headers do not name it; VitaShell passes 12 for the title id
#endif
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/gxm.h>
#include <taihen.h>
#define ZG_PLUGIN_HEAP_BYTES (4 * 1024)
#include "../common/plugin_rt.h"
#include "zerog/hud.h"

using namespace zerog::hud;

template <class R, class... A>
static R taiNext(tai_hook_ref_t ref, A... a) {   // TAI_CONTINUE does not compile in C++ (see zgfx_audio.cpp)
  struct _tai_hook_user *cur = (struct _tai_hook_user *)ref, *next = (struct _tai_hook_user *)cur->next;
  using F = R (*)(A...);
  return next ? ((F)next->func)(a...) : ((F)cur->old)(a...);
}

static constexpr uint32_t NID_LIB = 0x5ED8F994, NID_SETFB = 0xF51523CB;
static constexpr uint32_t NID_GXM_LIB = 0xF76B66BD, NID_GXM_SURF = 0xED0F6E25;
static tai_hook_ref_t r_setfb, r_surf;
static SceUID h_setfb = -1, h_surf = -1;
static ResTracker g_res;
static FrameStats g_stats;
static PixelList g_pixels;
static uint64_t g_lastLog = 0;
static BestWindow g_best; static bool g_bestDirty = false; static int g_flushes = 0; static uint64_t g_lastFlush = 0;
static char g_title[16] = {0}; static bool g_titleTried = false;   // this game's title id, asked for once; rows are only logged when it is known
static bool g_page = false, g_pageLatched = false;
static uint64_t g_pageHeld = 0, g_pageShown = 0, g_toastUntil = 0;
static Config g_cfg;
static FpsMeter g_fps;
static CpuMeter g_cpu;
static Readout g_read;
static uint64_t g_lastSlow = 0, g_lastCfg = 0, g_comboHeld = 0;
static bool g_comboLatched = false;

static void loadConfig() {
  Config c;
  SceUID f = sceIoOpen("ux0:data/zerog_hud/config.bin", SCE_O_RDONLY, 0);
  if (f >= 0) { Config t; if (sceIoRead(f, &t, sizeof t) == (int)sizeof t) c = t; sceIoClose(f); }
  sanitize(c);
  if (c.conceal) {   // the dead-pixel list (written by the ZERO-G TEST app); a missing file simply means no pixels
    static char buf[2048]; int n = 0; SceUID pf = sceIoOpen("ux0:data/zerog_hud/pixels.txt", SCE_O_RDONLY, 0);
    if (pf >= 0) { n = sceIoRead(pf, buf, sizeof buf); sceIoClose(pf); }
    g_pixels = PixelList::parse(buf, n > 0 ? size_t(n) : 0);
  } else g_pixels = PixelList();
  c.enabled = g_cfg.enabled;   // the on/off state belongs to the hotkey, not the file, once running
  g_cfg = c;
}

static void slowPoll(uint64_t now) {
  SceKernelSystemInfo si; si.size = sizeof si;
  if (sceKernelGetSystemInfo(&si) == 0) {
    uint64_t idle[4]; for (int i = 0; i < 4; ++i) idle[i] = (uint64_t)si.cpuInfo[i].idleClock;
    g_cpu.sample(now, idle, si.activeCpuMask);
    g_read.cpuAvg = g_cpu.average(); g_read.cpuBusiest = g_cpu.busiest();
  }
  g_stats.update(); g_read.low1 = g_stats.low1Fps(); g_read.worstMs = g_stats.worstMs();
  g_read.armMHz = scePowerGetArmClockFrequency();
  const int t = scePowerGetBatteryTemp();
  g_read.tempC = (t > 0 && t < 20000) ? t / 100.0f : -100.f;   // the SDK reports hundredths of a degree
}

static int hk_surface(SceGxmColorSurface *surf, SceGxmColorFormat fmt, SceGxmColorSurfaceType type, SceGxmColorSurfaceScaleMode scale,
                      SceGxmOutputRegisterSize outReg, unsigned int w, unsigned int h, unsigned int stride, void *data) {
  g_res.target((int)w, (int)h, sceKernelGetProcessTimeWide());
  return taiNext<int, SceGxmColorSurface *, SceGxmColorFormat, SceGxmColorSurfaceType, SceGxmColorSurfaceScaleMode, SceGxmOutputRegisterSize,
                 unsigned int, unsigned int, unsigned int, void *>(r_surf, surf, fmt, type, scale, outReg, w, h, stride, data);
}

static int hk_setfb(const SceDisplayFrameBuf *fb, int sync, const void *opt) {
  const uint64_t now = sceKernelGetProcessTimeWide();
  g_stats.idleReset(now); g_fps.frame(now); g_stats.frame(now);
  if (fb && fb->base) g_res.display((int)fb->width, (int)fb->height, now);
  if (g_toastUntil == 0) g_toastUntil = now + 4000000;   // first frame in this process: confirm for 4 s that the HUD is loaded
  if (now - g_lastSlow > 500000) { g_lastSlow = now; slowPoll(now); }
  if (now - g_lastCfg > 10000000) { g_lastCfg = now; loadConfig(); }
  // Hotkey: hold L + R + SELECT for one second to show or hide the HUD.
  SceCtrlData pad; if (sceCtrlPeekBufferPositive(0, &pad, 1) > 0) {
    const unsigned want = SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER | SCE_CTRL_SELECT;
    if ((pad.buttons & want) == want) { if (!g_comboHeld) g_comboHeld = now; if (!g_comboLatched && now - g_comboHeld > 1000000) { g_cfg.enabled ^= 1; g_comboLatched = true; } }
    else { g_comboHeld = 0; g_comboLatched = false; }
    // Resolution page: hold L + R + START for one second to open or close it (it closes by itself after 30 s).
    const unsigned wantRes = SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER | SCE_CTRL_START;
    if ((pad.buttons & wantRes) == wantRes) { if (!g_pageHeld) g_pageHeld = now; if (!g_pageLatched && now - g_pageHeld > 1000000) { g_page = !g_page; g_pageLatched = true; g_pageShown = now; } }
    else { g_pageHeld = 0; g_pageLatched = false; }
  }
  if (fb && fb->base && fb->size >= sizeof(SceDisplayFrameBuf) && fb->pixelformat == SCE_DISPLAY_PIXELFORMAT_A8B8G8R8 &&
      fb->width >= 64 && fb->height >= 64 && fb->pitch >= fb->width && g_cfg.enabled) {
    g_read.fps = g_fps.fps(now);
    g_read.dispW = (int)fb->width; g_read.dispH = (int)fb->height;
    Surface s{(uint32_t *)fb->base, (int)fb->width, (int)fb->height, (int)fb->pitch};
    if (g_cfg.conceal) conceal(s, g_pixels, g_cfg.conceal);
    draw(s, g_cfg, g_read, &g_stats);
    if (g_cfg.logFrames && now - g_lastLog > 5000000) {   // best effort: a game's process may not be allowed to write here
      if (g_lastLog != 0 && g_stats.count() >= 10) {
        if (!g_titleTried) { g_titleTried = true; char t[16] = {0}; if (sceAppMgrAppParamGetString(0, SCE_APPMGR_APP_PARAM_TITLE_ID, t, sizeof t) >= 0) { int n = 0; while (n < 9 && t[n]) { g_title[n] = t[n]; ++n; } g_title[n] = 0; if (n != 9) g_title[0] = 0; } }
        if (g_title[0]) {
          LogRow lr; int rw = 0, rh = 0; if (!g_res.main(rw, rh)) { rw = (int)fb->width; rh = (int)fb->height; }
          lr.secs = (int)(now / 1000000ull); lr.avg = roundi(g_stats.avgFps()); lr.low1 = roundi(g_stats.low1Fps()); lr.worstMs = roundi(g_stats.worstMs()); lr.dispW = (int)fb->width; lr.dispH = (int)fb->height;
          lr.rw = rw; lr.rh = rh; lr.mhz = g_read.armMHz; lr.cpu = roundi(g_read.cpuBusiest); lr.tempC = g_read.tempC;
          static char buf[1024];
          if (g_cfg.logFrames == 2) {   // every row, appended
            const int n = formatLogRow(buf, sizeof buf, g_title, lr); SceUID lf = sceIoOpen("ux0:data/zerog_hud/frames.csv", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0666);
            if (lf >= 0) { sceIoWrite(lf, buf, (SceSize)n); sceIoClose(lf); }
          } else {   // keep only the most intense minute of this session, written at most every 30 s and at most 8 times
            if (g_best.add(lr)) g_bestDirty = true;
            if (g_bestDirty && g_flushes < 8 && now - g_lastFlush > 30000000) {
              sceIoMkdir("ux0:data/zerog_hud", 0777); sceIoMkdir("ux0:data/zerog_hud/sessions", 0777);
              char path[64]; char *pp = path; pp = putStr(pp, path + sizeof path, "ux0:data/zerog_hud/sessions/"); pp = putStr(pp, path + sizeof path, g_title); putStr(pp, path + sizeof path, ".csv");
              int len = 0; for (int i = 0; i < g_best.count() && len < 900; ++i) len += formatLogRow(buf + len, (int)sizeof buf - len, g_title, g_best.row(i));
              SceUID lf = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
              if (lf >= 0) { sceIoWrite(lf, buf, (SceSize)len); sceIoClose(lf); g_bestDirty = false; ++g_flushes; g_lastFlush = now; }
            }
          }
        }
      }
      g_lastLog = now;
    }
    if (now < g_toastUntil) drawText(s, 8, s.height - 20, "ZERO-G HUD LOADED  L+R+SELECT HIDE  L+R+START RESOLUTION", 1, kMagenta, true);
  }
  if (g_page && fb && fb->base && fb->size >= sizeof(SceDisplayFrameBuf) && fb->pixelformat == SCE_DISPLAY_PIXELFORMAT_A8B8G8R8 &&
      fb->width >= 64 && fb->height >= 64 && fb->pitch >= fb->width) {
    if (now - g_pageShown > 30000000) g_page = false;
    else { Surface s{(uint32_t *)fb->base, (int)fb->width, (int)fb->height, (int)fb->pitch}; drawResPage(s, g_res, now); }
  }
  return taiNext<int, const SceDisplayFrameBuf *, int, const void *>(r_setfb, fb, sync, opt);
}

extern "C" int module_start(SceSize, const void *) {
  g_cfg = Config(); g_stats = FrameStats(); g_pixels = PixelList(); g_fps = FpsMeter(); g_cpu = CpuMeter(); g_read = Readout();   // static constructors do not run in this plugin: set the state explicitly
  sanitize(g_cfg);
  loadConfig();
  g_res = ResTracker(); g_best = BestWindow(); g_best.reset(); g_bestDirty = false; g_flushes = 0; g_lastFlush = 0;
  h_surf = taiHookFunctionImport(&r_surf, (const char *)TAI_MAIN_MODULE, NID_GXM_LIB, NID_GXM_SURF, (const void *)hk_surface);   // a miss only means no render-target info
  h_setfb = taiHookFunctionExport(&r_setfb, "SceDisplay", NID_LIB, NID_SETFB, (const void *)hk_setfb);
  return SCE_KERNEL_START_SUCCESS;
}
extern "C" int module_stop(SceSize, const void *) {
  if (h_setfb >= 0) taiHookRelease(h_setfb, r_setfb);
  if (h_surf >= 0) taiHookRelease(h_surf, r_surf);
  return SCE_KERNEL_STOP_SUCCESS;
}
