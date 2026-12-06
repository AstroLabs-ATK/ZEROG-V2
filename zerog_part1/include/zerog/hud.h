// ZERO-G HUD core: frame-rate meter, CPU-load meter, small bitmap font and an overlay that draws into an ABGR8888 framebuffer.
// Header-only and platform-free: the Vita plugin only feeds it timestamps, idle clocks and the framebuffer pointer.
// Safety rules: the overlay only writes inside [0,width) x [0,height) of the buffer it was given, never reads outside it,
// and does nothing for any pixel format other than ABGR8888 (the format the Vita's display calls 0).
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace zerog {
namespace hud {

constexpr uint32_t kHudMagic = 0x5A474855u;  // 'ZGHU'

struct Config {                 // saved by the settings app, read by the plugin
  uint32_t magic = kHudMagic;
  uint8_t enabled = 1;
  uint8_t corner = 0;           // 0 top-left, 1 top-right (one line along the top edge)
  uint8_t scale = 1;            // 1..3 pixel multiplier
  uint8_t showFps = 1, showCpu = 1, showTemp = 1;
  uint8_t celsius = 1;          // 0 = Fahrenheit
  uint8_t showRes = 0;          // add the presented frame size to the HUD line
  uint8_t showLow = 0;          // add the 1% low frame rate and the worst frame time
  uint8_t showGraph = 0;        // frame-time graph under the line (green <= 18 ms, amber <= 34 ms, red beyond)
  uint8_t logFrames = 0;        // 0 off, 1 keep the most intense minute of the session (ux0:data/zerog_hud/sessions/<TITLEID>.csv), 2 append every 5 s to frames.csv (if the game may write there)
  uint8_t conceal = 0;          // 0 off, 1..3 strength of the dead-pixel concealment (pixels listed in ux0:data/zerog_hud/pixels.txt)
};
static_assert(sizeof(Config) == 16, "the saved config file must stay 16 bytes");
inline void sanitize(Config& c) {
  if (c.magic != kHudMagic) c = Config();
  if (c.corner > 1) c.corner = 0;
  if (c.scale < 1) c.scale = 1;
  if (c.scale > 3) c.scale = 3;
  c.enabled = c.enabled ? 1 : 0; c.showFps = c.showFps ? 1 : 0; c.showCpu = c.showCpu ? 1 : 0; c.showTemp = c.showTemp ? 1 : 0; c.celsius = c.celsius ? 1 : 0; c.showRes = c.showRes ? 1 : 0; c.showLow = c.showLow ? 1 : 0; c.showGraph = c.showGraph ? 1 : 0; c.logFrames = c.logFrames > 2 ? 0 : c.logFrames; if (c.conceal > 3) c.conceal = 0;
}

// ---- frame rate: average over the last ~0.5 s of frame presents, plus the slowest frame in that window ----
class FpsMeter {
 public:
  // Call once per presented frame with a monotonic microsecond timestamp.
  void frame(uint64_t nowUs) {
    if (last_ != 0 && nowUs > last_) {
      const uint32_t dt = uint32_t(nowUs - last_ > 1000000 ? 1000000 : nowUs - last_);
      sum_ += dt; ++n_; if (dt > worst_) worst_ = dt;
      if (sum_ >= 500000) { fps_ = float(n_) * 1e6f / float(sum_); worstMs_ = float(worst_) * 1e-3f; sum_ = 0; n_ = 0; worst_ = 0; }
    }
    last_ = nowUs;
  }
  // No frames for over a second means the game stopped presenting (menu, loading): report 0.
  float fps(uint64_t nowUs) const { return (last_ == 0 || nowUs - last_ > 1000000) ? 0.f : fps_; }
  float worstFrameMs() const { return worstMs_; }
 private:
  uint64_t last_ = 0; uint32_t sum_ = 0, n_ = 0, worst_ = 0; float fps_ = 0.f, worstMs_ = 0.f;
};

// ---- CPU load: per core from the idle-clock counters (microseconds of idle time) ----
class CpuMeter {
 public:
  static constexpr int kCores = 4;
  // idleUs[i] = cumulative idle time of core i; activeMask bit i = core i usable by the running game. Call about twice a second.
  void sample(uint64_t nowUs, const uint64_t idleUs[kCores], uint32_t activeMask) {
    if (lastNow_ != 0 && nowUs > lastNow_) {
      const double dt = double(nowUs - lastNow_);
      double sum = 0; int n = 0;
      for (int i = 0; i < kCores; ++i) {
        if (!(activeMask & (1u << i))) { pct_[i] = -1.f; continue; }
        double idle = idleUs[i] >= lastIdle_[i] ? double(idleUs[i] - lastIdle_[i]) : 0.0;
        double u = 100.0 * (1.0 - idle / dt);
        pct_[i] = float(u < 0 ? 0 : (u > 100 ? 100 : u));
        sum += pct_[i]; ++n;
      }
      avg_ = n ? float(sum / n) : 0.f;
      peak_ = 0.f; for (int i = 0; i < kCores; ++i) if (pct_[i] > peak_) peak_ = pct_[i];
    }
    lastNow_ = nowUs; for (int i = 0; i < kCores; ++i) lastIdle_[i] = idleUs[i];
  }
  float average() const { return avg_; }   // mean over the active cores
  float busiest() const { return peak_; }  // busiest single core: what limits a mostly single-threaded game
  float core(int i) const { return (i >= 0 && i < kCores) ? pct_[i] : -1.f; }
 private:
  uint64_t lastNow_ = 0, lastIdle_[kCores] = {0, 0, 0, 0}; float pct_[kCores] = {-1, -1, -1, -1}, avg_ = 0.f, peak_ = 0.f;
};

// ---- frame times: the last 600 frames (about 10 s at 60 fps) for the 1% low, the worst frame and the graph ----
class FrameStats {
 public:
  static constexpr int kN = 600;
  void frame(uint64_t nowUs) {
    if (last_ != 0 && nowUs > last_) {
      uint64_t d = (nowUs - last_) / 100; if (d < 1) d = 1; if (d > 4000) d = 4000;   // units of 0.1 ms, capped at 400 ms
      ring_[head_] = uint16_t(d); head_ = (head_ + 1) % kN; if (n_ < kN) ++n_;
    }
    last_ = nowUs;
  }
  // Recompute the summary (call about twice a second, not every frame).
  void update() {
    low1_ = 0.f; worstMs_ = 0.f; avg_ = 0.f; if (n_ < 10) return;
    uint16_t hist[200]; for (int i = 0; i < 200; ++i) hist[i] = 0;   // 2 ms buckets covering the whole 0..400 ms range
    uint64_t sum = 0; uint16_t worst = 0;
    for (int i = 0; i < n_; ++i) { const uint16_t v = ring_[i]; sum += v; if (v > worst) worst = v; int b = v / 20; if (b > 199) b = 199; ++hist[b]; }
    avg_ = 1e4f * float(n_) / float(sum); worstMs_ = float(worst) * 0.1f;
    int want = n_ / 100; if (want < 1) want = 1;   // the slowest 1% of the frames, at least one
    uint64_t tsum = 0; int got = 0;
    for (int b = 199; b >= 0 && got < want; --b) { int take = hist[b]; if (take > want - got) take = want - got; tsum += uint64_t(take) * uint64_t(b * 20 + 10); got += take; }   // bucket mid-point
    low1_ = got ? 1e4f * float(got) / float(tsum) : 0.f;
  }
  float avgFps() const { return avg_; }
  float low1Fps() const { return low1_; }      // average rate of the slowest 1% of frames
  float worstMs() const { return worstMs_; }
  int count() const { return n_; }
  // i = 0 is the newest frame. Returns the frame time in milliseconds, 0 if there is no such frame.
  float ago(int i) const { if (i < 0 || i >= n_) return 0.f; return float(ring_[(head_ - 1 - i + 2 * kN) % kN]) * 0.1f; }
  void reset() { *this = FrameStats(); }
  void idleReset(uint64_t nowUs) { if (last_ != 0 && nowUs - last_ > 2000000) reset(); }   // the game stopped presenting: start a fresh window
 private:
  uint16_t ring_[kN] = {}; int head_ = 0, n_ = 0; uint64_t last_ = 0; float avg_ = 0.f, low1_ = 0.f, worstMs_ = 0.f;
};

// ---- 5x7 font, drawn from readable art so it can be checked by eye ----
struct Glyph { char ch; const char* rows[7]; };
inline const Glyph* glyphTable(int* n) {
  static const Glyph g[] = {
    {'0',{".###.","#...#","#..##","#.#.#","##..#","#...#",".###."}}, {'1',{"..#..",".##..","..#..","..#..","..#..","..#..",".###."}},
    {'2',{".###.","#...#","....#","...#.","..#..",".#...","#####"}}, {'3',{".###.","#...#","....#","..##.","....#","#...#",".###."}},
    {'4',{"...#.","..##.",".#.#.","#..#.","#####","...#.","...#."}}, {'5',{"#####","#....","####.","....#","....#","#...#",".###."}},
    {'6',{"..##.",".#...","#....","####.","#...#","#...#",".###."}}, {'7',{"#####","....#","...#.","..#..",".#...",".#...",".#..."}},
    {'8',{".###.","#...#","#...#",".###.","#...#","#...#",".###."}}, {'9',{".###.","#...#","#...#",".####","....#","...#.",".##.."}},
    {'A',{".###.","#...#","#...#","#####","#...#","#...#","#...#"}}, {'B',{"####.","#...#","#...#","####.","#...#","#...#","####."}},
    {'C',{".###.","#...#","#....","#....","#....","#...#",".###."}}, {'D',{"####.","#...#","#...#","#...#","#...#","#...#","####."}},
    {'E',{"#####","#....","#....","####.","#....","#....","#####"}}, {'F',{"#####","#....","#....","####.","#....","#....","#...."}},
    {'G',{".###.","#...#","#....","#.###","#...#","#...#",".####"}}, {'H',{"#...#","#...#","#...#","#####","#...#","#...#","#...#"}},
    {'I',{".###.","..#..","..#..","..#..","..#..","..#..",".###."}}, {'K',{"#...#","#..#.","#.#..","##...","#.#..","#..#.","#...#"}},
    {'L',{"#....","#....","#....","#....","#....","#....","#####"}}, {'M',{"#...#","##.##","#.#.#","#.#.#","#...#","#...#","#...#"}},
    {'N',{"#...#","##..#","#.#.#","#..##","#...#","#...#","#...#"}}, {'O',{".###.","#...#","#...#","#...#","#...#","#...#",".###."}},
    {'P',{"####.","#...#","#...#","####.","#....","#....","#...."}}, {'R',{"####.","#...#","#...#","####.","#.#..","#..#.","#...#"}},
    {'S',{".####","#....","#....",".###.","....#","....#","####."}}, {'T',{"#####","..#..","..#..","..#..","..#..","..#..","..#.."}},
    {'U',{"#...#","#...#","#...#","#...#","#...#","#...#",".###."}}, {'V',{"#...#","#...#","#...#","#...#","#...#",".#.#.","..#.."}},
    {'W',{"#...#","#...#","#...#","#.#.#","#.#.#","##.##","#...#"}}, {'X',{"#...#","#...#",".#.#.","..#..",".#.#.","#...#","#...#"}},
    {'Y',{"#...#","#...#",".#.#.","..#..","..#..","..#..","..#.."}}, {'Z',{"#####","....#","...#.","..#..",".#...","#....","#####"}},
    {'%',{"##..#","##..#","...#.","..#..",".#...","#..##","#..##"}}, {'.',{".....",".....",".....",".....",".....",".##..",".##.."}},
    {':',{".....",".##..",".##..",".....",".##..",".##..","....."}}, {'-',{".....",".....",".....","#####",".....",".....","....."}},
    {'/',{"....#","....#","...#.","..#..",".#...","#....","#...."}}, {'+',{".....","..#..","..#..","#####","..#..","..#..","....."}},
    {'*',{".##..","#..#.","#..#.",".##..",".....",".....","....."}},   // degree sign for temperatures
    {' ',{".....",".....",".....",".....",".....",".....","....."}},
  };
  *n = int(sizeof g / sizeof g[0]);
  return g;
}
inline const Glyph* findGlyph(char c) {
  int n; const Glyph* t = glyphTable(&n);
  if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  for (int i = 0; i < n; ++i) if (t[i].ch == c) return &t[i];
  return nullptr;
}
constexpr int kGlyphW = 5, kGlyphH = 7, kAdvance = 7;   // text is drawn bold: each glyph is 6 px wide (5 + 1 smear), 1 px gap
inline int textWidth(const char* s, int scale) { return int(std::strlen(s)) * kAdvance * scale - scale; }

constexpr uint32_t kMagenta = 0xFF7814C8u;   // ABGR: deep vintage magenta, RGB(200, 20, 120)
constexpr uint32_t kOutline = 0xFF000000u;

// ---- framebuffer drawing (ABGR8888 only) ----
struct Surface { uint32_t* px; int width, height, pitchPx; };

inline void fillRect(const Surface& s, int x, int y, int w, int h, uint32_t abgr, int alphaPct) {
  if (!s.px || alphaPct <= 0) return;
  const int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y, x1 = x + w > s.width ? s.width : x + w, y1 = y + h > s.height ? s.height : y + h;
  const uint32_t a = uint32_t(alphaPct > 100 ? 100 : alphaPct);
  for (int yy = y0; yy < y1; ++yy) {
    uint32_t* row = s.px + size_t(yy) * size_t(s.pitchPx);
    for (int xx = x0; xx < x1; ++xx) {
      const uint32_t d = row[xx];
      auto mix = [&](int sh) { uint32_t sc = (abgr >> sh) & 255, dc = (d >> sh) & 255; return ((sc * a + dc * (100 - a)) / 100) << sh; };
      row[xx] = 0xFF000000u | mix(0) | mix(8) | mix(16);
    }
  }
}
// Bold text: every lit pixel is smeared one pixel to the right; `outline` adds a 1 px dark edge so it stays readable on any scene.
inline void drawGlyphs(const Surface& s, int x, int y, const char* str, int scale, uint32_t abgr) {
  for (; *str; ++str, x += kAdvance * scale) {
    const Glyph* g = findGlyph(*str);
    if (!g) continue;
    for (int r = 0; r < kGlyphH; ++r)
      for (int c = 0; c < kGlyphW; ++c)
        if (g->rows[r][c] == '#') fillRect(s, x + c * scale, y + r * scale, 2 * scale, scale, abgr, 100);
  }
}
inline void drawText(const Surface& s, int x, int y, const char* str, int scale, uint32_t abgr, bool outline = true) {
  if (outline) for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) if (dx || dy) drawGlyphs(s, x + dx * scale, y + dy * scale, str, scale, kOutline);
  drawGlyphs(s, x, y, str, scale, abgr);
}

struct Readout { float fps = 0, cpuAvg = 0, cpuBusiest = 0; int armMHz = 0; float tempC = -1; int dispW = 0, dispH = 0; float low1 = 0, worstMs = 0; };

// One line: "60 FPS  CPU 45%  38*C". Returns 0 if nothing is enabled. Written without snprintf: the Vita plugin links no initialised libc.
inline char* putStr(char* p, char* end, const char* s) { while (*s && p + 1 < end) *p++ = *s++; *p = 0; return p; }
inline char* putInt(char* p, char* end, int v) {
  char t[12]; int n = 0; bool neg = v < 0; unsigned u = neg ? 0u - unsigned(v) : unsigned(v);
  do { t[n++] = char('0' + u % 10); u /= 10; } while (u && n < 11);
  if (neg && p + 1 < end) *p++ = '-';
  while (n && p + 1 < end) *p++ = t[--n];
  *p = 0; return p;
}
inline int roundi(float x) { return int(x + (x < 0 ? -0.5f : 0.5f)); }
inline int formatLine(const Config& c, const Readout& r, char* out, size_t n) {
  char* p = out; char* end = out + n; out[0] = 0;
  auto sep = [&]() { if (p != out) p = putStr(p, end, "  "); };
  if (c.showFps) { sep(); p = putInt(p, end, roundi(r.fps)); p = putStr(p, end, " FPS"); }
  if (c.showLow && r.low1 > 0.f) { sep(); p = putStr(p, end, "1% "); p = putInt(p, end, roundi(r.low1)); p = putStr(p, end, "  WORST "); p = putInt(p, end, roundi(r.worstMs)); p = putStr(p, end, "MS"); }
  if (c.showRes && r.dispW > 0) { sep(); p = putInt(p, end, r.dispW); p = putStr(p, end, "x"); p = putInt(p, end, r.dispH); }
  if (c.showCpu) { sep(); p = putStr(p, end, "CPU "); p = putInt(p, end, roundi(r.cpuBusiest)); p = putStr(p, end, "%"); }
  if (c.showTemp) {
    sep();
    if (r.tempC < -50) p = putStr(p, end, "--*C");
    else if (c.celsius) { p = putInt(p, end, roundi(r.tempC)); p = putStr(p, end, "*C"); }
    else { p = putInt(p, end, roundi(r.tempC * 9.f / 5.f + 32.f)); p = putStr(p, end, "*F"); }
  }
  return out[0] ? 1 : 0;
}

// ---- resolution check: what the game hands to the display, and which render targets it creates ----
constexpr int kFullW = 960, kFullH = 544;
class ResTracker {
 public:
  static constexpr int kMax = 6;
  struct Seen { int w = 0, h = 0; uint32_t count = 0; uint64_t lastUs = 0; };
  int w = 0, h = 0, prevW = 0, prevH = 0; uint32_t changes = 0; uint64_t changedUs = 0;
  Seen rt[kMax];
  // Call for every presented frame. A change is a different size from the previous frame; the very first frame is not a change.
  void display(int fw, int fh, uint64_t now) {
    if (fw <= 0 || fh <= 0) return;
    if (w != 0 && (fw != w || fh != h)) { prevW = w; prevH = h; ++changes; changedUs = now; }
    w = fw; h = fh;
  }
  // Call for every colour surface the game sets up (the buffers it renders into). Tiny surfaces are ignored.
  void target(int tw, int th, uint64_t now) {
    if (tw < 64 || th < 64 || tw > 4096 || th > 4096) return;
    int slot = -1;
    for (int i = 0; i < kMax; ++i) if (rt[i].count && rt[i].w == tw && rt[i].h == th) { slot = i; break; }
    if (slot < 0) {   // a new size: take a free slot, else replace the one seen longest ago
      for (int i = 0; i < kMax && slot < 0; ++i) if (!rt[i].count) slot = i;
      if (slot < 0) { slot = 0; for (int i = 1; i < kMax; ++i) if (rt[i].lastUs < rt[slot].lastUs) slot = i; }
      rt[slot] = Seen(); rt[slot].w = tw; rt[slot].h = th;
    }
    if (rt[slot].count < 0xFFFFFFF0u) ++rt[slot].count;
    rt[slot].lastUs = now;
  }
  // The render target set up most often (ties: the larger one). False if none seen. This is the game's main render buffer in almost every game.
  bool main(int& mw, int& mh) const {
    int best = -1;
    for (int i = 0; i < kMax; ++i) {
      if (!rt[i].count) continue;
      if (best < 0 || rt[i].count > rt[best].count || (rt[i].count == rt[best].count && rt[i].w * rt[i].h > rt[best].w * rt[best].h)) best = i;
    }
    if (best < 0) return false;
    mw = rt[best].w; mh = rt[best].h; return true;
  }
};

// ---- frame log rows and the "most intense minute" capture ----
struct LogRow { int secs = 0, avg = 0, low1 = 0, worstMs = 0, dispW = 0, dispH = 0, rw = 0, rh = 0, mhz = 0, cpu = 0; float tempC = -1.f; };
// One CSV row in the v2 format that Perf reads (include/zerog/frameadvice.h). Returns the length written (always ends in a newline when it fits).
inline int formatLogRow(char* out, int cap, const char* title, const LogRow& r) {
  char* p = out; char* e = out + cap; const int tenths = r.tempC > -50.f ? roundi(r.tempC * 10.f) : -10;
  p = putStr(p, e, "v2,"); p = putStr(p, e, title); p = putStr(p, e, ","); p = putInt(p, e, r.secs); p = putStr(p, e, ","); p = putInt(p, e, r.avg); p = putStr(p, e, ","); p = putInt(p, e, r.low1);
  p = putStr(p, e, ","); p = putInt(p, e, r.worstMs); p = putStr(p, e, ","); p = putInt(p, e, r.dispW); p = putStr(p, e, "x"); p = putInt(p, e, r.dispH);
  p = putStr(p, e, ","); p = putInt(p, e, r.rw); p = putStr(p, e, "x"); p = putInt(p, e, r.rh); p = putStr(p, e, ","); p = putInt(p, e, r.mhz); p = putStr(p, e, ","); p = putInt(p, e, r.cpu);
  p = putStr(p, e, ","); if (tenths < 0) p = putStr(p, e, "-1.0"); else { p = putInt(p, e, tenths / 10); p = putStr(p, e, "."); p = putInt(p, e, tenths % 10); }
  p = putStr(p, e, "\n"); return int(p - out);
}
// Keeps the most intense window of kRows consecutive rows (kRows x 5 s = one minute) seen in one session. Intense = frames dropping against the best average seen so far,
// a busy core, or a long frame. Rows are fed every 5 s; add() says when the kept window changed. A new window must beat the kept one by 10 % to replace it.
class BestWindow {
 public:
  static constexpr int kRows = 12;
  void reset() { n_ = head_ = bestN_ = 0; bestScore_ = 0.f; baseline_ = 20; }
  static float severity(const LogRow& r, int baseline) {
    const float b = float(baseline > 20 ? baseline : 20); auto c01 = [](float x) { return x < 0.f ? 0.f : (x > 1.f ? 1.f : x); };
    return c01(1.f - float(r.low1) / b) + 0.25f * c01(float(r.cpu) / 100.f) + 0.25f * c01(float(r.worstMs) / 250.f);
  }
  bool add(const LogRow& r) {
    if (r.avg > baseline_) baseline_ = r.avg;
    ring_[head_] = r; head_ = (head_ + 1) % kRows; if (n_ < kRows) ++n_;
    if (n_ < kRows) return false;
    float sum = 0.f; for (int i = 0; i < kRows; ++i) sum += severity(ring_[i], baseline_); const float score = sum / float(kRows);
    if (bestN_ == 0 || score > bestScore_ * 1.10f + 0.001f) { for (int i = 0; i < kRows; ++i) best_[i] = ring_[(head_ + i) % kRows]; bestN_ = kRows; bestScore_ = score; return true; }
    return false;
  }
  int count() const { return bestN_; }
  const LogRow& row(int i) const { return best_[i]; }
  float score() const { return bestScore_; }
 private:
  LogRow ring_[kRows], best_[kRows]; int n_ = 0, head_ = 0, bestN_ = 0, baseline_ = 20; float bestScore_ = 0.f;
};

// Text lines of the resolution page (uppercase, only drawable characters, no printf). Returns the number of lines written.
constexpr int kPageLines = 12, kPageCols = 44;
inline int formatResPage(const ResTracker& t, uint64_t now, char lines[kPageLines][kPageCols]) {
  int n = 0; auto L = [&]() -> char* { lines[n][0] = 0; return lines[n++]; };
  char* e; char* p;
  p = L(); putStr(p, p + kPageCols, "RESOLUTION CHECK");
  if (t.w <= 0) { p = L(); putStr(p, p + kPageCols, "NO FRAME SEEN YET"); return n; }
  p = L(); e = p + kPageCols; p = putStr(p, e, "DISPLAY FRAME  "); p = putInt(p, e, t.w); p = putStr(p, e, " x "); putInt(p, e, t.h);
  const int wp = roundi(100.f * float(t.w) / kFullW), hp = roundi(100.f * float(t.h) / kFullH), pp = roundi(100.f * float(t.w) * float(t.h) / (float(kFullW) * kFullH));
  p = L(); e = p + kPageCols; p = putInt(p, e, wp); p = putStr(p, e, "% WIDTH  "); p = putInt(p, e, hp); p = putStr(p, e, "% HEIGHT  "); p = putInt(p, e, pp); putStr(p, e, "% PIXELS");
  p = L(); putStr(p, p + kPageCols, (t.w == kFullW && t.h == kFullH) ? "FULL SIZE 960 x 544" : (t.w * t.h < kFullW * kFullH ? "SCALED DOWN - THE SCREEN STRETCHES IT" : "LARGER THAN THE SCREEN"));
  p = L(); putStr(p, p + kPageCols, "RENDER TARGETS THE GAME SET UP:");
  bool any = false, used[ResTracker::kMax] = {false, false, false, false, false, false};
  for (int k = 0; k < 3; ++k) {   // the three largest seen in the last 10 s
    int best = -1;
    for (int i = 0; i < ResTracker::kMax; ++i) if (!used[i] && t.rt[i].count && now - t.rt[i].lastUs < 10000000ull && (best < 0 || t.rt[i].w * t.rt[i].h > t.rt[best].w * t.rt[best].h)) best = i;
    if (best < 0) break;
    used[best] = true; any = true;
    p = L(); e = p + kPageCols; p = putStr(p, e, "  "); p = putInt(p, e, t.rt[best].w); p = putStr(p, e, " x "); p = putInt(p, e, t.rt[best].h); p = putStr(p, e, "   SEEN "); p = putInt(p, e, int(t.rt[best].count > 99999 ? 99999 : t.rt[best].count)); putStr(p, e, " TIMES");
  }
  if (!any) { p = L(); putStr(p, p + kPageCols, "  NONE SEEN (THIS GAME MAY SET THEM UP ONCE)"); }
  p = L(); e = p + kPageCols;
  if (t.changes == 0) putStr(p, e, "NO SIZE CHANGE SINCE THE HUD STARTED");
  else { p = putStr(p, e, "CHANGES: "); p = putInt(p, e, int(t.changes)); p = putStr(p, e, "  LAST "); p = putInt(p, e, int((now - t.changedUs) / 1000000ull)); p = putStr(p, e, " S AGO - WAS "); p = putInt(p, e, t.prevW); p = putStr(p, e, "x"); putInt(p, e, t.prevH); }
  return n;
}
inline void drawResPage(const Surface& s, const ResTracker& t, uint64_t now) {
  if (!s.px || s.width < 64 || s.height < 64 || s.pitchPx < s.width) return;
  char lines[kPageLines][kPageCols]; const int n = formatResPage(t, now, lines);
  int sc = s.width >= 600 ? 2 : 1; int widest = 0;
  for (int i = 0; i < n; ++i) { const int w = textWidth(lines[i], sc); if (w > widest) widest = w; }
  while (sc > 1 && widest + 24 > s.width) { --sc; widest = 0; for (int i = 0; i < n; ++i) { const int w = textWidth(lines[i], sc); if (w > widest) widest = w; } }
  const int lh = 10 * sc, pw = widest + 24, ph = n * lh + 16, x0 = (s.width - pw) / 2 > 0 ? (s.width - pw) / 2 : 0, y0 = (s.height - ph) / 2 > 0 ? (s.height - ph) / 2 : 0;
  fillRect(s, x0, y0, pw, ph, 0xFF000000u, 80);
  for (int i = 0; i < n; ++i) drawText(s, x0 + 12, y0 + 8 + i * lh, lines[i], sc, i == 0 ? kMagenta : 0xFFFFFFFFu, true);
}

// No background box: bold deep-magenta text with a thin dark edge, one line along the top of the screen.
// Frame-time graph: one bar per frame, newest on the right, 2 px wide. Full height = 50 ms; faint lines mark 16.7 ms and 33.3 ms.
constexpr int kGraphBars = 120, kGraphH = 30;
inline void drawGraph(const Surface& s, const FrameStats& fs, int x, int y, int scale) {
  if (!s.px || fs.count() < 2) return;
  const int bw = 2 * scale, w = kGraphBars * bw, h = kGraphH * scale;
  fillRect(s, x, y, w, h, 0xFF000000u, 55);
  for (int i = 0; i < kGraphBars; ++i) {
    const float ms = fs.ago(kGraphBars - 1 - i); if (ms <= 0.f) continue;
    int bh = int(ms / 50.f * float(h)); if (bh < 1) bh = 1; if (bh > h) bh = h;
    const uint32_t col = ms <= 18.5f ? 0xFF50D050u : (ms <= 34.f ? 0xFF00C0FFu : 0xFF2828E0u);
    fillRect(s, x + i * bw, y + h - bh, bw, bh, col, 100);
  }
  fillRect(s, x, y + h - int(16.7f / 50.f * float(h)), w, 1, 0xFFFFFFFFu, 30);
  fillRect(s, x, y + h - int(33.3f / 50.f * float(h)), w, 1, 0xFFFFFFFFu, 30);
}

inline void draw(const Surface& s, const Config& c, const Readout& r, const FrameStats* fs = nullptr) {
  if (!c.enabled || !s.px || s.width < 64 || s.height < 64 || s.pitchPx < s.width) return;
  char line[96]; const bool any = formatLine(c, r, line, sizeof line) != 0;
  const int sc = c.scale, margin = 8;
  int lineW = any ? textWidth(line, sc) + sc : 0;
  if (any) drawText(s, c.corner ? s.width - lineW - margin : margin, margin, line, sc, kMagenta, true);
  if (c.showGraph && fs) {
    const int gw = kGraphBars * 2 * sc, gx = c.corner ? s.width - gw - margin : margin, gy = margin + (any ? 7 * sc + 6 : 0);
    drawGraph(s, *fs, gx, gy, sc);
  }
}

// ---- dead-pixel concealment: the pixels you mark in the screen test are listed in pixels.txt ("D x y" for a dark dot). ----
// A dark dot is made less noticeable by raising its four neighbours a little. Nothing else on the screen is touched, and it only applies to a full-size 960 x 544 frame.
struct PixelList {
  static constexpr int kMax = 64;
  int n = 0; short x[kMax] = {}, y[kMax] = {};
  // Lines: "D 123 456". Anything else (comments, other kinds, bad numbers, out of range) is skipped.
  static PixelList parse(const char* t, size_t len) {
    PixelList l; size_t i = 0;
    while (i < len && l.n < kMax) {
      size_t e = i; while (e < len && t[e] != '\n') ++e;
      if (e - i >= 5 && (t[i] == 'D' || t[i] == 'd') && t[i + 1] == ' ') {
        size_t k = i + 2; long v[2] = {-1, -1}; int got = 0;
        while (k < e && got < 2) { while (k < e && t[k] == ' ') ++k; long a = 0; int dg = 0; while (k < e && t[k] >= '0' && t[k] <= '9' && dg < 5) { a = a * 10 + (t[k] - '0'); ++k; ++dg; } if (!dg) break; v[got++] = a; }
        if (got == 2 && v[0] < kFullW && v[1] < kFullH) { l.x[l.n] = short(v[0]); l.y[l.n] = short(v[1]); ++l.n; }
      }
      i = e + 1;
    }
    return l;
  }
};
inline void conceal(const Surface& s, const PixelList& pl, int strength) {
  if (!s.px || strength < 1 || strength > 3 || s.width != kFullW || s.height != kFullH || s.pitchPx < s.width) return;
  const int boost = strength == 1 ? 12 : (strength == 2 ? 25 : 40);   // percent added to each neighbour
  static const int dx[4] = {-1, 1, 0, 0}, dy[4] = {0, 0, -1, 1};
  for (int i = 0; i < pl.n; ++i) for (int k = 0; k < 4; ++k) {
    const int x = pl.x[i] + dx[k], y = pl.y[i] + dy[k]; if (x < 0 || y < 0 || x >= s.width || y >= s.height) continue;
    uint32_t& px = s.px[size_t(y) * size_t(s.pitchPx) + size_t(x)]; uint32_t out = px & 0xFF000000u;
    for (int sh = 0; sh <= 16; sh += 8) { uint32_t c = (px >> sh) & 255u; c += c * uint32_t(boost) / 100u; if (c > 255u) c = 255u; out |= c << sh; }
    px = out;
  }
}

}  // namespace hud
}  // namespace zerog
