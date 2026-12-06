// ZERO-G SUMMER: a summing mixer and final-polish app. It sums up to 8 stems (WAV files you copy to ux0:data/zerog_summer/in/, or a quick
// recording from the Vita's microphone) into one stereo WAV through: a never-transparent clip gain stage per stem, a switchable summing model,
// console feel, a passive-style EQ, a voicing curve, gentle dynamics, bus compressor, tape, width and a true-peak limiter with a loudness target.
// A text report, the settings and (optionally) a null file are written next to the result in ux0:data/zerog_summer/out/.
//
// HONEST STATUS: the signal code (include/zerog/summer*.h, clipstage, passiveeq, circuit, ...) is tested on a PC. This app is only syntax-checked:
// it has not been built with the VitaSDK or run on a Vita. Unknown until it runs: CPU cost of 8 stems with every stage on (the live preview shows
// its own load and counts under-runs), real-time behaviour of the preview, file speed on the memory card, the microphone (low quality: it is the
// phone-grade mic of the console, not an audio interface), and every screen layout. Component values in the circuit models are my own, not
// measurements of any hardware.
//
// Controls (like ZERO-G LAB): hold SELECT + left/right changes page; SELECT + START for 1 s quits. Up/down choose a row, left/right change it
// (R held = bigger steps), Square resets the row, Cross toggles / runs it.
#ifndef ZEROG_NO_STD_THREAD
#define ZEROG_NO_STD_THREAD 1   // no pthread_create on the Vita
#endif
#include <psp2/audioin.h>
#include <psp2/audioout.h>
#include <psp2/ctrl.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/rtc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <memory>
#include <string>
#include <vector>
#include <vita2d.h>
#include "../common/vitafs.h"
#include "zerog/dither.h"
#include "zerog/fastscroll.h"
#include "zerog/palette.h"
#include "zerog/summerchain.h"
#include "zerog/summerio.h"
#include "zerog/summerrender.h"
#include "zerog/thirdoct.h"

namespace pal = zerog::pal;
namespace ch = zerog::chain;
namespace rn = zerog::render;
namespace sio = zerog::sio;

static const char* kRoot = "ux0:data/zerog_summer";
static const char* kIn = "ux0:data/zerog_summer/in";
static const char* kOut = "ux0:data/zerog_summer/out";
static const char* kCfg = "ux0:data/zerog_summer/settings.txt";
static vita2d_pgf* gFont = nullptr;
static uint64_t nowUs() { return sceKernelGetProcessTimeWide(); }
static void text(float x, float y, uint32_t c, float s, const char* t) { vita2d_pgf_draw_text(gFont, x, y, c, s, t); }

// ---- file access on the Vita (sceIo) ------------------------------------------------------------------------------------------------
struct VitaRead : sio::RawRead {
  SceUID fd = -1; uint64_t sz = 0;
  bool open(const char* p) override { close(); fd = sceIoOpen(p, SCE_O_RDONLY, 0); if (fd < 0) return false; const SceOff e = sceIoLseek(fd, 0, SCE_SEEK_END); if (e < 0) { close(); return false; } sz = uint64_t(e); sceIoLseek(fd, 0, SCE_SEEK_SET); return true; }
  int read(void* d, size_t n) override { return fd < 0 ? -1 : sceIoRead(fd, d, n); }
  bool seek(uint64_t p) override { return fd >= 0 && sceIoLseek(fd, SceOff(p), SCE_SEEK_SET) >= 0; }
  uint64_t size() const override { return sz; }
  void close() override { if (fd >= 0) sceIoClose(fd); fd = -1; }
  ~VitaRead() { close(); }
};
struct VitaWrite : sio::RawWrite {
  SceUID fd = -1;
  bool open(const char* p) override { fd = sceIoOpen(p, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777); return fd >= 0; }
  bool write(const void* s, size_t n) override { if (fd < 0) return false; const char* c = static_cast<const char*>(s); while (n > 0) { const int w = sceIoWrite(fd, c, n > 65536 ? 65536 : n); if (w <= 0) return false; c += w; n -= size_t(w); } return true; }
  bool close() override { if (fd < 0) return true; const int r = sceIoClose(fd); fd = -1; return r >= 0; }
  bool rename(const char* a, const char* b) override { sceIoRemove(b); return sceIoRename(a, b) >= 0; }
  void remove(const char* p) override { sceIoRemove(p); }
};

// ---- the project model --------------------------------------------------------------------------------------------------------------
static ch::Settings gS, gDefS; static ch::StemSettings gSt[ch::kMaxStems], gDefSt[ch::kMaxStems];
static std::vector<std::string> gFiles; static std::vector<int> gPick;     // gPick[i] = index into gFiles of stem slot i
static std::string gMsg; static float gMsgT = 0.f; static double gCompareDb = 0.0; static bool gMatch = false, gHaveCompare = false;
static bool gMeasureRef = false, gMakeNull = false;
static void say(const std::string& m) { gMsg = m; gMsgT = 6.f; }

static void rescan() {
  gFiles.clear(); std::vector<zgfs::DirEntry> es; zgfs::listDir(kIn, es);
  for (const auto& e : es) { if (e.dir) continue; std::string n = e.name; std::string l; for (char c : n) l += char(c >= 'A' && c <= 'Z' ? c + 32 : c); if (l.size() > 4 && l.compare(l.size() - 4, 4, ".wav") == 0) gFiles.push_back(n); }
  std::sort(gFiles.begin(), gFiles.end());
  std::vector<int> keep; for (int i : gPick) if (i >= 0 && i < int(gFiles.size())) keep.push_back(i); gPick = keep;
}
static std::string stamp() { SceDateTime t; sceRtcGetCurrentClockLocalTime(&t); char b[40]; snprintf(b, sizeof b, "%04d%02d%02d_%02d%02d%02d", t.year, t.month, t.day, t.hour, t.minute, t.second); return b; }
static void saveCfg() { zgfs::mkdirs(kRoot); std::vector<ch::StemSettings> v(gSt, gSt + std::max<size_t>(1, gPick.size())); say(zgfs::writeText(kCfg, rn::saveSettings(gS, v)) ? "settings saved" : "COULD NOT SAVE settings.txt"); }
static void loadCfg(bool quiet) {
  std::string t; if (!zgfs::readAll(kCfg, t, 256 * 1024)) { if (!quiet) say("no saved settings yet"); return; }
  ch::Settings s = gS; std::vector<ch::StemSettings> v; if (!rn::loadSettings(t, s, v)) { if (!quiet) say("settings.txt is not valid; nothing changed"); return; }
  gS = s; for (size_t i = 0; i < v.size() && i < size_t(ch::kMaxStems); ++i) gSt[i] = v[i]; if (!quiet) say("settings loaded");
}

