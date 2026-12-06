// ZERO-G SPEEDCHECK: measures storage, folder scanning, CPU and memory speed, saves every run and compares it with the
// previous run that has the same label. Use it before and after installing a "speed" plugin or a Boot Doctor change.
//
// Honest limits: each test is repeated 3 times and a change is only called better/worse when the ranges do not overlap and
// the medians differ by at least 3 % (see include/zerog/speedstat.h). Reads happen right after the same file was written, so
// the system's file cache may make them look faster than a cold read; we do not know the Vita's cache size. Nothing is
// written to ur0: (internal storage); test files live in <device>data/zerog_speed/tmp/ and are removed at start and at the end.
//
// Controls: up/down choose a row, left/right change the label, Cross run, hold Circle 1 s quit.
#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/power.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <vector>
#include <vita2d.h>
#include "../common/vitafs.h"
#include "zerog/fastscroll.h"
#include "zerog/palette.h"
#include "zerog/speedstat.h"

namespace pal = zerog::pal;
namespace sp = zerog::speed;

static const char* kRoot = "ux0:data/zerog_speed";
static const char* kCsv = "ux0:data/zerog_speed/results.csv";
static const char* kHeader = "stamp,label,device,test,median,min,max,repeats,unit\n";
static const char* kLabels[] = {"baseline", "after plugin change", "after Boot Doctor", "custom 1", "custom 2", "custom 3"};
static const int kLabelN = 6;
static const int kRepeats = 3;
static const size_t kSeqBytes = 32u << 20, kBlock = 256u << 10;

static vita2d_pgf* gFont = nullptr;
static uint64_t nowUs() { return sceKernelGetProcessTimeWide(); }

static void progress(const char* what, const char* detail) {
  vita2d_start_drawing(); vita2d_clear_screen();
  vita2d_pgf_draw_text(gFont, 60, 70, pal::rubellite, 1.25f, "Speedcheck");
  vita2d_pgf_draw_text(gFont, 60, 250, pal::text, 1.1f, what);
  if (detail) vita2d_pgf_draw_text(gFont, 60, 290, pal::dim, 0.9f, detail);
  vita2d_pgf_draw_text(gFont, 60, 500, pal::dim, 0.8f, "Do not press the PS button or remove the memory card.");
  vita2d_end_drawing(); vita2d_swap_buffers();
}

static std::string tmpDir(const std::string& dev) { return dev + "data/zerog_speed/tmp"; }
static void clearTmp(const std::string& dev) {
  std::vector<zgfs::DirEntry> v; const std::string d = tmpDir(dev);
  if (zgfs::listDir(d.c_str(), v)) for (const auto& e : v) if (!e.dir) sceIoRemove(zgfs::join(d, e.name).c_str());
}

