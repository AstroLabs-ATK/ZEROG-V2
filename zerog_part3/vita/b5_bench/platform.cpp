#include "platform.h"
#include <cstring>
Log gLog;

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
#ifndef SCE_KERNEL_CPU_MASK_USER_0
#define SCE_KERNEL_CPU_MASK_USER_0 0x00010000
#define SCE_KERNEL_CPU_MASK_USER_1 0x00020000
#define SCE_KERNEL_CPU_MASK_USER_2 0x00040000
#endif
double nowSec() { return double(sceKernelGetProcessTimeWide()) * 1e-6; }
const char* dataDir() { return "ux0:data/zerog"; }
void mkdirs() { sceIoMkdir("ux0:data", 0777); sceIoMkdir("ux0:data/zerog", 0777); }
int setClock(int mhz, int busMhz) {
  int r = scePowerSetArmClockFrequency(mhz);
  int b = scePowerSetBusClockFrequency(busMhz);
  return r < 0 ? r : b;
}
int getClock() { return scePowerGetArmClockFrequency(); }
int getBus() { return scePowerGetBusClockFrequency(); }
int batteryPct() { return scePowerGetBatteryLifePercent(); }
int charging() { return scePowerIsBatteryCharging() ? 1 : 0; }
#ifdef ZG_SUITE
void finish() {}   // inside the ZERO-G Test Suite the process must stay alive
#else
void finish() { sceKernelExitProcess(0); }
#endif

struct Job { JobFn fn; void* arg; double secs; };
static int entry(SceSize, void* argp) {
  Job* j = *(Job**)argp;
  setFZ(true);
  const double t0 = nowSec();
  j->fn(j->arg);
  j->secs = nowSec() - t0;
  return 0;
}
static SceUID start(Job* j, int prio, int mask, const char* name) {
  SceUID t = sceKernelCreateThread(name, entry, prio, 0x40000, 0, mask, nullptr);
  if (t < 0) return t;
  int r = sceKernelStartThread(t, sizeof(Job*), &j);
  if (r < 0) { sceKernelDeleteThread(t); return r; }
  return t;
}
static void join(SceUID t) { int st = 0; sceKernelWaitThreadEnd(t, &st, nullptr); sceKernelDeleteThread(t); }
int runParallel(JobFn a, void* aa, JobFn b, void* bb, double secs[2]) {
  Job ja{a, aa, 0}, jb{b, bb, 0};
  SceUID ta = start(&ja, 0x10000100, SCE_KERNEL_CPU_MASK_USER_1, "zg_a");
  if (ta < 0) return ta;
  SceUID tb = start(&jb, 0x10000100, SCE_KERNEL_CPU_MASK_USER_2, "zg_b");
  if (tb < 0) { join(ta); return tb; }
  join(ta); join(tb);
  secs[0] = ja.secs; secs[1] = jb.secs;
  return 0;
}
int runPinned(JobFn a, void* aa, int core, bool highPriority) {
  Job j{a, aa, 0};
  const int mask = core == 0 ? SCE_KERNEL_CPU_MASK_USER_0 : (core == 1 ? SCE_KERNEL_CPU_MASK_USER_1 : SCE_KERNEL_CPU_MASK_USER_2);
  SceUID t = start(&j, highPriority ? 64 : 0x10000100, mask, "zg_audio");
  if (t < 0) return t;
  join(t);
  return 0;
}
int audioOpen() { return sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, 256, 48000, SCE_AUDIO_OUT_MODE_STEREO); }
int audioWrite(int port, const int16_t* buf) { return sceAudioOutOutput(port, buf); }
void audioClose(int port) { sceAudioOutReleasePort(port); }
#else
#include <chrono>
#include <thread>
#include <sys/stat.h>
double nowSec() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
const char* dataDir() { return "/tmp/zerog_b5"; }
void mkdirs() { mkdir("/tmp/zerog_b5", 0777); }
static int gMhz = 444, gBus = 222;
int setClock(int mhz, int busMhz) { gMhz = mhz; gBus = busMhz; return mhz > 444 ? -1 : 0; }
int getClock() { return gMhz; }
int getBus() { return gBus; }
int batteryPct() { return -1; }
int charging() { return -1; }
void finish() {}
int runParallel(JobFn a, void* aa, JobFn b, void* bb, double secs[2]) {
  std::thread ta([&] { setFZ(true); double t0 = nowSec(); a(aa); secs[0] = nowSec() - t0; });
  std::thread tb([&] { setFZ(true); double t0 = nowSec(); b(bb); secs[1] = nowSec() - t0; });
  ta.join(); tb.join();
  return 0;
}
int runPinned(JobFn a, void* aa, int, bool) { std::thread t([&] { setFZ(true); a(aa); }); t.join(); return 0; }
// PC: simulate a 48 kHz sink by sleeping to the block deadline.
static double gNext = 0;
int audioOpen() { gNext = 0; return 1; }
int audioWrite(int, const int16_t*) {
  const double now = nowSec();
  if (gNext == 0) gNext = now;
  gNext += 256.0 / 48000.0;
  if (gNext > now) std::this_thread::sleep_for(std::chrono::duration<double>(gNext - now));
  return 0;
}
void audioClose(int) {}
#endif
