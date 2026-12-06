// ZERO-G M1: the first playable audio core on the PS Vita (also builds and runs on a PC with a simulated sink).
// What it does, in order:
//   1. Reads the buttons: hold L at launch for 333/166 MHz instead of 444/222.
//   2. Boot self-test: runs the full chain (both racks all on, ADAA tube) at 128-frame blocks for 2 s. If any block is
//      late or the worst block uses more than 90 % of its deadline, it falls back to 256 frames and tests again.
//   3. Measures what each Tube mode costs on this console (differential, offline) and writes it into the cost bank.
//   4. Plays the test voice through the chain with the load governor running, and shows a status screen.
// Thermal soak (Select, or L+Select to also load the two spare cores): worst-case load for up to 15 min, one THERM row every 5 s
// with battery temperature, a clock-speed probe every 30 s (a slowdown means throttling), and an automatic stop if it gets hot.
// Controls: Cross = next Tube mode, Circle = next test voice, Square = all texture modules on/off,
//           Triangle = all character modules on/off, R = governor on/off, Start+Select = quit.
// Files: ux0:data/zerog/M1_log.csv (one row per second plus events and the self-test), M1_DONE.txt on a clean exit.
// NOTHING here installs anything or touches files outside ux0:data/zerog.
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#include "platform.h"
#include "zerog/engine.h"

using namespace zerog;
using namespace zerog::eng;

static const double kSr = 48000.0;
static FILE* gCsv = nullptr;
static int gClockReq = 444;