// ---- parameter rows -----------------------------------------------------------------------------------------------------------------
enum K { kBool, kInt, kU32, kFloat, kDouble, kEnum, kIdx, kAction };
struct Row { const char* label; K k; void* p; float lo, hi, st; const char* const* nm; int nn; const double* tbl; const char* unit; int act; };
static std::vector<Row> gRows;
static void rBool(const char* l, bool& v) { gRows.push_back({l, kBool, &v, 0, 1, 1, nullptr, 0, nullptr, "", 0}); }
static void rInt(const char* l, int& v, int lo, int hi, const char* unit = "") { gRows.push_back({l, kInt, &v, float(lo), float(hi), 1, nullptr, 0, nullptr, unit, 0}); }
static void rU32(const char* l, uint32_t& v) { gRows.push_back({l, kU32, &v, 1, 99999, 1, nullptr, 0, nullptr, "", 0}); }
static void rF(const char* l, float& v, float lo, float hi, float st, const char* unit = "") { gRows.push_back({l, kFloat, &v, lo, hi, st, nullptr, 0, nullptr, unit, 0}); }
static void rD(const char* l, double& v, float lo, float hi, float st, const char* unit = "") { gRows.push_back({l, kDouble, &v, lo, hi, st, nullptr, 0, nullptr, unit, 0}); }
template <class E> static void rEnum(const char* l, E& v, const char* const* nm, int n) { static_assert(sizeof(E) == sizeof(int), "enum must be int sized"); gRows.push_back({l, kEnum, &v, 0, float(n - 1), 1, nm, n, nullptr, "", 0}); }
static void rNames(const char* l, int& v, const char* const* nm, int n) { gRows.push_back({l, kEnum, &v, 0, float(n - 1), 1, nm, n, nullptr, "", 0}); }
static void rIdx(const char* l, int& v, const double* tbl, int n, const char* unit) { gRows.push_back({l, kIdx, &v, 0, float(n - 1), 1, nullptr, n, tbl, unit, 0}); }
static void rAct(const char* l, int id) { gRows.push_back({l, kAction, nullptr, 0, 0, 0, nullptr, 0, nullptr, "", id}); }

static const char* kFlavours[3] = {"Op-amp", "Transformer", "Tube"}; static const char* kDepthNames[3] = {"Subtle", "Medium", "Strong"};
static const char* kBusModes[3] = {"Digital (ideal)", "Passive voltage sum", "Virtual earth sum"}; static const char* kMakeups[2] = {"Clean", "Tube"};
static const char* kFormats[3] = {"16-bit", "24-bit", "32-bit float"}; static const char* kSpeeds[2] = {"15 ips", "30 ips"}; static const char* kCharacters[3] = {"Glue", "Punch", "Squash"};
static const char* kZLab[4] = {"0 ohm", "50 ohm", "150 ohm", "600 ohm"}; static const char* kSumLab[4] = {"1 k", "4.7 k", "10 k", "47 k"}; static const char* kLoadLab[4] = {"10 k", "47 k", "100 k", "1 M"};
static const char* kTolLab[4] = {"0 %", "0.1 %", "0.5 %", "1 %"}; static const char* kCoupLab[4] = {"none", "1 M", "470 k", "100 k"};
static const char* kIronCorners[3] = {"40 Hz", "80 Hz", "160 Hz"};

enum Page { kStems, kSumming, kFeel, kEq, kBus, kFinish, kMeters, kRender, kPages };
static const char* kPageNames[kPages] = {"Stems", "Summing", "Feel", "EQ", "Bus", "Finish", "Meters", "Render"};
enum Act { aSave = 1, aLoad, aResetAll, aRescan, aAutoAlign };
static int gStemSel = 0, gStemView = 0, gEqSet = 0;

static void buildRows(int page) {
  gRows.clear(); const int n = int(gPick.size());
  switch (page) {
    case kStems:
      if (gStemView == 1 && n > 0) {
        ch::StemSettings& s = gSt[gStemSel];
        rEnum("Clip stage", s.flavour, kFlavours, 3); rEnum("Depth", s.depth, kDepthNames, 3); rF("Clip gain", s.clipGainDb, -24.f, 24.f, 0.5f, " dB"); rF("Trim", s.trimDb, -24.f, 12.f, 0.5f, " dB");
        rF("Pan / balance", s.pan, -1.f, 1.f, 0.05f); rBool("Polarity flip", s.polarity); rBool("Mute", s.mute); rBool("Solo", s.solo); rF("Mono below", s.monoBelowHz, 0.f, 400.f, 10.f, " Hz (0 = off)"); rInt("Delay", s.delaySamples, -ch::kMaxDelay, ch::kMaxDelay, " samples");
        if (gStemSel > 0) rAct("Auto-align to stem 1", aAutoAlign);
      }
      rAct("Rescan the in folder", aRescan); break;
    case kSumming:
      rEnum("Summing model", gS.busMode, kBusModes, 3); rNames("Source impedance", gS.busParams.sourceZ, kZLab, 4); rNames("Summing resistor", gS.busParams.sumR, kSumLab, 4); rNames("Bus load", gS.busParams.load, kLoadLab, 4);
      rNames("Resistor tolerance", gS.busParams.tolerance, kTolLab, 4); rNames("L/R bus coupling", gS.busParams.couple, kCoupLab, 4); rU32("Tolerance pattern seed", gS.busParams.seed);
      rD("Calibration level (your stems' 0 VU)", gS.calLevelDbfs, -30.f, -6.f, 1.f, " dBFS"); rBool("Reference (no colour, plain sum)", gS.reference); rF("Amount (colour vs reference)", gS.amount, 0.f, 1.f, 0.05f); break;
    case kFeel:
      rBool("Console iron", gS.iron); rNames("  iron corner", gS.ironCorner, kIronCorners, 3); rF("  iron amount", gS.ironAmount, 0.f, 1.f, 0.05f);
      rBool("Console tube", gS.tube); rInt("  tube colour", gS.tubeColor, 0, 3); rF("  tube amount", gS.tubeAmount, 0.f, 1.f, 0.05f);
      rBool("Voicing curve", gS.voicingOn); rF("  amount", gS.voicing.amount, 0.f, 1.f, 0.05f); rF("  low trim", gS.voicing.lowDb, -6.f, 6.f, 0.5f, " dB"); rF("  mid trim", gS.voicing.midDb, -6.f, 6.f, 0.5f, " dB"); rF("  high trim", gS.voicing.highDb, -6.f, 6.f, 0.5f, " dB");
      rBool("  applies to mid", gS.voicing.onMid); rBool("  applies to side", gS.voicing.onSide); break;
    case kEq: {
      rBool("Passive EQ", gS.eqOn); rBool("Mid/side mode", gS.eq.midSide); rEnum("Make-up gain", gS.eq.makeup, kMakeups, 2);
      rInt("Editing set (0 = L/R or mid, 1 = side)", gEqSet, 0, 1); zerog::eq::Set& e = gEqSet ? gS.eq.b : gS.eq.a; using namespace zerog::eq;
      rIdx("Low boost", e.lowBoost, kDepthDb, kDepths, " dB"); rIdx("Low attenuate", e.lowAtten, kDepthDb, kDepths, " dB"); rIdx("Low corner", e.lowCorner, kLowCornerHz, kLowCorners, " Hz");
      rIdx("Bell A freq", e.aFreq, kBellAHz, kBellAFreqs, " Hz"); rIdx("Bell A Q", e.aBw, kBellQ, kBellQs, ""); rIdx("Bell A boost", e.aBoost, kDepthDb, kDepths, " dB"); rIdx("Bell A cut", e.aCut, kDepthDb, kDepths, " dB");
      rIdx("Bell B freq", e.bFreq, kBellBHz, kBellBFreqs, " Hz"); rIdx("Bell B Q", e.bBw, kBellQ, kBellQs, ""); rIdx("Bell B boost", e.bBoost, kDepthDb, kDepths, " dB"); rIdx("Bell B cut", e.bCut, kDepthDb, kDepths, " dB");
      rIdx("High boost", e.hiBoost, kDepthDb, kDepths, " dB"); rIdx("High boost corner", e.hiBoostCorner, kHiBoostHz, kHiBoostCorners, " Hz"); rIdx("High attenuate", e.hiAtten, kDepthDb, kDepths, " dB"); rIdx("High atten corner", e.hiAttenCorner, kHiAttenHz, kHiAttenCorners, " Hz");
      rIdx("High-pass", e.hpf, kHpfHz, kHpfs, " Hz (0 = off)"); rIdx("Low-pass", e.lpf, kLpfHz, kLpfs, " Hz (0 = off)"); break; }
    case kBus:
      rBool("3-band dynamics", gS.dynOn); rF("  amount", gS.dynAmount, 0.f, 1.f, 0.05f);
      rBool("Bus compressor", gS.compOn); rNames("  character", gS.compCharacter, kCharacters, 3); rF("  amount", gS.compAmount, 0.f, 1.f, 0.05f);
      rBool("Tape", gS.tapeOn); rNames("  speed", gS.tapeSpeed, kSpeeds, 2); rF("  amount", gS.tapeAmount, 0.f, 1.f, 0.05f);
      rBool("Mid-band width", gS.widthOn); rF("  width", gS.width, 0.f, 2.f, 0.05f); rF("  from", gS.widthLoHz, 100.f, 2000.f, 50.f, " Hz"); rF("  to", gS.widthHiHz, 2000.f, 16000.f, 500.f, " Hz"); rF("Master mono below", gS.masterMonoBelowHz, 0.f, 400.f, 10.f, " Hz (0 = off)"); break;
    case kFinish:
      rBool("Limiter (true-peak)", gS.limiterOn); rF("Ceiling", gS.ceilingDb, -6.f, 0.f, 0.1f, " dBTP"); rD("Loudness target", gS.targetLufs, -30.f, 0.f, 0.5f, " LUFS");
      rEnum("Format", gS.format, kFormats, 3); rBool("Dither (16-bit)", gS.dither); rBool("Also measure Reference (equal-loudness A/B)", gMeasureRef); rBool("Write a null file", gMakeNull);
      rAct("Save settings", aSave); rAct("Load settings", aLoad); rAct("Reset everything", aResetAll); break;
    default: break;
  }
}

