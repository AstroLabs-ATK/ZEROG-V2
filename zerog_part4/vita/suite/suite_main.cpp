// ZERO-G Test Suite: one app that holds the B5 benchmark, the M1 audio test (with its thermal soak) and a combined report.
// B5 and M1 are the original programs, unchanged apart from "stay alive when finished" switches (-DZG_SUITE). Their duplicate global names
// are renamed per program by b5_rename.h / m1_rename.h so both link into one binary.
// Menu: Up/Down, Cross = run, Circle = quit. B5 runs about 12 minutes on a blank screen; the screen is kept awake while a test runs.
// M1: Start+Select leaves it (as before) and returns here. After each test a combined report is written to
//   ux0:data/zerog/ZEROG_REPORT.txt  (header + the logs of B5, M1, ZERO-G Setup and the USB-bridge Scope app, in one file).
// Not built with the VitaSDK or run on a Vita as of this writing. The ZERO-G PERF app stays separate: it relaunches itself to test a profile.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "zerog/report.h"
#ifdef __vita__
#include <psp2/kernel/processmgr.h>
#endif
#include "m1_rename.h"
#include "../m1_audio/platform.h"
#undef main

int b5_main();
int m1_main();
const char* b5_dataDir();

static const char* kVersion = "ZERO-G Test Suite 01.00";
static std::atomic<bool> gAwake{false};
static FILE* gSuiteLog = nullptr;

static void logf(const char* s) {
  if (!gSuiteLog) return;
  std::fprintf(gSuiteLog, "%.1f %s\n", m1_nowSec(), s); std::fflush(gSuiteLog);
}
static void keepAwake(void*) {
  while (gAwake.load()) {
#ifdef __vita__
    sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
#endif
    sleepMs(5000);
  }
}
static bool exists(const std::string& p) { FILE* f = std::fopen(p.c_str(), "rb"); if (!f) return false; std::fclose(f); return true; }

static std::string writeReport() {
  const std::string d = m1_dataDir(), b = b5_dataDir();
  char h[512];
  std::snprintf(h, sizeof h, "%s  (built %s %s)\nclock %d MHz, bus %d MHz, battery %d%%, battery temp raw %d\nB5 finished marker: %s   M1 finished marker: %s\n", kVersion, __DATE__, __TIME__,
                m1_getClock(), m1_getBus(), m1_batteryPct(), batteryTempRaw(), exists(b + "/B5_DONE.txt") ? "yes" : "no", exists(d + "/M1_DONE.txt") ? "yes" : "no");
  const std::vector<zerog::report::Src> srcs = {
    {"B5 benchmark results", b + "/B5_bench.csv", 300000}, {"B5 progress marker", b + "/B5_progress.txt", 2000},
    {"M1 audio log", d + "/M1_log.csv", 300000}, {"ZERO-G Setup log", d + "/setup_log.txt", 20000},
    {"USB bridge Scope report", "ux0:data/psvita-usb-audio-midi/diagnostic.txt", 40000}, {"Suite log", d + "/suite_log.txt", 20000}};
  const std::string out = d + "/ZEROG_REPORT.txt";
  const bool ok = zerog::report::writeFile(out, zerog::report::build(h, srcs));
  logf(ok ? "report written" : "report FAILED");
  return ok ? out : std::string();
}

int main() {
  m1_mkdirs();
  gSuiteLog = std::fopen((std::string(m1_dataDir()) + "/suite_log.txt").c_str(), "a");
  logf("suite start");
  const bool haveUi = uiInit();
  Thread awake; gAwake = true; threadStart(awake, keepAwake, nullptr, 2, false);
  static const char* kMenu[] = {"B5 benchmark  (about 12 min, blank screen, a quiet tone for ~25 s)", "M1 audio test + thermal soak  (Start+Select returns here)", "Write the combined report now", "Quit"};
  int sel = 0; uint32_t prev = 0; std::string status = "Pick a test. Keep the volume low for B5 and M1.";
  const char* autoRun = std::getenv("ZEROG_SUITE_AUTO");   // PC smoke test only: "m1" or "report"
  bool autoDone = false;
  for (;;) {
    const uint32_t b = buttons(); const uint32_t pressed = b & ~prev; prev = b;
    int run = -1;
    if (autoRun && !autoDone) { autoDone = true; run = (std::strcmp(autoRun, "m1") == 0) ? 1 : 2; }
    else {
      if (pressed & BtnDown) sel = (sel + 1) % 4;
      if (pressed & BtnUp) sel = (sel + 3) % 4;
      if (pressed & BtnCircle) break;
      if (pressed & BtnCross) run = sel;
    }
    if (haveUi) {
      uiBegin(); uiText(30, 40, 0xFFFFFFFF, kVersion);
      for (int i = 0; i < 4; ++i) uiText(40, 100 + i * 36, i == sel ? 0xFF80E0FF : 0xFFB0B0B0, kMenu[i]);
      uiText(30, 300, 0xFFD0D0A0, status.c_str()); uiText(30, 520, 0xFF808080, "Up/Down choose   Cross run   Circle quit");
      uiEnd();
    }
    if (run == 0 || run == 1) {
      status = run == 0 ? "B5 running (about 12 min). Do not close the app." : "M1 running. Start+Select returns to this menu.";
      logf(run == 0 ? "B5 start" : "M1 start");
      if (haveUi) { uiBegin(); uiText(30, 40, 0xFFFFFFFF, kVersion); uiText(40, 120, 0xFF80E0FF, status.c_str()); uiEnd(); }
      const int rc = run == 0 ? b5_main() : m1_main();
      char s[64]; std::snprintf(s, sizeof s, "%s finished rc=%d", run == 0 ? "B5" : "M1", rc); logf(s);
      const std::string rep = writeReport();
      status = std::string(s) + (rep.empty() ? ". Report could not be written." : ". Report: " + rep);
      if (autoRun) break;
    } else if (run == 2) {
      const std::string rep = writeReport(); status = rep.empty() ? "Report could not be written." : "Report written: " + rep;
      if (autoRun) break;
    } else if (run == 3) break;
    sleepMs(16);
  }
  gAwake = false; threadJoin(awake);
  logf("suite end"); if (gSuiteLog) std::fclose(gSuiteLog);
  uiShutdown();
  m1_finish();
  return 0;
}
