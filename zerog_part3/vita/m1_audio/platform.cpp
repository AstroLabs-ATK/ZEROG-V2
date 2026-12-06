#include "platform.h"
#include <cstdlib>
#include <cstring>

static volatile uint32_t gSink;
double clockProbeSec() {
  const double t0 = nowSec();
  uint32_t x = 1;
  for (int i = 0; i < 20000000; ++i) x = x * 1664525u + 1013904223u;
  gSink = x;
  return nowSec() - t0;
}

void setFZ(bool on) {
#if defined(__arm__)
  unsigned v; asm volatile("vmrs %0, fpscr" : "=r"(v));
  if (on) v |= (1u << 24); else v &= ~(1u << 24);
  asm volatile("vmsr fpscr, %0" :: "r"(v));
#elif defined(__aarch64__)
  unsigned long v; asm volatile("mrs %0, fpcr" : "=r"(v));
  if (on) v |= (1ul << 24); else v &= ~(1ul << 24);
  asm volatile("msr fpcr, %0" :: "r"(v));
#else
  (void)on;
#endif
}

#ifdef __vita__
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/io/stat.h>
#include <psp2/power.h>
#include <psp2/audioout.h>
#include <psp2/ctrl.h>
#ifdef HAVE_VITA2D
#include <vita2d.h>
#endif
#ifndef SCE_KERNEL_CPU_MASK_USER_0
#define SCE_KERNEL_CPU_MASK_USER_0 0x00010000
#define SCE_KERNEL_CPU_MASK_USER_1 0x00020000
#define SCE_KERNEL_CPU_MASK_USER_2 0x00040000
#endif
double nowSec() { return double(sceKernelGetProcessTimeWide()) * 1e-6; }
const char* dataDir() { return "ux0:data/zerog"; }
void mkdirs() { sceIoMkdir("ux0:data", 0777); sceIoMkdir("ux0:data/zerog", 0777); }
int setClock(int mhz, int busMhz) {
  const int r = scePowerSetArmClockFrequency(mhz);
  const int b = scePowerSetBusClockFrequency(busMhz);
  return r < 0 ? r : b;
}
int getClock() { return scePowerGetArmClockFrequency(); }
int getBus() { return scePowerGetBusClockFrequency(); }
int batteryPct() { return scePowerGetBatteryLifePercent(); }
int batteryTempRaw() { return scePowerGetBatteryTemp(); }
void finish() { sceKernelExitProcess(0); }
void sleepMs(int ms) { sceKernelDelayThread(SceUInt32(ms) * 1000u); }

struct Boot { ThreadFn fn; void* arg; };
static int entry(SceSize, void* argp) {
  Boot b = **static_cast<Boot**>(argp);
  setFZ(true);
  b.fn(b.arg);
  return 0;
}
int threadStart(Thread& t, ThreadFn fn, void* arg, int core, bool highPriority) {
  static Boot boots[4];
  static int nb = 0;
  Boot* bp = &boots[nb++ & 3];
  *bp = Boot{fn, arg};
  const int mask = core == 0 ? SCE_KERNEL_CPU_MASK_USER_0 : (core == 1 ? SCE_KERNEL_CPU_MASK_USER_1 : SCE_KERNEL_CPU_MASK_USER_2);
  const SceUID id = sceKernelCreateThread("zg_thread", entry, highPriority ? 64 : 0x10000100, 0x40000, 0, mask, nullptr);
  if (id < 0) return id;
  const int r = sceKernelStartThread(id, sizeof(Boot*), &bp);
  if (r < 0) { sceKernelDeleteThread(id); return r; }
  t.h = id;
  return 0;
}
void threadJoin(Thread& t) {
  if (t.h < 0) return;
  int st = 0;
  sceKernelWaitThreadEnd(SceUID(t.h), &st, nullptr);
  sceKernelDeleteThread(SceUID(t.h));
  t.h = -1;
}
int audioOpen(int frames) { return sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, frames, 48000, SCE_AUDIO_OUT_MODE_STEREO); }
int audioWrite(int port, const int16_t* buf) { return sceAudioOutOutput(port, buf); }
void audioClose(int port) { sceAudioOutReleasePort(port); }