// ---- storage tests (return 0 on failure) ---------------------------------------------------------------------------------------------
static char* gBuf = nullptr;   // kBlock bytes
static double seqWrite(const std::string& path) {
  SceUID fd = sceIoOpen(path.c_str(), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777); if (fd < 0) return 0;
  const uint64_t t0 = nowUs(); size_t done = 0;
  while (done < kSeqBytes) { if (sceIoWrite(fd, gBuf, kBlock) != int(kBlock)) { sceIoClose(fd); return 0; } done += kBlock; }
  sceIoClose(fd);   // close is part of the cost: data must reach the card
  const double s = double(nowUs() - t0) / 1e6; return s > 0 ? double(kSeqBytes) / (1 << 20) / s : 0;
}
static double seqRead(const std::string& path) {
  SceUID fd = sceIoOpen(path.c_str(), SCE_O_RDONLY, 0); if (fd < 0) return 0;
  const uint64_t t0 = nowUs(); size_t done = 0; int n;
  while ((n = sceIoRead(fd, gBuf, kBlock)) > 0) done += size_t(n);
  sceIoClose(fd);
  const double s = double(nowUs() - t0) / 1e6; return (s > 0 && done == kSeqBytes) ? double(done) / (1 << 20) / s : 0;
}
static double randRead(const std::string& path) {   // 4 KiB reads at random 4 KiB-aligned offsets for 2 s
  SceUID fd = sceIoOpen(path.c_str(), SCE_O_RDONLY, 0); if (fd < 0) return 0;
  uint32_t x = 0x12345678u; uint64_t ops = 0; const uint64_t t0 = nowUs(); uint64_t t = t0;
  while (t - t0 < 2000000) {
    for (int k = 0; k < 16; ++k) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; const SceOff off = SceOff(x % (kSeqBytes / 4096)) * 4096;
      if (sceIoLseek(fd, off, SCE_SEEK_SET) != off || sceIoRead(fd, gBuf, 4096) != 4096) { sceIoClose(fd); return 0; } ++ops; }
    t = nowUs();
  }
  sceIoClose(fd); return double(ops) / (double(t - t0) / 1e6);
}
static double smallFiles(const std::string& dir) {   // create, stat+read, remove 200 x 4 KiB files; files per second over all three
  const int n = 200; const uint64_t t0 = nowUs(); char name[32];
  for (int i = 0; i < n; ++i) { snprintf(name, sizeof name, "f%03d.bin", i); if (!zgfs::writeAll(zgfs::join(dir, name).c_str(), gBuf, 4096)) return 0; }
  for (int i = 0; i < n; ++i) { snprintf(name, sizeof name, "f%03d.bin", i); const std::string p = zgfs::join(dir, name); SceIoStat st;
    if (sceIoGetstat(p.c_str(), &st) < 0) return 0;
    SceUID fd = sceIoOpen(p.c_str(), SCE_O_RDONLY, 0); if (fd < 0) return 0; sceIoRead(fd, gBuf, 4096); sceIoClose(fd); }
  for (int i = 0; i < n; ++i) { snprintf(name, sizeof name, "f%03d.bin", i); sceIoRemove(zgfs::join(dir, name).c_str()); }
  const double s = double(nowUs() - t0) / 1e6; return s > 0 ? n / s : 0;
}
static double dirScan(const char* appDir, int& apps) {   // ms to list the app folder and read every param.sfo (what launchers do)
  const uint64_t t0 = nowUs(); std::vector<zgfs::DirEntry> v; apps = 0;
  if (!zgfs::listDir(appDir, v)) return 0;
  std::string s;
  for (const auto& e : v) if (e.dir) { if (zgfs::readAll((zgfs::join(appDir, e.name) + "/sce_sys/param.sfo").c_str(), s, 65536)) ++apps; }
  return double(nowUs() - t0) / 1000.0;
}
// ---- CPU / memory ----------------------------------------------------------------------------------------------------------------------
static double cpuLoop() {   // same single-thread integer chain as ZERO-G PERF: iterations per ms, tracks the CPU clock
  volatile uint32_t sink = 0; uint32_t x = 2463534242u; uint64_t iters = 0; const uint64_t t0 = nowUs(); uint64_t t = t0;
  do { for (int k = 0; k < 20000; ++k) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; x = x * 1664525u + 1013904223u; } iters += 20000; t = nowUs(); } while (t - t0 < 1000000);
  sink = x; (void)sink; return double(iters) / (double(t - t0) / 1000.0);
}
static double memCopy() {   // MB/s of memcpy between two 8 MiB buffers for 1 s
  const size_t n = 8u << 20; char* a = (char*)malloc(n); char* b = (char*)malloc(n); if (!a || !b) { free(a); free(b); return 0; }
  memset(a, 1, n); uint64_t bytes = 0; const uint64_t t0 = nowUs(); uint64_t t = t0;
  do { memcpy(b, a, n); memcpy(a, b, n); bytes += 2 * n; t = nowUs(); } while (t - t0 < 1000000);
  free(a); free(b); return double(bytes) / (1 << 20) / (double(t - t0) / 1e6);
}

// ---- results ---------------------------------------------------------------------------------------------------------------------------
struct Shown { std::string dev, test, unit; sp::Stat now; sp::Change change; double pct; bool higherBetter; };
static std::vector<sp::Row> gRows;
static void loadRows() {
  gRows.clear(); std::string s; if (!zgfs::readAll(kCsv, s, 4u << 20)) return;
  size_t i = 0; while (i < s.size()) { size_t j = s.find('\n', i); if (j == std::string::npos) j = s.size(); sp::Row r; if (sp::parseCsvRow(s.substr(i, j - i), r)) gRows.push_back(r); i = j + 1; }
}

