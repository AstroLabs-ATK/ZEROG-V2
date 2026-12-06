// Per-game performance profiles for the PS Vita: pure logic, no Vita calls, so it is unit-tested on the PC.
//
// Two files are produced:
//  1. A PSVshell profile (ur0:data/PSVshell/profiles/<TITLEID>): clocks for CPU, GPU, BUS and XBAR.
//     Layout comes from reading PSVshell's source (Electry/PSVshell, commit 9a47b0e): { char ver[8]; enum mode[4]; int manual_freq[4]; }.
//     The size of an enum depends on the compiler, so the layout is NOT assumed: it is learned from a profile that PSVshell itself saved
//     (40 bytes = 4-byte enums, 28 bytes = 1-byte enums). Without such a file nothing is written.
//  2. A VitaGrafix block in ux0:data/VitaGrafix/config.txt (render resolution and FPS cap), between zerog-perf comment markers so it can be
//     replaced or removed without touching the user's other lines. VitaGrafix stops reading at the first invalid line, so only
//     strictly valid lines are produced here.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace zerog {
namespace perf {

// ---- PSVshell clocks -------------------------------------------------------------------------------------------------------------------
enum Dev { Cpu = 0, Gpu = 1, Bus = 2, Xbar = 3, DevCount = 4 };   // PSVshell's own device order (oc.h)
static const int kStepN[DevCount] = {8, 6, 5, 3};
static const int kSteps[DevCount][8] = {{41, 83, 111, 166, 222, 333, 444, 500}, {41, 55, 83, 111, 166, 222, 0, 0}, {55, 83, 111, 166, 222, 0, 0, 0}, {83, 111, 166, 0, 0, 0, 0, 0}};
static const int kDefaultMhz[DevCount] = {333, 111, 222, 111};     // PSVshell's fallback defaults
static const int kOfficialMaxCpu = 444;                            // above this the CPU is overclocked beyond what the firmware supports

inline const char* devName(int d) { static const char* n[DevCount] = {"CPU", "GPU", "BUS", "XBAR"}; return d >= 0 && d < DevCount ? n[d] : "?"; }
inline bool validStep(int dev, int mhz) { if (dev < 0 || dev >= DevCount) return false; for (int i = 0; i < kStepN[dev]; ++i) if (kSteps[dev][i] == mhz) return true; return false; }

struct Profile { bool manual[DevCount] = {false, false, false, false}; int mhz[DevCount] = {0, 0, 0, 0}; };

// Moves one step along the device's allowed list (dir = +1 or -1). A manual value that is not a step snaps to the nearest one first.
inline int stepMhz(int dev, int cur, int dir) {
  if (dev < 0 || dev >= DevCount) return cur;
  int idx = 0, best = 1 << 30;
  for (int i = 0; i < kStepN[dev]; ++i) { const int d = std::abs(kSteps[dev][i] - cur); if (d < best) { best = d; idx = i; } }
  idx += dir > 0 ? 1 : (dir < 0 ? -1 : 0); if (idx < 0) idx = 0; if (idx >= kStepN[dev]) idx = kStepN[dev] - 1;
  return kSteps[dev][idx];
}

enum Layout { LayoutNone = 0, LayoutInt32 = 40, LayoutByte = 28 };
struct Template { Layout layout = LayoutNone; char ver[8] = {0, 0, 0, 0, 0, 0, 0, 0}; };

inline uint32_t rdLe(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
inline void wrLe(uint8_t* p, uint32_t v) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); p[2] = uint8_t(v >> 16); p[3] = uint8_t(v >> 24); }

// Reads a profile PSVshell saved. Returns false on anything unexpected (wrong size, wrong tag, mode other than 0/1, a manual clock that is not a step).
inline bool decode(const uint8_t* d, size_t n, Profile& out, Template& tpl) {
  if (!d || (n != size_t(LayoutInt32) && n != size_t(LayoutByte))) return false;
  if (std::memcmp(d, "PSVS", 4) != 0) return false;
  const Layout lay = n == size_t(LayoutInt32) ? LayoutInt32 : LayoutByte;
  Profile p;
  for (int i = 0; i < DevCount; ++i) {
    const uint32_t mode = lay == LayoutInt32 ? rdLe(d + 8 + 4 * i) : uint32_t(d[8 + i]);
    const uint32_t f = rdLe(d + (lay == LayoutInt32 ? 24 : 12) + 4 * i);
    if (mode > 1 || f > 2000u) return false;
    p.manual[i] = mode == 1; p.mhz[i] = int(f);
    if (p.manual[i] && !validStep(i, p.mhz[i])) return false;
  }
  out = p; tpl.layout = lay; std::memcpy(tpl.ver, d, 8);
  return true;
}