static const void* defaultOf(const void* p) {
  const char* c = static_cast<const char*>(p);
  if (c >= reinterpret_cast<const char*>(&gS) && c < reinterpret_cast<const char*>(&gS) + sizeof gS) return reinterpret_cast<const char*>(&gDefS) + (c - reinterpret_cast<const char*>(&gS));
  if (c >= reinterpret_cast<const char*>(gSt) && c < reinterpret_cast<const char*>(gSt) + sizeof gSt) return reinterpret_cast<const char*>(gDefSt) + (c - reinterpret_cast<const char*>(gSt));
  return nullptr;
}
static void rowText(const Row& r, char* b, size_t cap) {
  switch (r.k) {
    case kBool: snprintf(b, cap, "%s", *static_cast<bool*>(r.p) ? "on" : "off"); break;
    case kInt: snprintf(b, cap, "%d%s", *static_cast<int*>(r.p), r.unit); break;
    case kU32: snprintf(b, cap, "%u", unsigned(*static_cast<uint32_t*>(r.p))); break;
    case kFloat: snprintf(b, cap, r.st < 0.1f ? "%.2f%s" : "%.1f%s", double(*static_cast<float*>(r.p)), r.unit); break;
    case kDouble: snprintf(b, cap, "%.1f%s", *static_cast<double*>(r.p), r.unit); break;
    case kEnum: { int v; memcpy(&v, r.p, sizeof v); v = std::max(0, std::min(r.nn - 1, v)); snprintf(b, cap, "%s", r.nm[v]); break; }
    case kIdx: { const int v = std::max(0, std::min(r.nn - 1, *static_cast<int*>(r.p))); snprintf(b, cap, "%d: %g%s", v, r.tbl[v], r.unit); break; }
    default: snprintf(b, cap, "press Cross"); break;
  }
}
static void rowAdjust(const Row& r, int dir, bool big) {
  const float m = big ? 5.f : 1.f;
  switch (r.k) {
    case kBool: *static_cast<bool*>(r.p) = !*static_cast<bool*>(r.p); break;
    case kInt: case kIdx: { int& v = *static_cast<int*>(r.p); v = int(std::max(r.lo, std::min(r.hi, float(v) + float(dir) * m))); break; }
    case kU32: { uint32_t& v = *static_cast<uint32_t*>(r.p); const int64_t nv = int64_t(v) + int64_t(dir) * (big ? 100 : 1); v = uint32_t(std::max<int64_t>(1, std::min<int64_t>(99999, nv))); break; }
    case kFloat: { float& v = *static_cast<float*>(r.p); v = std::max(r.lo, std::min(r.hi, std::floor(v / r.st + 0.5f) * r.st + float(dir) * r.st * m)); break; }
    case kDouble: { double& v = *static_cast<double*>(r.p); v = std::max(double(r.lo), std::min(double(r.hi), std::floor(v / double(r.st) + 0.5) * double(r.st) + double(dir) * double(r.st) * double(m))); break; }
    case kEnum: { int v; memcpy(&v, r.p, sizeof v); v = std::max(0, std::min(r.nn - 1, v + dir)); memcpy(r.p, &v, sizeof v); break; }
    default: break;
  }
}
static void rowReset(const Row& r) {
  const void* d = defaultOf(r.p); if (!d || r.k == kAction) return;
  switch (r.k) { case kBool: memcpy(r.p, d, sizeof(bool)); break; case kFloat: memcpy(r.p, d, sizeof(float)); break; case kDouble: memcpy(r.p, d, sizeof(double)); break; case kU32: memcpy(r.p, d, sizeof(uint32_t)); break; default: memcpy(r.p, d, sizeof(int)); break; }
}