static void runAll(const std::string& label, std::vector<Shown>& shown, std::string& note) {
  shown.clear(); note.clear();
  const std::string st = zgfs::stamp();
  std::vector<std::string> devs; for (const char* d : {"ux0:", "uma0:", "imc0:"}) if (zgfs::dirExists(d)) devs.push_back(d);
  std::string csv; bool anyFail = false;
  auto record = [&](const std::string& dev, const char* test, const char* unit, bool higher, std::vector<double> v) {
    for (double x : v) if (!(x > 0)) { anyFail = true; return; }
    sp::Row r; r.stamp = st; r.label = label; r.dev = dev.substr(0, dev.size() - 1); r.test = test; r.unit = unit; r.stat = sp::summarize(v);
    const int prev = sp::previousIndex(gRows, r.label, r.dev, r.test, st);
    Shown s{r.dev, test, unit, r.stat, sp::NoBaseline, 0, higher};
    if (prev >= 0) { s.change = sp::compare(gRows[size_t(prev)].stat, r.stat, higher); s.pct = sp::betterPercent(gRows[size_t(prev)].stat, r.stat, higher); }
    shown.push_back(s); const std::string line = sp::csvRow(r); if (!line.empty()) csv += line + "\n";
  };
  for (const std::string& dev : devs) {
    const std::string dir = tmpDir(dev); zgfs::mkdirs(dir); clearTmp(dev); const std::string big = zgfs::join(dir, "seq.bin");
    std::vector<double> w, r, rr, sf; char msg[96];
    for (int k = 0; k < kRepeats; ++k) {
      snprintf(msg, sizeof msg, "%s  pass %d of %d", dev.c_str(), k + 1, kRepeats);
      progress("Writing 32 MB...", msg); w.push_back(seqWrite(big));
      progress("Reading 32 MB...", msg); r.push_back(seqRead(big));
      progress("Random 4 KB reads (2 s)...", msg); rr.push_back(randRead(big));
      sceIoRemove(big.c_str());
      progress("200 small files...", msg); sf.push_back(smallFiles(dir));
    }
    clearTmp(dev); sceIoRmdir(dir.c_str());
    record(dev, "seq_write", "MB/s", true, w); record(dev, "seq_read", "MB/s", true, r); record(dev, "rand_4k_read", "ops/s", true, rr); record(dev, "small_files", "files/s", true, sf);
  }
  for (const char* appDir : {"ux0:app", "ur0:app"}) {
    if (!zgfs::dirExists(appDir)) continue;
    std::vector<double> v; int apps = 0;
    for (int k = 0; k < kRepeats; ++k) { progress("Scanning installed apps...", appDir); v.push_back(dirScan(appDir, apps)); }
    record(std::string(appDir, 4) == "ux0:" ? "ux0:" : "ur0:", "app_scan", "ms", false, v);
  }
  { std::vector<double> c, m; for (int k = 0; k < kRepeats; ++k) { progress("CPU test (1 s)...", nullptr); c.push_back(cpuLoop()); progress("Memory test (1 s)...", nullptr); m.push_back(memCopy()); }
    record("sys:", "cpu_loop", "iter/ms", true, c); record("sys:", "memcpy", "MB/s", true, m); }
  if (!zgfs::exists(kCsv)) zgfs::writeText(kCsv, kHeader);
  if (!csv.empty() && !zgfs::appendText(kCsv, csv)) note = "Could not save the results file.";
  loadRows();
  char b[160]; snprintf(b, sizeof b, "Saved as '%s'. CPU reported at %d MHz.%s", label.c_str(), scePowerGetArmClockFrequency(), anyFail ? " Some tests failed and were left out." : "");
  if (note.empty()) note = b;
}