// Writes a profile in the layout and with the version tag learned from a real one. Returns the byte count, 0 if impossible.
inline size_t encode(const Profile& p, const Template& tpl, uint8_t* out, size_t cap) {
  if (tpl.layout == LayoutNone || !out || cap < size_t(tpl.layout)) return 0;
  for (int i = 0; i < DevCount; ++i) if (p.manual[i] && !validStep(i, p.mhz[i])) return 0;
  std::memset(out, 0, size_t(tpl.layout)); std::memcpy(out, tpl.ver, 8);
  for (int i = 0; i < DevCount; ++i) {
    const uint32_t f = uint32_t(p.manual[i] ? p.mhz[i] : kDefaultMhz[i]);
    if (tpl.layout == LayoutInt32) { wrLe(out + 8 + 4 * i, p.manual[i] ? 1u : 0u); wrLe(out + 24 + 4 * i, f); }
    else { out[8 + i] = p.manual[i] ? 1 : 0; wrLe(out + 12 + 4 * i, f); }
  }
  return size_t(tpl.layout);
}

// ---- presets ---------------------------------------------------------------------------------------------------------------------------
enum PresetId { PresetStock = 0, PresetSaver, PresetBalanced, PresetMax, PresetCount };
inline const char* presetName(int i) { static const char* n[PresetCount] = {"Stock (game decides)", "Battery saver", "Balanced", "Max performance"}; return i >= 0 && i < PresetCount ? n[i] : "Custom"; }   // -1 = hand-edited
inline Profile preset(int i) {
  Profile p;
  struct Row { bool m; int c, g, b, x; };
  static const Row rows[PresetCount] = {{false, 0, 0, 0, 0}, {true, 222, 83, 166, 83}, {true, 444, 166, 222, 111}, {true, 500, 222, 222, 166}};
  if (i < 0 || i >= PresetCount) return p;
  const Row& r = rows[i]; const int v[DevCount] = {r.c, r.g, r.b, r.x};
  for (int d = 0; d < DevCount; ++d) { p.manual[d] = r.m; p.mhz[d] = r.m ? v[d] : 0; }
  return p;
}
// True when the profile asks for more than the firmware officially supports (the CPU above 444 MHz).
inline bool beyondOfficial(const Profile& p) { return p.manual[Cpu] && p.mhz[Cpu] > kOfficialMaxCpu; }

// ---- trial: the test before an apply ---------------------------------------------------------------------------------------------------
// The app benchmarks itself under a trial profile saved for its own title id. The result is only trusted if the CPU really got faster.
enum Verdict { VerdictNoBaseline = 0, VerdictAsExpected, VerdictPartial, VerdictNotApplied, VerdictSlower };
// expectedRatio = trial CPU MHz / baseline CPU MHz. The benchmark is a single-thread integer loop, so it should track the CPU clock.
inline Verdict judge(double baseScore, double trialScore, int baseMhz, int trialMhz) {
  if (!(baseScore > 0.0) || !(trialScore > 0.0) || baseMhz <= 0 || trialMhz <= 0) return VerdictNoBaseline;
  const double expected = double(trialMhz) / double(baseMhz), got = trialScore / baseScore;
  if (expected >= 1.0) {
    if (got < 0.97) return VerdictSlower;
    if (expected > 1.0 && got < 1.0 + 0.25 * (expected - 1.0)) return VerdictNotApplied;   // under a quarter of the gain: the clock did not really change
    if (got >= 1.0 + 0.8 * (expected - 1.0)) return VerdictAsExpected;
    return VerdictPartial;
  }
  return got <= 1.03 ? VerdictAsExpected : VerdictPartial;   // a lower clock: should not be faster
}
inline const char* verdictText(Verdict v) {
  switch (v) { case VerdictAsExpected: return "Faster as expected"; case VerdictPartial: return "Faster, but less than the clock suggests"; case VerdictNotApplied: return "The clock did not really change";
    case VerdictSlower: return "Slower than the baseline"; default: return "No baseline yet"; }
}
// Battery temperature in hundredths of a degree (the unit PSVshell divides by 100). 50 C warns, 55 C stops a trial: these limits are this
// project's choice, not Sony's.
inline bool tempWarn(int centi) { return centi >= 5000; }
inline bool tempStop(int centi) { return centi >= 5500; }