// ---- live preview (worker thread, 16-bit port, cheap settings) ------------------------------------------------------------------------
struct LiveRig {
  std::vector<std::unique_ptr<VitaRead>> rd; std::vector<std::unique_ptr<sio::WavFileSource>> src; std::vector<rn::StemReader> rdr; std::unique_ptr<ch::Chain> chain; size_t len = 0; int n = 0;
};
static LiveRig* gRig = nullptr; static SceUID gLiveTh = -1, gMtx = -1;
static volatile int gRun = 0, gPlaying = 0, gRestart = 0, gErr = 0, gGen = 0, gUnder = 0, gPos = 0, gLen = 0;
static volatile float gThird[zerog::third::kBands], gStemDb[ch::kMaxStems], gMom = -120.f, gShort = -120.f, gCorr = 1.f, gPeak = -120.f, gCpu = 0.f;
static ch::Settings gPend; static ch::StemSettings gPendSt[ch::kMaxStems]; static bool gPendMatch = false; static double gPendCompare = 0.0;

static void liveApply() {
  if (gMtx < 0) return;
  sceKernelLockMutex(gMtx, 1, NULL); gPend = gS; for (int i = 0; i < ch::kMaxStems; ++i) gPendSt[i] = gSt[i]; gPendMatch = gMatch && gHaveCompare; gPendCompare = gCompareDb; ++gGen; sceKernelUnlockMutex(gMtx, 1);
}
static int liveThread(SceSize, void*) {
  LiveRig& R = *gRig; const int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, 256, 48000, SCE_AUDIO_OUT_MODE_STEREO);
  if (port < 0) { gErr = port; gRun = 0; return 0; }
  int vol[2] = {SCE_AUDIO_VOLUME_0DB, SCE_AUDIO_VOLUME_0DB}; sceAudioOutSetVolume(port, (SceAudioOutChannelFlag)(SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH), vol);
  const int n = R.n; static float bl[ch::kMaxStems][256], br[ch::kMaxStems][256]; float oL[256], oR[256], inter[512]; int16_t pcm[512];
  zerog::dither::Tpdf dith(7u); zerog::loud::Meter meter; meter.prepare(48000.0); zerog::third::Analyzer ana; ana.prepare(48000.0);
  double ms[ch::kMaxStems] = {0}, cLL = 1e-9, cRR = 1e-9, cLR = 0; float peak = 0.f, cpu = 0.f; int seen = -1; bool match = false; double cmp = 0.0; size_t pos = 0;
  while (gRun) {
    if (seen != gGen) {
      sceKernelLockMutex(gMtx, 1, NULL); const ch::Settings s = gPend; ch::StemSettings st[ch::kMaxStems]; for (int i = 0; i < ch::kMaxStems; ++i) st[i] = gPendSt[i]; match = gPendMatch; cmp = gPendCompare; seen = gGen; sceKernelUnlockMutex(gMtx, 1);
      R.chain->set(s); for (int i = 0; i < n; ++i) R.chain->setStem(i, st[i]);
    }
    if (gRestart) { for (auto& r : R.rdr) r.rewind(); R.chain->reset(); meter.reset(); pos = 0; gRestart = 0; }
    if (!gPlaying) { memset(pcm, 0, sizeof pcm); sceAudioOutOutput(port, pcm); continue; }
    const uint64_t t0 = nowUs(); const float* pl[ch::kMaxStems]; const float* pr[ch::kMaxStems];
    for (int i = 0; i < n; ++i) { R.rdr[size_t(i)].read(bl[i], br[i], 256); pl[i] = bl[i]; pr[i] = br[i]; double e = 0; for (int k = 0; k < 256; ++k) e += 0.5 * (double(bl[i][k]) * bl[i][k] + double(br[i][k]) * br[i][k]); ms[i] += 0.0053 * (e / 256.0 - ms[i]); gStemDb[i] = float(10.0 * log10(ms[i] + 1e-12)); }
    R.chain->process(pl, pr, 256, oL, oR);
    if (match) { const float g = float(pow(10.0, cmp / 20.0)); for (int k = 0; k < 256; ++k) { oL[k] *= g; oR[k] *= g; } }
    float pk = 0.f; for (int k = 0; k < 256; ++k) { inter[2 * k] = oL[k]; inter[2 * k + 1] = oR[k]; pk = std::max(pk, std::max(fabsf(oL[k]), fabsf(oR[k]))); cLL += double(oL[k]) * oL[k]; cRR += double(oR[k]) * oR[k]; cLR += double(oL[k]) * oR[k]; }
    cLL *= 0.995; cRR *= 0.995; cLR *= 0.995; gCorr = float(cLR / sqrt(cLL * cRR + 1e-18)); peak = std::max(pk, peak * 0.97f); gPeak = peak > 1e-6f ? 20.f * log10f(peak) : -120.f;
    meter.feed(oL, oR, 256); gMom = float(meter.momentary()); gShort = float(meter.shortTerm()); ana.feed(oL, oR, 256); float db[zerog::third::kBands]; ana.read(db); for (int b = 0; b < zerog::third::kBands; ++b) gThird[b] = db[b];
    dith.toInt16(inter, pcm, 512);
    const uint64_t t1 = nowUs(); const float load = float(t1 - t0) / 5333.f; cpu += 0.05f * (load - cpu); gCpu = cpu; if (load > 1.f) ++gUnder;
    pos += 256; gPos = int(pos); if (pos >= R.len) { for (auto& r : R.rdr) r.rewind(); R.chain->reset(); meter.reset(); pos = 0; }
    sceAudioOutOutput(port, pcm);
  }
  sceAudioOutReleasePort(port); return 0;
}
static SceUID gEqTh = -1; static volatile int gEqRun = 0;
// Designs passive-EQ changes off the audio thread (the audio thread only installs finished designs). One thread, every ~3 ms.
static int eqThread(SceSize, void*) { while (gEqRun) { LiveRig* r = gRig; if (r && r->chain) r->chain->pumpEq(); sceKernelDelayThread(3000); } return 0; }
static void eqStop() { gEqRun = 0; if (gEqTh >= 0) { sceKernelWaitThreadEnd(gEqTh, NULL, NULL); sceKernelDeleteThread(gEqTh); gEqTh = -1; } }
static void liveStop() {
  eqStop(); gRun = 0; gPlaying = 0; if (gLiveTh >= 0) { sceKernelWaitThreadEnd(gLiveTh, NULL, NULL); sceKernelDeleteThread(gLiveTh); gLiveTh = -1; }
  delete gRig; gRig = nullptr;
}
static bool liveStart() {
  liveStop(); const int n = int(gPick.size()); if (n == 0) { say("pick at least one stem first"); return false; }
  if (gMtx < 0) gMtx = sceKernelCreateMutex("zg_summer_mx", 0, 0, NULL);
  gRig = new LiveRig(); LiveRig& R = *gRig; R.n = n; R.rdr.resize(size_t(n));
  for (int i = 0; i < n; ++i) {
    R.rd.emplace_back(new VitaRead()); R.src.emplace_back(new sio::WavFileSource(R.rd.back().get())); const std::string path = std::string(kIn) + "/" + gFiles[size_t(gPick[size_t(i)])];
    if (!R.src.back()->open(path.c_str())) { say(gFiles[size_t(gPick[size_t(i)])] + ": " + R.src.back()->error()); delete gRig; gRig = nullptr; return false; }
    gSt[i].monoSource = R.src.back()->channels() == 1;
    if (!R.rdr[size_t(i)].init(R.src.back().get(), 48000, gSt[i].delaySamples, 256)) { say("could not start reading a stem"); delete gRig; gRig = nullptr; return false; }
    R.len = std::max(R.len, R.rdr[size_t(i)].length());
  }
  if (R.len == 0) { say("the stems are empty"); delete gRig; gRig = nullptr; return false; }
  R.chain.reset(new ch::Chain()); R.chain->prepare(48000.0, n, false, 1); gLen = int(R.len); gUnder = 0; gPos = 0; gErr = 0; gGen = 0; liveApply(); gRestart = 0; gRun = 1; gPlaying = 1;
  gLiveTh = sceKernelCreateThread("zg_summer_live", liveThread, 0x10000100, 0x20000, 0, 0, NULL);
  if (gLiveTh < 0) { gRun = 0; delete gRig; gRig = nullptr; say("could not start the preview thread"); return false; }
  gEqRun = 1; gEqTh = sceKernelCreateThread("zg_summer_eq", eqThread, 0x10000180, 0x8000, 0, 0, NULL);
  if (gEqTh < 0) { gEqRun = 0; sceKernelDeleteThread(gLiveTh); gLiveTh = -1; gRun = 0; delete gRig; gRig = nullptr; say("could not start the EQ helper thread"); return false; }
  sceKernelStartThread(gEqTh, 0, NULL);
  sceKernelStartThread(gLiveTh, 0, NULL); return true;
}