static void logLine(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void logLine(const char* fmt, ...) {
  if (!gCsv) return;
  va_list ap;
  va_start(ap, fmt);
  std::vfprintf(gCsv, fmt, ap);
  va_end(ap);
  std::fputc('\n', gCsv);
  std::fflush(gCsv);
}

struct Shared {
  std::unique_ptr<Engine> eng;
  std::atomic<bool> run{true};
  int port = -1, frames = 256, err = 0;
  uint32_t maxBlocks = 0;   // 0 = until `run` goes false
  double procWorst = 0;
};

// Audio thread: process, convert, hand to the hardware. The compute time (not the blocking write) is what the governor sees.
static void audioLoop(void* p) {
  Shared& s = *static_cast<Shared*>(p);
  Engine& e = *s.eng;
  std::vector<float> l(size_t(s.frames)), r(size_t(s.frames));
  std::vector<int16_t> out(size_t(s.frames) * 2);
  for (uint32_t b = 0; s.run.load(std::memory_order_relaxed) && (s.maxBlocks == 0 || b < s.maxBlocks); ++b) {
    const double t0 = nowSec();
    e.process(l.data(), r.data(), s.frames);
    e.toS16(l.data(), r.data(), s.frames, out.data());
    const double d = nowSec() - t0;
    e.endBlock(d);
    if (d > s.procWorst) s.procWorst = d;
    const int rc = audioWrite(s.port, out.data());
    if (rc < 0) { s.err = rc; break; }
  }
}

static void configureFull(Engine& e, int voice, int tubeMode, bool tex, bool chr, bool gov) {
  e.post(P_VOICE_MODE, float(voice));
  e.post(P_VOICE_LEVEL, 0.35f);
  e.post(P_GOV_ON, gov ? 1.f : 0.f);
  e.post(P_TUBE_MODE, float(tubeMode));
  for (int i = 0; i < tex::Rack::kSlots; ++i) { e.post(P_TEX_ON, tex ? 1.f : 0.f, uint16_t(i)); e.post(P_TEX_AMOUNT, 0.6f, uint16_t(i)); }
  for (int i = 0; i < chr::CharRack::kSlots; ++i) { e.post(P_CHR_ON, chr ? 1.f : 0.f, uint16_t(i)); e.post(P_CHR_AMOUNT, 0.6f, uint16_t(i)); }
}

// Boot self-test at one block size. Returns true if clean. Fills worst load (fraction of the deadline) and late count.
static bool selfTest(int frames, float* worstOut, uint32_t* lateOut, int* errOut) {
  Shared s;
  s.eng.reset(new Engine());
  s.eng->prepare(kSr, frames, getClock() > 0 ? getClock() : gClockReq);
  configureFull(*s.eng, VoiceToneNoise, TmAdaa, true, true, false);
  s.frames = frames;
  s.maxBlocks = uint32_t(2.0 * kSr / frames);
  s.port = audioOpen(frames);
  if (s.port < 0) { *errOut = s.port; *worstOut = 0; *lateOut = 0; return false; }
  Thread t;
  const int rc = threadStart(t, audioLoop, &s, 0, true);
  if (rc < 0) { audioClose(s.port); *errOut = rc; *worstOut = 0; *lateOut = 0; return false; }
  threadJoin(t);
  audioClose(s.port);
  *errOut = s.err;
  *worstOut = float(s.procWorst / (double(frames) / kSr));
  *lateOut = s.eng->stats().late.load();
  return s.err == 0 && *lateOut == 0 && *worstOut < 0.90f;
}

// Offline cost measurement: compute time only, no audio device. Runs on the audio core at audio priority.
struct CostJob {
  float pct[kTubeModes + 1];   // [0] = baseline with the tube off, [1..] = per Tube mode (percent of one core at the current clock)
  int clock = 444;
};
static double measureOne(int tubeMode, bool tubeOn) {
  Engine e;
  e.prepare(kSr, 256, getClock() > 0 ? getClock() : gClockReq);
  configureFull(e, VoiceToneNoise, tubeMode, true, true, false);
  e.post(P_CHR_ON, tubeOn ? 1.f : 0.f, uint16_t(chr::CharRack::SlotTube));
  std::vector<float> l(256), r(256);
  std::vector<int16_t> out(512);
  for (int i = 0; i < 40; ++i) { e.process(l.data(), r.data(), 256); e.toS16(l.data(), r.data(), 256, out.data()); }   // warm-up
  const int blocks = int(1.5 * kSr / 256.0);
  const double t0 = nowSec();
  for (int i = 0; i < blocks; ++i) { e.process(l.data(), r.data(), 256); e.toS16(l.data(), r.data(), 256, out.data()); }
  const double dt = nowSec() - t0;
  return 100.0 * dt / (double(blocks) * 256.0 / kSr);
}
static double bestOf3(int tubeMode, bool tubeOn) {   // the minimum of three runs: scheduling hiccups only ever add time
  double b = measureOne(tubeMode, tubeOn);
  for (int i = 0; i < 2; ++i) { const double v = measureOne(tubeMode, tubeOn); if (v < b) b = v; }
  return b;
}
static void costLoop(void* p) {
  CostJob& j = *static_cast<CostJob*>(p);
  j.pct[0] = float(bestOf3(TmAdaa, false));
  for (int m = 0; m < kTubeModes; ++m) j.pct[m + 1] = float(bestOf3(m, true));
}

// ---- thermal soak helpers
static std::atomic<bool> gBurn{false};
static volatile float gBurnSink;
static void burnLoop(void*) {   // keeps one spare core busy with float and integer work
  float x = 0.5f;
  uint32_t k = 1;
  while (gBurn.load(std::memory_order_relaxed)) {
    for (int i = 0; i < 20000; ++i) { x = x * 0.999f + 0.001f * float(k & 255); k = k * 1664525u + 1013904223u; }
    gBurnSink = x;
  }
}
// Battery temperature in degrees C. The raw unit is not verified: values above 200 are taken as centi-degrees.
static float battC(int raw) { return raw < 0 ? -1000.f : (raw > 200 ? float(raw) / 100.f : float(raw)); }

static const char* kVoiceName[kVoiceModes] = {"off", "sine 220", "tone + noise", "bass 150 + 9.1k", "bursts"};

int main() {
  mkdirs();
  const uint32_t b0 = buttons();
  gClockReq = (b0 & BtnL) ? 333 : 444;
  const int rcClock = setClock(gClockReq, gClockReq == 444 ? 222 : 166);
  const int clock = getClock() > 0 ? getClock() : gClockReq;
  const std::string csvPath = std::string(dataDir()) + "/M1_log.csv";
  gCsv = std::fopen(csvPath.c_str(), "a");
  logLine("# ZERO-G M1 start: asked %d MHz rc=%d reported %d MHz bus %d probe %.3f s battery %d%%", gClockReq, rcClock, clock, getBus(),
          clockProbeSec(), batteryPct());
  logLine("# columns: row,t,blocks,late,load_ema,load_worst64,worst_ever,shed,tube,voice,predicted_pct,battery");
  const bool haveUi = uiInit();

  // ---- 2. boot self-test: 128 first, fall back to 256
  int frames = 128, err = 0;
  float worst = 0;
  uint32_t late = 0;
  bool ok = selfTest(128, &worst, &late, &err);
  logLine("SELFTEST,128,ok=%d,worst=%.3f,late=%u,err=%d", ok ? 1 : 0, worst, late, err);
  if (!ok) {
    frames = 256;
    ok = selfTest(256, &worst, &late, &err);
    logLine("SELFTEST,256,ok=%d,worst=%.3f,late=%u,err=%d", ok ? 1 : 0, worst, late, err);
  }
  const bool selfOk = ok;

  // ---- 3. cost of each Tube mode on this console
  CostJob cj{};
  {
    Thread t;
    if (threadStart(t, costLoop, &cj, 0, true) == 0) threadJoin(t);
  }
  auto bank = std::make_unique<CostBank>();
  for (int m = 0; m < kTubeModes; ++m) {
    float d = cj.pct[m + 1] - cj.pct[0];
    if (d < 0.3f) d = 0.3f;   // measurement noise floor
    const float at444 = d * float(clock) / 444.f;
    bank->setTubeCost(m, at444);
    logLine("TUBECOST,%s,delta_pct_at_%dMHz=%.2f,pct444=%.2f", tubeModeName(m), clock, d, at444);
  }

  // ---- 4. live
  Shared s;
  s.eng.reset(new Engine());
  s.eng->prepare(kSr, frames, clock);
  for (int m = 0; m < kTubeModes; ++m) s.eng->bank().setTubeCost(m, bank->tubeCost(m));
  int voice = VoiceToneNoise, tube = TmAdaa;
  bool texAll = true, chrAll = true, gov = true;
  configureFull(*s.eng, voice, tube, texAll, chrAll, gov);
  s.frames = frames;
  s.port = audioOpen(frames);
  Thread audio;
  bool playing = false;
  if (s.port >= 0 && threadStart(audio, audioLoop, &s, 0, true) == 0) playing = true;
  logLine("LIVE,frames=%d,clock=%d,port=%d,playing=%d,selftest=%d", frames, clock, s.port, playing ? 1 : 0, selfOk ? 1 : 0);

  bool soak = false, soakBurn = false;
  double soakT0 = 0, nextTherm = 0, nextProbe = 0, probeBase = 0;
  float soakStartC = -1000.f, soakMaxC = -1000.f;
  Thread burners[2];
  bool burnerOn[2] = {false, false};
  auto soakStop = [&](const char* why) {
    if (!soak) return;
    soak = false;
    gBurn = false;
    for (int i = 0; i < 2; ++i) if (burnerOn[i]) { threadJoin(burners[i]); burnerOn[i] = false; }
    gov = true;
    s.eng->post(P_GOV_ON, 1.f);
    logLine("SOAK_END,%.1f,%s,start_C=%.2f,max_C=%.2f", nowSec() - soakT0, why, soakStartC, soakMaxC);
  };
  uint32_t prev = buttons();
  const double t0 = nowSec();
  double nextLog = 1.0;
  char line[160];
  for (;;) {
    const uint32_t cur = buttons();
    const uint32_t press = cur & ~prev;
    prev = cur;
    if ((cur & BtnStart) && (cur & BtnSelect)) break;
    if (press & BtnCross) { tube = (tube + 1) % kTubeModes; s.eng->post(P_TUBE_MODE, float(tube)); }
    if (press & BtnCircle) { voice = (voice + 1) % kVoiceModes; s.eng->post(P_VOICE_MODE, float(voice)); }
    if (press & BtnSquare) { texAll = !texAll; for (int i = 0; i < tex::Rack::kSlots; ++i) s.eng->post(P_TEX_ON, texAll ? 1.f : 0.f, uint16_t(i)); }
    if (press & BtnTriangle) { chrAll = !chrAll; for (int i = 0; i < chr::CharRack::kSlots; ++i) s.eng->post(P_CHR_ON, chrAll ? 1.f : 0.f, uint16_t(i)); }
    if (press & BtnSelect && !(cur & BtnStart)) {   // thermal soak on/off
      if (soak) soakStop("user");
      else {
        soak = true; soakBurn = (cur & BtnL) != 0; soakT0 = nowSec();
        tube = TmOs4; voice = VoiceToneNoise; texAll = chrAll = true; gov = false;
        configureFull(*s.eng, voice, tube, true, true, false);
        gBurn = soakBurn;
        if (soakBurn) for (int i = 0; i < 2; ++i) burnerOn[i] = threadStart(burners[i], burnLoop, nullptr, i + 1, false) == 0;
        soakStartC = soakMaxC = battC(batteryTempRaw());
        probeBase = clockProbeSec();
        nextTherm = 0; nextProbe = 30.0;
        logLine("SOAK_START,%s,clock=%d,start_C=%.2f,probe_s=%.4f,battery=%d%%", soakBurn ? "audio+2 burners" : "audio only", clock, soakStartC, probeBase, batteryPct());
      }
    }
    if (press & BtnR) { gov = !gov; s.eng->post(P_GOV_ON, gov ? 1.f : 0.f); }

    const Stats& st = s.eng->stats();
    const double now = nowSec() - t0;
    GovEvent ge;
    while (s.eng->popGovEvent(ge))
      logLine("EVENT,%.2f,block=%u,step=%d,%s,load=%.3f", now, ge.block, int(ge.step), ge.dir > 0 ? "shed" : "restore", ge.load);
    if (now >= nextLog) {
      nextLog += 1.0;
      logLine("ROW,%.1f,%u,%u,%.3f,%.3f,%.3f,%u,%d,%d,%.1f,%d", now, st.blocks.load(), st.late.load(), st.ema.load(), st.worst.load(),
              st.worstEver.load(), st.shedLevel.load(), tube, voice, st.predictedPct.load(), batteryPct());
    }
    if (soak) {
      const double ts = nowSec() - soakT0;
      if (ts >= nextTherm) {
        nextTherm += 5.0;
        const int raw = batteryTempRaw();
        const float c = battC(raw);
        if (c > soakMaxC) soakMaxC = c;
        double probe = -1;
        if (ts >= nextProbe) { nextProbe += 30.0; probe = clockProbeSec(); }
        logLine("THERM,%.0f,raw=%d,C=%.2f,battery=%d%%,load_ema=%.3f,worst64=%.3f,late=%u,probe_s=%.4f,probe_vs_start=%.3f", ts, raw, c, batteryPct(),
                st.ema.load(), st.worst.load(), st.late.load(), probe, probe > 0 && probeBase > 0 ? probe / probeBase : -1.0);
        if (c > 48.f) soakStop("stopped: battery temperature above 48 C");
        else if (batteryPct() >= 0 && batteryPct() < 10) soakStop("stopped: battery below 10 percent");
        else if (ts > 900.0) soakStop("15 minutes done");
      }
    }
    if (haveUi) {
      uiBegin();
      std::snprintf(line, sizeof line, "ZERO-G M1   %d MHz   %d-frame blocks (%.2f ms)   self-test %s", clock, frames, 1000.0 * frames / kSr,
                    selfOk ? "ok" : "FELL BACK");
      uiText(20, 30, 0xFFFFFFFF, line);
      std::snprintf(line, sizeof line, "load now %.0f %%   worst of last 64 %.0f %%   worst ever %.0f %%   late %u", 100.0 * st.ema.load(),
                    100.0 * st.worst.load(), 100.0 * st.worstEver.load(), st.late.load());
      uiText(20, 70, 0xFFFFFFFF, line);
      uiBar(20, 85, 600, 16, st.ema.load(), st.ema.load() > 0.85f ? 0xFF3030FF : 0xFF40C040);
      std::snprintf(line, sizeof line, "predicted %.0f %%   shed %u module(s)   governor %s", st.predictedPct.load(), st.shedLevel.load(), gov ? "on" : "off");
      uiText(20, 130, 0xFFFFFFFF, line);
      std::snprintf(line, sizeof line, "Tube: %s%s   voice: %s   texture %s   character %s", tubeModeName(tube),
                    s.eng->bank().tubeMeasured(tube) ? "" : " (cost estimated)", kVoiceName[voice], texAll ? "on" : "off", chrAll ? "on" : "off");
      uiText(20, 170, 0xFFFFFFFF, line);
      std::snprintf(line, sizeof line, "battery %d %%   up %.0f s%s", batteryPct(), now, playing ? "" : "   AUDIO NOT RUNNING");
      uiText(20, 210, 0xFFFFFFFF, line);
      if (soak) {
        std::snprintf(line, sizeof line, "THERMAL SOAK %.0f s  battery temp %.1f C (start %.1f, max %.1f)  %s", nowSec() - soakT0, battC(batteryTempRaw()), soakStartC,
                      soakMaxC, soakBurn ? "audio + burners" : "audio only");
        uiText(20, 250, 0xFF40C0FF, line);
      }
      uiText(20, 480, 0xFFAAAAAA, "X tube mode   O voice   [] texture   /\\ character   R governor   Select soak (L+Select: +burners)   Start+Select quit");
      uiEnd();
    }
    sleepMs(33);
  }
  soakStop("quit");
  s.run = false;
  if (playing) threadJoin(audio);
  if (s.port >= 0) audioClose(s.port);
  logLine("# clean exit after %.1f s, blocks=%u late=%u worst_ever=%.3f", nowSec() - t0, s.eng->stats().blocks.load(), s.eng->stats().late.load(),
          s.eng->stats().worstEver.load());
  if (gCsv) std::fclose(gCsv);
  FILE* d = std::fopen((std::string(dataDir()) + "/M1_DONE.txt").c_str(), "w");
  if (d) { std::fputs("finished\n", d); std::fclose(d); }
#ifndef ZG_SUITE   // inside the ZERO-G Test Suite the screen and the process stay alive so the menu can come back
  uiShutdown();
  finish();
#endif
  return 0;
}