int main(int, char**) {
  zgfs::mkdirs(kRoot);
  vita2d_init(); vita2d_set_clear_color(pal::graphite); gFont = vita2d_load_default_pgf(); sceCtrlSetSamplingMode(SCE_CTRL_MODE_DIGITAL);
  gBuf = (char*)malloc(kBlock); for (size_t i = 0; i < kBlock; ++i) gBuf[i] = char(i * 131u);
  for (const char* d : {"ux0:", "uma0:", "imc0:"}) if (zgfs::dirExists(d)) { clearTmp(d); sceIoRmdir(tmpDir(d).c_str()); }   // leftovers from a crash
  loadRows();
  int label = 0, sel = 0, scroll = 0; std::vector<Shown> shown; std::string note = "Pick a label, then press Cross. A run takes about a minute per memory device.";
  zerog::FastScroll scr; unsigned prev = 0; float quitHold = 0.f; uint64_t last = nowUs(); bool quit = false;
  while (!quit) {
    const uint64_t t = nowUs(); const float dt = std::min(0.1f, float(t - last) / 1e6f); last = t;
    SceCtrlData pad; memset(&pad, 0, sizeof pad); sceCtrlPeekBufferPositive(0, &pad, 1); const unsigned down = pad.buttons & ~prev; prev = pad.buttons;
    { int m = scr.step(pad.buttons & SCE_CTRL_DOWN, pad.buttons & SCE_CTRL_UP, down & SCE_CTRL_DOWN, down & SCE_CTRL_UP, dt, down & SCE_CTRL_RTRIGGER, down & SCE_CTRL_LTRIGGER);
      for (; m < 0; ++m) { if (sel == 0 && scroll > 0) --scroll; sel = 0; }
      for (; m > 0; --m) { if (sel == 0) sel = 1; else if (scroll + 9 < int(shown.size())) ++scroll; } }
    if (sel == 0 && (down & SCE_CTRL_RIGHT)) label = (label + 1) % kLabelN;
    if (sel == 0 && (down & SCE_CTRL_LEFT)) label = (label + kLabelN - 1) % kLabelN;
    if (down & SCE_CTRL_CROSS) { runAll(kLabels[label], shown, note); scroll = 0; sel = 1; }
    if (pad.buttons & SCE_CTRL_CIRCLE) { quitHold += dt; if (quitHold >= 1.f) quit = true; } else quitHold = 0.f;

    vita2d_start_drawing(); vita2d_clear_screen();
    vita2d_pgf_draw_text(gFont, 60, 70, pal::rubellite, 1.25f, "Speedcheck");
    if (sel == 0) vita2d_draw_rectangle(60, 98, 840, 32, pal::panel);
    char b[192]; snprintf(b, sizeof b, "Label:  < %s >", kLabels[label]); vita2d_pgf_draw_text(gFont, 80, 122, sel == 0 ? pal::text : pal::dim, 1.0f, b);
    if (shown.empty()) vita2d_pgf_draw_text(gFont, 80, 200, pal::dim, 0.9f, "No run yet in this session. Results are kept in ux0:data/zerog_speed/results.csv.");
    for (int i = 0; i < 9 && scroll + i < int(shown.size()); ++i) {
      const Shown& s = shown[size_t(scroll + i)]; const int y = 180 + i * 36;
      snprintf(b, sizeof b, "%-5s %-13s %9.1f %-7s (%.1f-%.1f)", s.dev.c_str(), s.test.c_str(), s.now.median, s.unit.c_str(), s.now.lo, s.now.hi);
      vita2d_pgf_draw_text(gFont, 80, y, pal::text, 0.85f, b);
      uint32_t col = pal::dim; if (s.change == sp::Better) col = pal::emerald; else if (s.change == sp::Worse) col = pal::ruby;
      if (s.change == sp::Better || s.change == sp::Worse) snprintf(b, sizeof b, "%s %+.0f%%", sp::changeText(s.change), s.pct); else snprintf(b, sizeof b, "%s", sp::changeText(s.change));
      vita2d_pgf_draw_text(gFont, 900 - vita2d_pgf_text_width(gFont, 0.85f, b), y, col, 0.85f, b);
    }
    vita2d_pgf_draw_text(gFont, 60, 515, pal::citrine, 0.75f, note.c_str());
    vita2d_pgf_draw_text(gFont, 16, 534, pal::dim, 0.7f, "left/right label   cross run   up/down scroll   hold circle quit");
    if (quitHold > 0.f) vita2d_draw_rectangle(0, 538, 960.f * quitHold, 6, pal::rubellite);
    vita2d_end_drawing(); vita2d_swap_buffers();
  }
  free(gBuf); vita2d_free_pgf(gFont); vita2d_fini(); sceKernelExitProcess(0); return 0;
}
