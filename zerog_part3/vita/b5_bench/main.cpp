// ZERO-G B5 v3: audio-core benchmark for the PS Vita (also runs on a PC as a sanity check).
// One run, every section. A section that fails logs a SECTION row with the error code and the run carries on.
// ux0:data/zerog/B5_progress.txt names the section in progress, so a crash can be located.
// Output: ux0:data/zerog/B5_bench.csv, then B5_DONE.txt. About 12 minutes. Section 9 plays a quiet tone (about 25 s).
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "platform.h"
#include "suite.h"

static const double kDeadlineMs = 256.0 / 48.0;

void logRow(const char* test, int fz, const char* module, const char* input, double audioS, double cpuS, double checksum,
            double worstMs, const char* note) {
  if (!gLog.f) return;
  std::fprintf(gLog.f, "%s,%d,%d,%s,%d,\"%s\",%s,%.1f,%.4f,%.3f,%g,%.3f,%.1f,%d,\"%s\"\n", test, gLog.clock, gLog.bus, gLog.variant, fz,
               module, input, audioS, cpuS, audioS > 0 ? 100.0 * cpuS / audioS : 0.0, checksum, worstMs,
               worstMs >= 0 ? 100.0 * worstMs / kDeadlineMs : -1.0, gLog.battery, note);
  std::fflush(gLog.f);
}

static void progress(const char* what) {
  FILE* p = std::fopen((std::string(dataDir()) + "/B5_progress.txt").c_str(), "w");
  if (p) { std::fprintf(p, "%s\n", what); std::fclose(p); }
  gLog.battery = batteryPct();
}
static void section(const char* name, const char* status, int code, const char* note = "") {
  logRow("SECTION", 0, name, status, 0, 0, code, -1, note);
}
static double gProbe444 = 0;
// Ask for a clock, read back what the system reports, and time a fixed workload to see the real speed.
static int clockTo(int mhz, int bus) {
  const int rc = setClock(mhz, bus);
  gLog.clock = getClock() > 0 ? getClock() : mhz;
  gLog.bus = getBus() > 0 ? getBus() : bus;
  const double t = clockProbeSec();
  if (mhz == 444 && bus == 222) gProbe444 = t;
  char note[96];
  std::snprintf(note, sizeof note, "asked %d/%d MHz rc=%d effective=%.0f MHz", mhz, bus, rc, gProbe444 > 0 ? 444.0 * gProbe444 / t : 0.0);
  logRow("PROBE", 0, "clock probe", "-", 0, t, rc, -1, note);
  return rc;
}

// ---- audio section
struct AudioArgs { int port; void* racks; int blocks; double worst, proc, minBlocked, wall; int late, err; };
static void audioJob(void* p) {
  AudioArgs& a = *static_cast<AudioArgs*>(p);
  std::vector<float> l(256), r(256);
  std::vector<int16_t> out(512);
  double ph = 0;
  uint32_t seed = 7;
  a.worst = a.proc = a.wall = 0; a.minBlocked = 1e9; a.late = 0; a.err = 0;
  const double start = nowSec();
  for (int b = 0; b < a.blocks; ++b) {
    for (int i = 0; i < 256; ++i) {
      seed = seed * 1664525u + 1013904223u;
      const float n = (float(seed >> 8) / 16777216.f - 0.5f) * 0.04f;
      l[i] = r[i] = 0.1f * float(std::sin(ph)) + n;
      ph += 2.0 * M_PI * 220.0 / 48000.0;
      if (ph > 2.0 * M_PI) ph -= 2.0 * M_PI;
    }
    const double t0 = nowSec();
    v_o2::processRacks(a.racks, l.data(), r.data(), 256);
    const double d = nowSec() - t0;
    a.proc += d;
    if (d > a.worst) a.worst = d;
    if (d * 1000.0 > kDeadlineMs) ++a.late;
    for (int i = 0; i < 256; ++i) {
      auto cv = [](float x) { x *= 0.5f; x = x > 1.f ? 1.f : (x < -1.f ? -1.f : x); return int16_t(std::lrint(x * 32767.f)); };
      out[2 * i] = cv(l[i]); out[2 * i + 1] = cv(r[i]);
    }
    const double w0 = nowSec();
    const int rc = audioWrite(a.port, out.data());
    if (rc < 0) { a.err = rc; break; }
    if (b > 8) { const double bl = nowSec() - w0; if (bl < a.minBlocked) a.minBlocked = bl; }
  }
  a.wall = nowSec() - start;
}
static void audioRun(const char* name, int cfg, double seconds) {
  const int port = audioOpen();
  if (port < 0) { section(name, "SKIP", port, "audio port did not open"); return; }
  AudioArgs a{port, v_o2::makeRacks(cfg), int(seconds * 48000.0 / 256.0), 0, 0, 0, 0, 0, 0};
  int rc = runPinned(audioJob, &a, 0, true);
  const bool pinned = rc == 0;
  if (!pinned) { setFZ(true); audioJob(&a); setFZ(false); }
  v_o2::freeRacks(a.racks);
  audioClose(port);
  char note[200];
  std::snprintf(note, sizeof note, "late_blocks=%d of %d; wall/expected=%.4f; min_wait_in_output=%.2f ms; write_err=%d; pinned_high_prio=%d (rc=%d)",
                a.late, a.blocks, a.wall / seconds, a.minBlocked < 1e8 ? a.minBlocked * 1000.0 : -1.0, a.err, pinned ? 1 : 0, rc);
  logRow("AUDIO", 1, name, "tone+noise", seconds, a.proc, 0, a.worst * 1000.0, note);
}