// ---- microphone recording (low quality: the console's own mic) ------------------------------------------------------------------------
static std::vector<int16_t> gRec; static volatile int gRecRun = 0, gRecErr = 0; static volatile int gRecN = 0; static SceUID gRecTh = -1; static const size_t kRecMax = 48000u * 120u;
static int recThread(SceSize, void*) {
  const int port = sceAudioInOpenPort(SCE_AUDIO_IN_PORT_TYPE_RAW, 768, 48000, SCE_AUDIO_IN_PARAM_FORMAT_S16_MONO);
  if (port < 0) { gRecErr = port; gRecRun = 0; return 0; }
  static int16_t buf[768];
  while (gRecRun && gRec.size() + 768 <= kRecMax) { const int r = sceAudioInInput(port, buf); if (r < 0) { gRecErr = r; break; } gRec.insert(gRec.end(), buf, buf + 768); gRecN = int(gRec.size()); }
  sceAudioInReleasePort(port); gRecRun = 0; return 0;
}
static void rescan();
static void recToggle() {
  if (!gRecRun) {
    if (gRecTh >= 0) { sceKernelWaitThreadEnd(gRecTh, NULL, NULL); sceKernelDeleteThread(gRecTh); gRecTh = -1; }
    gRec.clear(); gRec.reserve(kRecMax); gRecN = 0; gRecErr = 0; gRecRun = 1; gRecTh = sceKernelCreateThread("zg_summer_rec", recThread, 0x10000100, 0x10000, 0, 0, NULL);
    if (gRecTh < 0) { gRecRun = 0; say("could not start recording"); return; } sceKernelStartThread(gRecTh, 0, NULL); return;
  }
  gRecRun = 0; sceKernelWaitThreadEnd(gRecTh, NULL, NULL); sceKernelDeleteThread(gRecTh); gRecTh = -1;
  if (gRec.size() < 4800) { say("recording too short, not saved"); return; }
  zgfs::mkdirs(kIn); VitaWrite w; const std::string fin = std::string(kIn) + "/mic_" + stamp() + ".wav"; sio::AtomicSink sink(&w, fin);
  const auto h = zerog::wav::makeHeader(zerog::wav::Fmt::Pcm16, 48000, 1, gRec.size());
  const bool ok = !h.empty() && sink.write(h.data(), h.size()) && sink.write(reinterpret_cast<const uint8_t*>(gRec.data()), gRec.size() * 2) && sink.commit();
  if (!ok) { sink.abort(); }
  say(ok ? "saved " + fin.substr(fin.rfind('/') + 1) + " (low-quality mic recording)" : "COULD NOT SAVE the recording"); gRec.clear(); gRec.shrink_to_fit(); rescan();
}

// ---- render ---------------------------------------------------------------------------------------------------------------------------
struct RenderRig {
  std::vector<std::unique_ptr<VitaRead>> rd; std::vector<std::unique_ptr<sio::WavFileSource>> src; VitaWrite wOut, wNull; std::unique_ptr<sio::AtomicSink> sOut, sNull; rn::Renderer rend; std::string name; uint64_t t0 = 0; bool finished = false;
};
static RenderRig* gRR = nullptr; static std::vector<std::string> gReportLines; static std::string gRenderState;
static void splitLines(const std::string& t) { gReportLines.clear(); size_t a = 0; while (a < t.size()) { size_t e = t.find('\n', a); if (e == std::string::npos) e = t.size(); std::string l = t.substr(a, e - a); while (l.size() > 118) { gReportLines.push_back(l.substr(0, 118)); l = "    " + l.substr(118); } gReportLines.push_back(l); a = e + 1; } }
static void renderFree() { delete gRR; gRR = nullptr; }
static bool renderStart() {
  liveStop(); renderFree(); const int n = int(gPick.size()); if (n == 0) { say("pick at least one stem first"); return false; }
  zgfs::mkdirs(kOut); gRR = new RenderRig(); RenderRig& R = *gRR; std::vector<rn::Source*> srcs; std::vector<uint32_t> rates; std::vector<ch::StemSettings> ss;
  for (int i = 0; i < n; ++i) {
    R.rd.emplace_back(new VitaRead()); R.src.emplace_back(new sio::WavFileSource(R.rd.back().get())); const std::string path = std::string(kIn) + "/" + gFiles[size_t(gPick[size_t(i)])];
    if (!R.src.back()->open(path.c_str())) { say(gFiles[size_t(gPick[size_t(i)])] + ": " + R.src.back()->error()); renderFree(); return false; }
    srcs.push_back(R.src.back().get()); rates.push_back(R.src.back()->rate()); ss.push_back(gSt[i]);
  }
  R.name = "mix_" + stamp(); R.sOut.reset(new sio::AtomicSink(&R.wOut, std::string(kOut) + "/" + R.name + ".wav"));
  if (gMakeNull) R.sNull.reset(new sio::AtomicSink(&R.wNull, std::string(kOut) + "/" + R.name + "_null.wav"));
  rn::Options o; o.projectRate = rn::chooseProjectRate(rates); o.oversample = 4; o.measureReference = gMeasureRef; o.title = R.name;
  if (!R.rend.begin(srcs, ss, gS, R.sOut.get(), R.sNull.get(), o)) { say("render could not start: " + R.rend.error()); renderFree(); return false; }
  R.t0 = nowUs(); gReportLines.clear(); gRenderState = "rendering"; return true;
}
static void renderPump(float budgetSec) {
  if (!gRR) { return; }
  RenderRig& R = *gRR; if (R.finished) { return; }
  sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND); sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_OLED_OFF);
  const uint64_t end = nowUs() + uint64_t(budgetSec * 1e6f); while (R.rend.state() == rn::State::Running && nowUs() < end) R.rend.step();
  if (R.rend.state() == rn::State::Running) return;
  R.finished = true;
  if (R.rend.state() == rn::State::Done) {
    const std::string base = std::string(kOut) + "/" + R.name; zgfs::writeText((base + ".report.txt").c_str(), R.rend.report());
    std::vector<ch::StemSettings> v(gSt, gSt + gPick.size()); zgfs::writeText((base + ".settings.txt").c_str(), rn::saveSettings(gS, v));
    if (R.rend.compareAvailable()) { gCompareDb = R.rend.compareGainDb(); gHaveCompare = true; liveApply(); }
    splitLines(R.rend.report()); gRenderState = "done: " + R.name + ".wav"; say("saved " + R.name + ".wav, .report.txt and .settings.txt");
  } else { gRenderState = R.rend.state() == rn::State::Cancelled ? "cancelled; no file was kept" : "FAILED: " + R.rend.error() + " (no partial file kept)"; gReportLines.clear(); gReportLines.push_back(gRenderState); }
}