struct Trial {
  enum Phase { Idle = 0, Armed, Running, Done, Failed } phase = Idle;   // Armed = relaunch requested; Running = benchmark started; seeing Running at start-up means it never finished
  double base = 0.0, score = 0.0; int baseMhz = 0, trialMhz = 0;
  Profile asked;
};
inline std::string serialize(const Trial& t) {
  char b[256]; snprintf(b, sizeof b, "ZGPERF1 %d %.3f %.3f %d %d %d %d %d %d %d %d %d %d %d %d\n", int(t.phase), t.base, t.score, t.baseMhz, t.trialMhz,
    t.asked.manual[0], t.asked.mhz[0], t.asked.manual[1], t.asked.mhz[1], t.asked.manual[2], t.asked.mhz[2], t.asked.manual[3], t.asked.mhz[3], 0, 0);
  return b;
}
inline bool parse(const std::string& s, Trial& out) {
  Trial t; int ph = 0, m[4], f[4], z0, z1;
  if (std::sscanf(s.c_str(), "ZGPERF1 %d %lf %lf %d %d %d %d %d %d %d %d %d %d %d %d", &ph, &t.base, &t.score, &t.baseMhz, &t.trialMhz, &m[0], &f[0], &m[1], &f[1], &m[2], &f[2], &m[3], &f[3], &z0, &z1) != 15) return false;
  if (ph < 0 || ph > 4 || !(t.base >= 0.0 && t.base < 1e15) || !(t.score >= 0.0 && t.score < 1e15)) return false;
  for (int i = 0; i < DevCount; ++i) { if (m[i] < 0 || m[i] > 1) return false; t.asked.manual[i] = m[i] == 1; t.asked.mhz[i] = f[i]; if (t.asked.manual[i] && !validStep(i, f[i])) return false; }
  t.phase = Trial::Phase(ph); out = t; return true;
}

// ---- VitaGrafix block ------------------------------------------------------------------------------------------------------------------
struct Res { int w = 0, h = 0; };
struct GameCfg { bool ib = false, fb = false; Res ibRes, fbRes; int fps = 0; /* 0 = leave, else 20/30/60 */ };
inline bool validRes(const Res& r) { return r.w >= 160 && r.h >= 90 && r.w <= 1920 && r.h <= 1088 && r.w % 2 == 0 && r.h % 2 == 0; }
inline bool validFps(int f) { return f == 0 || f == 20 || f == 30 || f == 60; }
inline bool empty(const GameCfg& g) { return !g.ib && !g.fb && g.fps == 0; }

// Scale ladder relative to the Vita's 960x544 screen. Which step a given game tolerates is unknown: that is a per-game patch matter.
static const int kScaleN = 6;
inline Res scaleRes(int step) { static const Res r[kScaleN] = {{480, 272}, {720, 408}, {960, 544}, {1200, 680}, {1440, 816}, {1920, 1088}}; return r[step < 0 ? 0 : (step >= kScaleN ? kScaleN - 1 : step)]; }
inline const char* scaleName(int step) { static const char* n[kScaleN] = {"0.5x", "0.75x", "1.0x", "1.25x", "1.5x", "2.0x"}; return n[step < 0 ? 0 : (step >= kScaleN ? kScaleN - 1 : step)]; }

inline bool validTitleId(const char* id) {
  if (!id || std::strlen(id) != 9) return false;
  for (int i = 0; i < 4; ++i) if (id[i] < 'A' || id[i] > 'Z') return false;
  for (int i = 4; i < 9; ++i) if (id[i] < '0' || id[i] > '9') return false;
  return true;
}
inline std::string beginMarker(const char* id) { return std::string("# zerog-perf begin ") + id; }
inline std::string endMarker(const char* id) { return std::string("# zerog-perf end ") + id; }