int main() {
  mkdirs();
  gLog.f = std::fopen((std::string(dataDir()) + "/B5_bench.csv").c_str(), "w");
  if (!gLog.f) { finish(); return 1; }
  std::fprintf(gLog.f, "test,clock_mhz,bus_mhz,variant,fz,module,input,audio_s,cpu_s,pct_core,checksum,worst_block_ms,worst_pct_deadline,battery_pct,note\n");
  progress("start");
  { char n[64]; std::snprintf(n, sizeof n, "charging=%d reported_clock=%d", charging(), getClock()); section("start", "OK", 0, n); }

  progress("1 clock 444"); clockTo(444, 222);
  progress("2 modules O2 444"); gLog.variant = "O2"; v_o2::runModules(true); section("modules O2 444", "OK", 0);
  progress("3 modules O2 333"); clockTo(333, 166); v_o2::runModules(true); section("modules O2 333", "OK", 0);
  progress("4 racks O2 222"); clockTo(222, 166); v_o2::runRacksOnly(); section("racks O2 222", "OK", 0);
  progress("5 modules O3 444"); clockTo(444, 222); gLog.variant = "O3fast"; v_o3::runModules(false); section("modules O3 444", "OK", 0);
  progress("6 float tube"); v_o3::runTubeF(); gLog.variant = "O2"; v_o2::runTubeF(); section("float tube 444", "OK", 0);
  progress("7 bus 166");
  { const int rc = clockTo(444, 166); if (rc < 0) section("bus 166", "SKIP", rc); else { v_o2::runRacksOnly(); section("bus 166", "OK", 0); } }
  progress("8 threads"); clockTo(444, 222);
  {
    setFZ(true);
    double t0 = nowSec(); v_o2::jobTexture(nullptr); const double ta = nowSec() - t0;
    t0 = nowSec(); v_o2::jobChar(nullptr); const double tb = nowSec() - t0;
    setFZ(false);
    logRow("THREAD", 1, "texture rack, main thread alone", "noise", 2.0, ta, 0, -1, "");
    logRow("THREAD", 1, "character rack, main thread alone", "noise", 2.0, tb, 0, -1, "");
    double secs[2] = {0, 0};
    t0 = nowSec();
    const int rc = runParallel(v_o2::jobTexture, nullptr, v_o2::jobChar, nullptr, secs);
    const double wall = nowSec() - t0;
    if (rc < 0) section("threads", "SKIP", rc, "thread create/start failed");
    else {
      char n[128];
      std::snprintf(n, sizeof n, "parallel wall %.3f s vs sequential %.3f s", wall, ta + tb);
      logRow("THREAD", 1, "texture rack, core 1 in parallel", "noise", 2.0, secs[0], 0, -1, n);
      logRow("THREAD", 1, "character rack, core 2 in parallel", "noise", 2.0, secs[1], 0, -1, n);
      section("threads", "OK", 0);
    }
  }
  progress("9 audio (quiet tone)");
  audioRun("both racks, Tube 2x, 444", 2, 8.0);
  audioRun("both racks, Tube 4x, 444", 3, 8.0);
  clockTo(333, 166);
  audioRun("both racks, Tube 2x, 333", 2, 8.0);
  section("audio", "OK", 0);
  progress("10 try 500 MHz");
  {
    // Without an overclock plugin the system refuses or clamps this; harmless. Racks run either way: the PROBE row's
    // effective MHz says what clock they really ran at (user apps can be told a false clock).
    const int rc = clockTo(500, 222);
    v_o2::runRacksOnly();
    section("500 MHz request", rc < 0 ? "REFUSED" : "ACCEPTED", rc, "real speed: see effective MHz in the PROBE row above");
  }
  clockTo(333, 166);
  progress("done");
  { char n[64]; std::snprintf(n, sizeof n, "charging=%d", charging()); section("end", "OK", 0, n); }
  std::fclose(gLog.f);
  FILE* d = std::fopen((std::string(dataDir()) + "/B5_DONE.txt").c_str(), "w");
  if (d) { std::fputs("finished\n", d); std::fclose(d); }
  finish();
  return 0;
}