uint32_t buttons() {
  SceCtrlData d;
  std::memset(&d, 0, sizeof d);
  if (sceCtrlPeekBufferPositive(0, &d, 1) < 0) return 0;
  uint32_t m = 0;
  if (d.buttons & SCE_CTRL_CROSS) m |= BtnCross;
  if (d.buttons & SCE_CTRL_CIRCLE) m |= BtnCircle;
  if (d.buttons & SCE_CTRL_SQUARE) m |= BtnSquare;
  if (d.buttons & SCE_CTRL_TRIANGLE) m |= BtnTriangle;
  if (d.buttons & SCE_CTRL_LTRIGGER) m |= BtnL;
  if (d.buttons & SCE_CTRL_RTRIGGER) m |= BtnR;
  if (d.buttons & SCE_CTRL_START) m |= BtnStart;
  if (d.buttons & SCE_CTRL_SELECT) m |= BtnSelect;
  if (d.buttons & SCE_CTRL_UP) m |= BtnUp;
  if (d.buttons & SCE_CTRL_DOWN) m |= BtnDown;
  if (d.buttons & SCE_CTRL_LEFT) m |= BtnLeft;
  if (d.buttons & SCE_CTRL_RIGHT) m |= BtnRight;
  return m;
}

#ifdef HAVE_VITA2D
static vita2d_pgf* gFont = nullptr;
bool uiInit() {
  if (gFont) return true;   // the Test Suite initialises the screen once and the apps inside it share it
  vita2d_init();
  vita2d_set_clear_color(0xFF101010);
  gFont = vita2d_load_default_pgf();
  return gFont != nullptr;
}
void uiBegin() { vita2d_start_drawing(); vita2d_clear_screen(); }
void uiText(int x, int y, uint32_t c, const char* s) { if (gFont) vita2d_pgf_draw_text(gFont, x, y, c, 1.0f, s); }
void uiBar(int x, int y, int w, int h, float f, uint32_t c) {
  f = f < 0 ? 0 : (f > 1 ? 1 : f);
  vita2d_draw_rectangle(float(x), float(y), float(w), float(h), 0xFF303030);
  vita2d_draw_rectangle(float(x), float(y), float(w) * f, float(h), c);
}
void uiEnd() { vita2d_end_drawing(); vita2d_swap_buffers(); }
void uiShutdown() { if (gFont) vita2d_free_pgf(gFont); vita2d_fini(); gFont = nullptr; }
#else
bool uiInit() { return false; }
void uiBegin() {}
void uiText(int, int, uint32_t, const char*) {}
void uiBar(int, int, int, int, float, uint32_t) {}
void uiEnd() {}
void uiShutdown() {}
#endif
#else  // ---------------------------------------------------------------- PC stand-in
#include <chrono>
#include <thread>
#include <sys/stat.h>
double nowSec() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
const char* dataDir() { return "/tmp/zerog_m1"; }
void mkdirs() { mkdir("/tmp/zerog_m1", 0777); }
static int gMhz = 444, gBus = 222;
int setClock(int mhz, int busMhz) { gMhz = mhz; gBus = busMhz; return mhz > 444 ? -1 : 0; }
int getClock() { return gMhz; }
int getBus() { return gBus; }
int batteryPct() { return -1; }
int batteryTempRaw() { return -1; }
void finish() {}
void sleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
int threadStart(Thread& t, ThreadFn fn, void* arg, int, bool) {
  t.h = int64_t(reinterpret_cast<intptr_t>(new std::thread([fn, arg] { setFZ(true); fn(arg); })));
  return 0;
}
void threadJoin(Thread& t) {
  if (t.h < 0) return;
  std::thread* th = reinterpret_cast<std::thread*>(intptr_t(t.h));
  th->join();
  delete th;
  t.h = -1;
}
static double gNext = 0;
static int gFrames = 256;
int audioOpen(int frames) { gNext = 0; gFrames = frames; return 1; }
int audioWrite(int, const int16_t*) {   // simulate a 48 kHz sink by sleeping to the block deadline
  const double now = nowSec();
  if (gNext == 0) gNext = now;
  gNext += double(gFrames) / 48000.0;
  if (gNext > now) std::this_thread::sleep_for(std::chrono::duration<double>(gNext - now));
  return 0;
}
void audioClose(int) {}
uint32_t buttons() {   // PC: quits after ZEROG_M1_SECONDS (default 12) so the app can be smoke-tested unattended
  static const double t0 = nowSec();
  const char* e = std::getenv("ZEROG_M1_SECONDS");
  const double lim = e ? std::atof(e) : 12.0;
  const double el = nowSec() - t0;
  if (el > lim) return BtnStart | BtnSelect;
  const char* sk = std::getenv("ZEROG_M1_TEST_SOAK");   // 1: press Select at 3 s; 2: press L+Select; presses again at 9 s to stop
  if (sk && ((el > 3.0 && el < 3.2) || (el > 9.0 && el < 9.2))) return BtnSelect | (std::atoi(sk) == 2 ? BtnL : 0u);
  return 0;
}
bool uiInit() { return false; }
void uiBegin() {}
void uiText(int, int, uint32_t, const char*) {}
void uiBar(int, int, int, int, float, uint32_t) {}
void uiEnd() {}
void uiShutdown() {}
#endif