// ---- auto-align (cross-correlation of the first 10 s against stem 1) ---------------------------------------------------------------------
static bool loadHead(int slot, std::vector<float>& mono) {
  VitaRead io; sio::WavFileSource src(&io); const std::string path = std::string(kIn) + "/" + gFiles[size_t(gPick[size_t(slot)])]; if (!src.open(path.c_str())) return false;
  rn::StemReader rd; if (!rd.init(&src, 48000, 0, 4096)) return false; const size_t n = std::min<size_t>(48000u * 10u, rd.length()); mono.assign(n, 0.f); std::vector<float> l(4096), r(4096);
  for (size_t a = 0; a < n; a += 4096) { const size_t m = std::min<size_t>(4096, n - a); rd.read(l.data(), r.data(), m); for (size_t i = 0; i < m; ++i) mono[a + i] = 0.5f * (l[i] + r[i]); }
  return true;
}
static void autoAlign(int k) {
  std::vector<float> a, b; if (k <= 0 || !loadHead(0, a) || !loadHead(k, b)) { say("could not read the stems to align"); return; }
  const size_t n = std::min(a.size(), b.size()); double conf = 0; const int d = ch::estimateOffset(a.data(), b.data(), n, ch::kMaxDelay, &conf);
  char m[128]; if (d == ch::kNoOffset) { snprintf(m, sizeof m, "no confident offset (best match %.2f); delay unchanged", conf); say(m); return; }
  gSt[k].delaySamples = std::max(-ch::kMaxDelay, std::min(ch::kMaxDelay, -d)); snprintf(m, sizeof m, "stem %d lags stem 1 by %d samples (match %.2f): delay set to %d", k + 1, d, conf, gSt[k].delaySamples); say(m);
}