// Replaces (or removes, when cfg is empty) this app's block for one title. Everything outside the markers is kept byte for byte. Returns false
// for an invalid title id or value; `out` is then left untouched.
inline bool mergeConfig(const std::string& text, const char* id, const GameCfg& cfg, std::string& out) {
  if (!validTitleId(id) || !validFps(cfg.fps) || (cfg.ib && !validRes(cfg.ibRes)) || (cfg.fb && !validRes(cfg.fbRes))) return false;
  const std::string b = beginMarker(id), e = endMarker(id);
  std::string keep = text;
  for (int guard = 0; guard < 64; ++guard) {   // remove every block of ours for this title (a hand-edited file may hold more than one)
    size_t pb = std::string::npos, pos = 0;
    while (pos <= keep.size()) { size_t eol = keep.find('\n', pos); if (eol == std::string::npos) eol = keep.size();
      std::string line = keep.substr(pos, eol - pos); while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
      if (line == b) { pb = pos; break; } pos = eol + 1; }
    if (pb == std::string::npos) break;
    size_t pe = pb, endLine = std::string::npos;
    while (pe < keep.size()) { size_t eol = keep.find('\n', pe); const size_t le = eol == std::string::npos ? keep.size() : eol; std::string line = keep.substr(pe, le - pe);
      while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
      if (line == e) { endLine = eol == std::string::npos ? keep.size() : eol + 1; break; } pe = le + 1; }
    if (endLine == std::string::npos) return false;   // begin without end: do not guess what to remove
    keep.erase(pb, endLine - pb);
  }
  if (!empty(cfg)) {
    if (!keep.empty() && keep.back() != '\n') keep += '\n';
    keep += b + "\n[" + id + "]\n"; char l[64];
    if (cfg.fb) { snprintf(l, sizeof l, "FB=%dx%d\n", cfg.fbRes.w, cfg.fbRes.h); keep += l; }
    if (cfg.ib) { snprintf(l, sizeof l, "IB=%dx%d\n", cfg.ibRes.w, cfg.ibRes.h); keep += l; }
    if (cfg.fps) { snprintf(l, sizeof l, "FPS=%d\n", cfg.fps); keep += l; }
    keep += e + "\n";
  }
  out = keep; return true;
}

// Reads back the block this app wrote (for display). Anything it cannot read means "none".
inline GameCfg readConfig(const std::string& text, const char* id) {
  GameCfg g; const std::string b = beginMarker(id), e = endMarker(id); size_t pos = 0; bool in = false;
  while (pos <= text.size()) { size_t eol = text.find('\n', pos); if (eol == std::string::npos) eol = text.size();
    std::string line = text.substr(pos, eol - pos); while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back(); pos = eol + 1;
    if (line == b) { in = true; continue; } if (line == e) { if (in) break; continue; } if (!in) continue;
    int w, h, f; if (std::sscanf(line.c_str(), "IB=%dx%d", &w, &h) == 2) { g.ib = true; g.ibRes = {w, h}; } else if (std::sscanf(line.c_str(), "FB=%dx%d", &w, &h) == 2) { g.fb = true; g.fbRes = {w, h}; } else if (std::sscanf(line.c_str(), "FPS=%d", &f) == 1) g.fps = f; }
  return g;
}

// Which VitaGrafix features does the official patch list (or a per-game patch file) offer for a title? Bit 0 FB, 1 IB, 2 FPS, 3 MSAA.
// Header lines look like "[PCSE00120, eboot.bin, 0xB8EBED65]"; several may share one body. The body's "@IB"-style lines name the features.
inline int patchFeatures(const std::string& text, const char* id) {
  if (!validTitleId(id)) return 0;
  int bits = 0; bool headers = false, hit = false, active = false; size_t pos = 0;
  while (pos <= text.size()) {
    size_t eol = text.find('\n', pos); if (eol == std::string::npos) eol = text.size();
    size_t a = pos; while (a < eol && (text[a] == ' ' || text[a] == '\t' || text[a] == '\r')) ++a; const size_t lineStart = a; pos = eol + 1;
    if (a >= eol || text[a] == '#') continue;
    if (text[a] == '[') {
      if (!headers) { headers = true; hit = false; active = false; }
      ++a; while (a < eol && text[a] == ' ') ++a;
      if (eol - a >= 9 && text.compare(a, 9, id) == 0 && (a + 9 == eol || text[a + 9] == ',' || text[a + 9] == ']' || text[a + 9] == ' ' || text[a + 9] == '\r')) hit = true;
      continue;
    }
    if (headers) { headers = false; active = hit; }
    if (active && text[lineStart] == '@') {
      if (text.compare(lineStart, 3, "@FB") == 0 && (lineStart + 3 >= eol || text[lineStart + 3] == ' ' || text[lineStart + 3] == '\r')) bits |= 1;
      else if (text.compare(lineStart, 3, "@IB") == 0) bits |= 2;
      else if (text.compare(lineStart, 4, "@FPS") == 0) bits |= 4;
      else if (text.compare(lineStart, 5, "@MSAA") == 0) bits |= 8;
    }
  }
  return bits;
}

}  // namespace perf
}  // namespace zerog