// ---- drawing --------------------------------------------------------------------------------------------------------------------------
static int gCur[kPages] = {0}, gScroll[kPages] = {0}, gFileCur = 0, gRepScroll = 0;
static void bar(float x, float y, float w, float h, float frac, uint32_t col) { vita2d_draw_rectangle(x, y, w, h, pal::recess); vita2d_draw_rectangle(x, y, w * std::max(0.f, std::min(1.f, frac)), h, col); }
static void header(int page) {
  text(24, 30, pal::rubellite, 1.0f, "ZERO-G SUMMER"); float x = 250.f;
  for (int i = 0; i < kPages; ++i) { text(x, 30, i == page ? pal::moonstone : pal::dim, i == page ? 0.85f : 0.7f, kPageNames[i]); x += 84.f; }
  vita2d_draw_rectangle(24, 40, 912, 1, pal::dim);
}
static void drawRowList(int page, int cur, int scroll) {
  const int vis = 14; char v[96];
  for (int i = 0; i < vis && scroll + i < int(gRows.size()); ++i) {
    const Row& r = gRows[size_t(scroll + i)]; const float y = 76.f + float(i) * 30.f; const bool sel = scroll + i == cur;
    if (sel) vita2d_draw_rectangle(24, y - 22, 912, 28, pal::panel);
    text(40, y, sel ? pal::moonstone : pal::text, 0.8f, r.label); rowText(r, v, sizeof v); text(520, y, r.k == kAction ? pal::citrine : (sel ? pal::emerald : pal::silver), 0.8f, v);
  }
  if (int(gRows.size()) > vis) { char b[48]; snprintf(b, sizeof b, "%d/%d", cur + 1, int(gRows.size())); text(860, 60, pal::dim, 0.6f, b); }
  (void)page;
}
static void drawStems(int cur) {
  const int n = int(gPick.size());
  if (gStemView == 0) {
    text(40, 62, pal::dim, 0.7f, "Files in ux0:data/zerog_summer/in   Cross pick/unpick (max 8)   Triangle edit strips   R record from the console mic (low quality)");
    const int vis = 13, sc = std::max(0, std::min(cur - vis / 2, int(gFiles.size()) - vis)); if (gFiles.empty()) text(40, 110, pal::citrine, 0.85f, "No .wav files found. Copy stems (16/24/32-bit or float, mono or stereo) into the in folder, then pick Rescan.");
    for (int i = 0; i < vis && sc + i < int(gFiles.size()); ++i) {
      const int f = sc + i; const float y = 96.f + float(i) * 30.f; if (f == cur) vita2d_draw_rectangle(24, y - 22, 912, 28, pal::panel);
      int slot = -1; for (int k = 0; k < n; ++k) if (gPick[size_t(k)] == f) slot = k; char b[32]; if (slot >= 0) snprintf(b, sizeof b, "[%d]", slot + 1); else snprintf(b, sizeof b, "[ ]");
      text(40, y, slot >= 0 ? pal::emerald : pal::dim, 0.8f, b); text(100, y, f == cur ? pal::moonstone : pal::text, 0.8f, gFiles[size_t(f)].c_str());
    }
    if (gRecRun) { char b[96]; snprintf(b, sizeof b, "RECORDING %.1f s  (R to stop and save; max 120 s)", double(gRecN) / 48000.0); vita2d_draw_rectangle(24, 500, 912, 28, pal::ruby); text(40, 520, pal::moonstone, 0.8f, b); }
    if (gRecErr) { char b[96]; snprintf(b, sizeof b, "Mic problem: error 0x%08X", unsigned(gRecErr)); text(40, 492, pal::ruby, 0.75f, b); }
  } else if (n > 0) {
    char b[160]; snprintf(b, sizeof b, "Stem %d of %d: %s   (L/R switch stem, Triangle back to the file list)", gStemSel + 1, n, gFiles[size_t(gPick[size_t(gStemSel)])].c_str()); text(40, 62, pal::citrine, 0.75f, b);
  }
}
static void drawMeters() {
  const bool run = gRun != 0; char b[160]; const int n = int(gPick.size());
  text(24, 62, run ? (gPlaying ? pal::emerald : pal::citrine) : pal::dim, 0.75f, run ? (gPlaying ? "PLAYING (looping)" : "PAUSED") : "Stopped: press START to preview (turn the volume down first)");
  text(330, 62, gS.reference ? pal::citrine : pal::text, 0.75f, gS.reference ? "REFERENCE (plain sum)" : "PROCESSED"); if (gMatch && gHaveCompare && !gS.reference) { snprintf(b, sizeof b, "matched %+.1f dB", gCompareDb); text(560, 62, pal::dim, 0.7f, b); }
  for (int i = 0; i < zerog::third::kBands; ++i) {
    const float db = gThird[i]; const float f = std::max(0.f, std::min(1.f, (db + 72.f) / 72.f)); const float h = 170.f * f; const float x = 40.f + float(i) * 28.f;
    vita2d_draw_rectangle(x, 80.f, 24.f, 170.f, pal::recess); vita2d_draw_rectangle(x, 250.f - h, 24.f, std::max(1.f, h), db > -6.f ? pal::ruby : (db > -18.f ? pal::citrine : pal::emerald));
  }
  const int idx[5] = {0, 7, 17, 27, 30}; const char* lab[5] = {"20", "100", "1k", "10k", "20k"}; for (int k = 0; k < 5; ++k) text(40.f + float(idx[k]) * 28.f, 268.f, pal::dim, 0.6f, lab[k]);
  text(24, 290, pal::dim, 0.6f, "Input level per stem (RMS) vs your calibration level; the band is the target zone +-3 dB");
  for (int i = 0; i < n && i < ch::kMaxStems; ++i) {
    const float y = 312.f + float(i) * 22.f; const float db = gStemDb[i]; const float cal = float(gS.calLevelDbfs); const uint32_t col = db > cal + 3.f ? pal::orange : (db < cal - 3.f ? pal::sapphire : pal::emerald);
    std::string nm = gFiles[size_t(gPick[size_t(i)])].substr(0, 22); text(24, y + 12, pal::text, 0.6f, nm.c_str()); bar(190, y, 330, 14, (db + 60.f) / 60.f, col);
    vita2d_draw_rectangle(190.f + 330.f * (cal - 3.f + 60.f) / 60.f, y - 2, 330.f * 6.f / 60.f, 2, pal::moonstone); vita2d_draw_rectangle(190.f + 330.f * (cal - 3.f + 60.f) / 60.f, y + 14, 330.f * 6.f / 60.f, 2, pal::moonstone);
    snprintf(b, sizeof b, "%.1f", double(db)); text(528, y + 12, pal::dim, 0.6f, b);
  }
  snprintf(b, sizeof b, "Momentary %.1f LUFS", double(gMom)); text(640, 312, pal::text, 0.8f, b); snprintf(b, sizeof b, "Short-term %.1f LUFS", double(gShort)); text(640, 340, pal::text, 0.8f, b);
  snprintf(b, sizeof b, "Peak %.1f dBFS", double(gPeak)); text(640, 368, gPeak > -1.f ? pal::ruby : pal::text, 0.8f, b);
  snprintf(b, sizeof b, "L/R correlation %+.2f", double(gCorr)); text(640, 396, gCorr < 0.f ? pal::ruby : pal::text, 0.8f, b); if (gCorr < 0.f) text(640, 418, pal::ruby, 0.6f, "negative: check polarity / mono");
  snprintf(b, sizeof b, "CPU %.0f%%  under-runs %d", double(gCpu) * 100.0, int(gUnder)); text(640, 446, gCpu > 0.85f ? pal::ruby : pal::text, 0.8f, b); if (gCpu > 0.85f) text(640, 468, pal::ruby, 0.6f, "too heavy for live preview: switch stages off; a render is unaffected");
  if (gErr) { snprintf(b, sizeof b, "Audio output error 0x%08X", unsigned(gErr)); text(640, 490, pal::ruby, 0.75f, b); }
  text(24, 516, pal::dim, 0.6f, "START play/pause   Triangle restart   Square A/B Reference   Circle equal-loudness match (needs a render with 'measure Reference')");
}
static void drawRender() {
  char b[200]; text(40, 62, pal::dim, 0.7f, "Cross start   Circle cancel   up/down scroll the report");
  if (!gRR) { text(40, 100, pal::text, 0.85f, "Ready. Stems are read from the in folder and the result is written to ux0:data/zerog_summer/out."); snprintf(b, sizeof b, "%d stems picked.", int(gPick.size())); text(40, 130, pal::text, 0.8f, b); }
  else {
    const float p = gRR->rend.progress(); bar(40, 90, 700, 18, p, pal::emerald); snprintf(b, sizeof b, "%.0f%%  %s", double(p) * 100.0, gRenderState.c_str()); text(40, 130, pal::text, 0.8f, b);
    if (!gRR->finished && p > 0.02f) { const double el = double(nowUs() - gRR->t0) / 1e6; snprintf(b, sizeof b, "elapsed %.0f s, about %.0f s left (estimate)", el, el * (1.0 - double(p)) / double(p)); text(40, 156, pal::dim, 0.7f, b); }
  }
  for (int i = 0; i < 17 && gRepScroll + i < int(gReportLines.size()); ++i) text(40, 190.f + float(i) * 19.f, pal::text, 0.6f, gReportLines[size_t(gRepScroll + i)].c_str());
}

// ---- main -----------------------------------------------------------------------------------------------------------------------------
static void resetAll() { gS = gDefS; for (int i = 0; i < ch::kMaxStems; ++i) gSt[i] = gDefSt[i]; gMatch = false; say("everything back to defaults"); }
int main(int, char**) {
  zgfs::mkdirs(kRoot); zgfs::mkdirs(kIn); zgfs::mkdirs(kOut); gFont = nullptr;
  vita2d_init(); vita2d_set_clear_color(pal::graphite); gFont = vita2d_load_default_pgf();
  sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG); rescan(); loadCfg(true); liveApply();
  zerog::FastScroll scrV, scrH; int page = kStems; unsigned prev = 0; float quitHold = 0.f; uint64_t last = nowUs(); bool quit = false;
  while (!quit) {
    const uint64_t t = nowUs(); const float dt = std::min(0.1f, float(t - last) / 1e6f); last = t; if (gMsgT > 0.f) gMsgT -= dt;
    SceCtrlData pad; memset(&pad, 0, sizeof pad); sceCtrlPeekBufferPositive(0, &pad, 1); const unsigned down = pad.buttons & ~prev; prev = pad.buttons; const bool sel = (pad.buttons & SCE_CTRL_SELECT) != 0;
    if (sel && (down & SCE_CTRL_RIGHT)) page = (page + 1) % kPages; else if (sel && (down & SCE_CTRL_LEFT)) page = (page + kPages - 1) % kPages;
    if (sel && (pad.buttons & SCE_CTRL_START)) { quitHold += dt; if (quitHold >= 1.f) quit = true; } else quitHold = 0.f;
    if (gRecRun && page != kStems) recToggle();   // leaving the page ends a recording (and saves it)
    if (!sel) {
      const int mv = scrV.step(pad.buttons & SCE_CTRL_DOWN, pad.buttons & SCE_CTRL_UP, down & SCE_CTRL_DOWN, down & SCE_CTRL_UP, dt);
      const int ad = scrH.step(pad.buttons & SCE_CTRL_RIGHT, pad.buttons & SCE_CTRL_LEFT, down & SCE_CTRL_RIGHT, down & SCE_CTRL_LEFT, dt); const bool big = (pad.buttons & SCE_CTRL_CIRCLE) != 0 && page != kMeters && page != kRender;
      if (page == kStems && gStemView == 0) {
        if (!gFiles.empty()) gFileCur = std::max(0, std::min(int(gFiles.size()) - 1, gFileCur + mv));
        if ((down & SCE_CTRL_CROSS) && !gFiles.empty()) {
          int at = -1; for (size_t k = 0; k < gPick.size(); ++k) if (gPick[k] == gFileCur) at = int(k);
          if (at >= 0) { gPick.erase(gPick.begin() + at); for (int k = at; k < ch::kMaxStems - 1; ++k) gSt[k] = gSt[k + 1]; gSt[ch::kMaxStems - 1] = ch::StemSettings(); liveStop(); }
          else if (gPick.size() < size_t(ch::kMaxStems)) { gSt[gPick.size()] = ch::StemSettings(); gPick.push_back(gFileCur); liveStop(); } else say("8 stems is the limit");
        }
        if ((down & SCE_CTRL_TRIANGLE) && !gPick.empty()) { gStemView = 1; gStemSel = std::min(gStemSel, int(gPick.size()) - 1); }
        if (down & SCE_CTRL_RTRIGGER) recToggle();
        if (mv || ad) {}
      }
      if (page <= kFinish && !(page == kStems && gStemView == 0)) {
        buildRows(page); int& cur = gCur[page]; if (!gRows.empty()) cur = std::max(0, std::min(int(gRows.size()) - 1, cur + mv)); else cur = 0;
        if (page == kStems && gStemView == 1) {
          if (down & SCE_CTRL_TRIANGLE) { gStemView = 0; }
          const int n = int(gPick.size());
          if ((down & SCE_CTRL_RTRIGGER) && n > 0) { gStemSel = (gStemSel + 1) % n; }
          if ((down & SCE_CTRL_LTRIGGER) && n > 0) { gStemSel = (gStemSel + n - 1) % n; }
          buildRows(page);
        }
        bool changed = false;
        if (!gRows.empty()) {
          const Row& r = gRows[size_t(std::min(cur, int(gRows.size()) - 1))];
          if (ad && r.k != kAction) { for (int k = 0; k < std::abs(ad); ++k) rowAdjust(r, ad > 0 ? 1 : -1, big); changed = true; }
          if ((down & SCE_CTRL_SQUARE) && r.k != kAction) { rowReset(r); changed = true; }
          if (down & SCE_CTRL_CROSS) {
            if (r.k == kBool) { rowAdjust(r, 1, false); changed = true; }
            else if (r.k == kAction) {
              switch (r.act) { case aSave: saveCfg(); break; case aLoad: loadCfg(false); changed = true; break; case aResetAll: resetAll(); changed = true; break; case aRescan: rescan(); say("rescanned"); break; case aAutoAlign: autoAlign(gStemSel); changed = true; break; default: break; }
            }
          }
        }
        if (page == kEq && gEqSet < 0) gEqSet = 0;
        if (changed && gRun) liveApply();
      } else if (page == kMeters) {
        if (down & SCE_CTRL_START) { if (!gRun) liveStart(); else gPlaying = !gPlaying; }
        if ((down & SCE_CTRL_TRIANGLE) && gRun) gRestart = 1;
        if (down & SCE_CTRL_SQUARE) { gS.reference = !gS.reference; liveApply(); }
        if (down & SCE_CTRL_CIRCLE) { if (gHaveCompare) { gMatch = !gMatch; liveApply(); } else say("render once with 'Also measure Reference' on Finish to get the matching gain"); }
      } else if (page == kRender) {
        if (down & SCE_CTRL_CROSS) { if (!gRR || gRR->finished) { renderFree(); renderStart(); } }
        if ((down & SCE_CTRL_CIRCLE) && gRR && !gRR->finished) { gRR->rend.cancel(); }
        gRepScroll = std::max(0, std::min(std::max(0, int(gReportLines.size()) - 17), gRepScroll + mv));
      }
    }
    if (page != kMeters && gRun && gPlaying) gPlaying = 0;    // preview pauses when you leave the Meters page; START resumes it
    if (gRun) { sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND); }
    if (gRR && !gRR->finished) renderPump(0.03f);
    vita2d_start_drawing(); vita2d_clear_screen(); header(page);
    if (page == kStems) drawStems(gStemView == 0 ? gFileCur : gCur[kStems]);
    if (page <= kFinish && !(page == kStems && gStemView == 0)) { buildRows(page); const int cur = std::max(0, std::min(int(gRows.size()) - 1, gCur[page])); int& sc = gScroll[page]; if (cur < sc) sc = cur; if (cur > sc + 13) sc = cur - 13; drawRowList(page, cur, sc);
      if (page == kSumming) text(40, 520, pal::dim, 0.6f, "Component values are my own adjustable models, not measurements of any unit. Reference = plain sum with no colour.");
      if (page == kEq) text(40, 520, pal::dim, 0.6f, "Each section is a simulated passive network; boost and attenuate at the same corner interact. Make-up gain restores level."); }
    if (page == kMeters) { drawMeters(); }
    if (page == kRender) { drawRender(); }
    if (gMsgT > 0.f) { vita2d_draw_rectangle(24, 486, 912, 26, pal::withAlpha(pal::rgb(0, 0, 0), 0.8f)); text(36, 505, pal::citrine, 0.75f, gMsg.c_str()); }
    char f[160]; snprintf(f, sizeof f, "Page %d of %d: %s   SELECT + left/right change page   up/down row   left/right change   Circle bigger steps   Square reset   Cross toggle", page + 1, int(kPages), kPageNames[page]); if (page <= kFinish) text(16, 538, pal::dim, 0.55f, f);
    if (quitHold > 0.f) vita2d_draw_rectangle(0, 538, 960.f * quitHold, 6, pal::rubellite);
    vita2d_end_drawing(); vita2d_swap_buffers();
  }
  liveStop(); if (gRecRun) recToggle(); if (gRR && !gRR->finished) gRR->rend.cancel(); renderFree();
  vita2d_free_pgf(gFont); vita2d_fini(); sceKernelExitProcess(0); return 0;
}
