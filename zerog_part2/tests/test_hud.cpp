// Tests for include/zerog/hud.h
#include <chrono>
#include <vector>
#include <cmath>
#include "harness.h"
#include "zerog/hud.h"
using namespace zerog::hud;

void run_hud() {
  // HU1 fps meter: steady rates, stall, irregular frames
  { FpsMeter m; uint64_t t = 1000; for (int i = 0; i < 200; ++i) { t += 16667; m.frame(t); }
    const float a = m.fps(t);
    FpsMeter m30; t = 5; for (int i = 0; i < 100; ++i) { t += 33333; m30.frame(t); }
    FpsMeter mj; t = 5; for (int i = 0; i < 200; ++i) { t += (i % 10 == 9) ? 50000 : 16000; mj.frame(t); }
    TRUE_("HU1a", "hud", "60 fps stream reads 59.5..60.5", a > 59.5f && a < 60.5f);
    TRUE_("HU1b", "hud", "30 fps stream reads 29.5..30.5", m30.fps(t) > 29.5f && m30.fps(100000000ull) == 0.f);
    TRUE_("HU1c", "hud", "no frame for >1 s reads 0 (menu/loading)", m.fps(t + 1100000) == 0.f);
    TRUE_("HU1d", "hud", "the slowest frame in the window is reported (50 ms hitch)", mj.worstFrameMs() > 49.f && mj.worstFrameMs() < 51.f);
    FpsMeter z; z.frame(0); z.frame(0); z.frame(10);
    TRUE_("HU1e", "hud", "zero or repeated timestamps do not crash or divide by zero", std::isfinite(z.fps(10))); }
  // HU2 cpu meter
  { CpuMeter m; uint64_t idle[4] = {0, 0, 0, 0}; uint64_t t = 1000000;
    m.sample(t, idle, 0xF);
    t += 500000; idle[0] += 250000; idle[1] += 500000; idle[2] += 0; idle[3] += 400000;
    m.sample(t, idle, 0x7);   // core 3 not available to the game
    TRUE_("HU2a", "hud", "per-core load from idle deltas: 50, 0, 100", std::fabs(m.core(0) - 50) < 0.1f && std::fabs(m.core(1)) < 0.1f && std::fabs(m.core(2) - 100) < 0.1f);
    TRUE_("HU2b", "hud", "an unavailable core is excluded (-1) from the average", m.core(3) < 0 && std::fabs(m.average() - 50) < 0.1f && std::fabs(m.busiest() - 100) < 0.1f);
    uint64_t back[4] = {0, 0, 0, 0}; m.sample(t + 500000, back, 0xF);   // counters went backwards
    bool ok = true; for (int i = 0; i < 4; ++i) ok = ok && m.core(i) >= 0 && m.core(i) <= 100;
    TRUE_("HU2c", "hud", "counters that go backwards give a value in 0..100, not garbage", ok);
    uint64_t huge[4] = {1u << 30, 1u << 30, 1u << 30, 1u << 30}; m.sample(t + 600000, huge, 0xF);
    TRUE_("HU2d", "hud", "idle time larger than elapsed time clamps to 0 %", m.core(0) == 0.f); }
  // HU3 font table
  { int n; const Glyph* g = glyphTable(&n); bool ok = n > 30;
    for (int i = 0; i < n; ++i) for (int r = 0; r < 7; ++r) ok = ok && g[i].rows[r] && std::strlen(g[i].rows[r]) == 5;
    bool uniq = true; for (int i = 0; i < n; ++i) for (int j = i + 1; j < n; ++j) uniq = uniq && g[i].ch != g[j].ch;
    TRUE_("HU3a", "hud", "every glyph is 5 wide x 7 tall and characters are unique", ok && uniq);
    bool distinct = true; for (int i = 0; i < n; ++i) for (int j = i + 1; j < n; ++j) { bool same = true; for (int r = 0; r < 7; ++r) same = same && !std::strcmp(g[i].rows[r], g[j].rows[r]); distinct = distinct && !same; }
    TRUE_("HU3b", "hud", "no two glyph shapes are identical", distinct); }
  // HU4 text formatting only uses characters that have glyphs
  { Config c; Readout r; r.fps = 59.6f; r.cpuBusiest = 87.4f; r.tempC = 38.2f; bool ok = true; char line[64];
    for (int cel = 0; cel < 2; ++cel) for (int mask = 1; mask < 8; ++mask) {
      c.celsius = cel; c.showFps = mask & 1; c.showCpu = (mask >> 1) & 1; c.showTemp = (mask >> 2) & 1;
      ok = ok && formatLine(c, r, line, sizeof line) == 1; for (const char* p = line; *p; ++p) ok = ok && findGlyph(*p); }
    TRUE_("HU4a", "hud", "all 14 item/unit combinations use only drawable characters", ok);
    c = Config(); formatLine(c, r, line, sizeof line);
    TRUE_("HU4b", "hud", "default line reads '60 FPS  CPU 87%  38*C' (no GPU item)", !std::strcmp(line, "60 FPS  CPU 87%  38*C"));
    c.celsius = 0; formatLine(c, r, line, sizeof line); TRUE_("HU4c", "hud", "Fahrenheit conversion (38.2 C = 101 F)", std::strstr(line, "101*F") != nullptr);
    c.celsius = 1; r.tempC = -100; formatLine(c, r, line, sizeof line); TRUE_("HU4d", "hud", "missing temperature shows a placeholder", std::strstr(line, "--*C") != nullptr);
    c.showFps = c.showCpu = c.showTemp = 0; TRUE_("HU4e", "hud", "nothing enabled draws nothing", formatLine(c, r, line, sizeof line) == 0); }
  // HU5 drawing never writes outside the surface; the result has magenta text and no background box
  { bool ok = true; int drawn = 0, boxed = 0;
    const int sizes[][2] = {{960, 544}, {640, 368}, {64, 64}, {100, 70}};
    for (auto& sz : sizes) for (int side = 0; side < 2; ++side) for (int scale = 1; scale <= 3; ++scale) {
      const int w = sz[0], h = sz[1], pitch = ((w + 63) / 64) * 64 + 64, guard = 4096;
      std::vector<uint32_t> buf(size_t(guard) + size_t(pitch) * h + guard, 0x12345678u);
      Surface s{buf.data() + guard, w, h, pitch};
      Config c; c.corner = uint8_t(side); c.scale = uint8_t(scale); Readout r; r.fps = 60; r.cpuBusiest = 100; r.tempC = 45;
      draw(s, c, r);
      for (int i = 0; i < guard; ++i) ok = ok && buf[size_t(i)] == 0x12345678u && buf[buf.size() - 1 - size_t(i)] == 0x12345678u;
      for (int y = 0; y < h; ++y) for (int x = w; x < pitch; ++x) ok = ok && buf[size_t(guard) + size_t(y) * pitch + x] == 0x12345678u;
      bool any = false, mag = false; for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) { uint32_t v = buf[size_t(guard) + size_t(y) * pitch + x]; if (v != 0x12345678u) { any = true; if (v == kMagenta) mag = true; else if (v != kOutline) ++boxed; } }
      drawn += any && mag; }
    TRUE_("HU5a", "hud", "no write outside the visible area, across 4 sizes x 2 sides x 3 scales", ok);
    TRUE_("HU5b", "hud", "it draws magenta text in every case", drawn == 4 * 2 * 3);
    TRUE_("HU5c", "hud", "only magenta and the dark edge are written: no background box, no grey", boxed == 0); }
  // HU5d text is bold: every lit glyph pixel is smeared sideways, so a 1 px vertical stroke is at least 2 px wide
  { std::vector<uint32_t> buf(64 * 64, 0); Surface s{buf.data(), 64, 64, 64}; drawText(s, 10, 10, "1", 1, kMagenta, false);
    int minRun = 99; for (int y = 10; y < 17; ++y) { int run = 0, best = 99; for (int x = 0; x < 64; ++x) { if (buf[size_t(y) * 64 + x] == kMagenta) ++run; else if (run) { best = std::min(best, run); run = 0; } } if (best < minRun) minRun = best; }
    TRUE_("HU5d", "hud", "strokes are at least 2 px wide (bold)", minRun >= 2); }
  // HU6 fillRect clipping with extreme rectangles; disabled / bad surfaces
  { std::vector<uint32_t> buf(64 * 64, 0); Surface s{buf.data(), 64, 64, 64};
    fillRect(s, -1000, -1000, 5000, 5000, 0xFFFFFFFFu, 100); bool all = true; for (uint32_t v : buf) all = all && v == 0xFFFFFFFFu;
    fillRect(s, 60, 60, 1 << 28, 1 << 28, 0xFF000000u, 50); fillRect(s, 1 << 30, 5, 10, 10, 0, 100); fillRect(s, -5, -5, -5, -5, 0, 100);
    TRUE_("HU6a", "hud", "huge, negative and far-off rectangles are clipped safely", all);
    std::vector<uint32_t> b2(64 * 64, 7); Surface s2{b2.data(), 64, 64, 64}; Config c; c.enabled = 0; draw(s2, c, Readout());
    Surface bad{nullptr, 960, 544, 960}; c.enabled = 1; draw(bad, c, Readout()); Surface small{b2.data(), 32, 32, 32}; draw(small, c, Readout());
    Surface badPitch{b2.data(), 64, 64, 10}; draw(badPitch, c, Readout()); bool same = true; for (uint32_t v : b2) same = same && v == 7;
    TRUE_("HU6b", "hud", "disabled, null, tiny or inconsistent surfaces are left untouched", same); }
  // HU7 config
  { Config c; c.magic = 5; c.corner = 9; c.scale = 0; sanitize(c);
    Config d; d.scale = 7; d.corner = 1; sanitize(d);
    TRUE_("HU7", "hud", "sanitize resets a wrong header and clamps side and size", c.magic == kHudMagic && c.corner == 0 && c.scale == 1 && d.scale == 3 && d.corner == 1); }
  // HU8 PC cost of one overlay draw
  { std::vector<uint32_t> buf(960 * 544, 0); Surface s{buf.data(), 960, 544, 960}; Config c; Readout r; r.fps = 60; r.cpuBusiest = 50; r.tempC = 36;
    auto t0 = std::chrono::steady_clock::now(); for (int i = 0; i < 200; ++i) draw(s, c, r); double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / 200;
    INFO_("HU8", "hud", "PC cost of one overlay draw (scale 1)", us, "us"); }
  // HU13 main render target
  { ResTracker t; int w = 0, h = 0; TRUE_("HU13a", "hud", "no render target seen gives false and leaves the outputs alone", !t.main(w, h) && w == 0 && h == 0);
    for (int i = 0; i < 3; ++i) t.target(960, 544, 1000); for (int i = 0; i < 9; ++i) t.target(720, 408, 2000); t.target(512, 512, 3000);
    TRUE_("HU13b", "hud", "the most often used render target is the main one", t.main(w, h) && w == 720 && h == 408);
    ResTracker u; u.target(480, 272, 1); u.target(960, 544, 2); TRUE_("HU13c", "hud", "on a tie the larger target wins", u.main(w, h) && w == 960 && h == 544); }
  // HU9 resolution tracker and page
  { ResTracker t; t.display(960, 544, 1000); t.display(960, 544, 2000);
    TRUE_("HU9a", "hud", "first frame and repeated size are not changes", t.changes == 0 && t.w == 960 && t.h == 544);
    t.display(720, 408, 5000000);
    TRUE_("HU9b", "hud", "a different size counts one change and remembers the previous size", t.changes == 1 && t.prevW == 960 && t.prevH == 544 && t.w == 720 && t.h == 408 && t.changedUs == 5000000);
    t.display(0, 0, 6000000); t.display(-5, 10, 6000000);
    TRUE_("HU9c", "hud", "zero or negative sizes are ignored", t.changes == 1 && t.w == 720);
    ResTracker r; for (int k = 0; k < 500; ++k) r.target(960, 544, 100 + k); r.target(32, 32, 1); r.target(5000, 100, 1); r.target(100, 100000, 1);
    int slots = 0; for (int k = 0; k < ResTracker::kMax; ++k) if (r.rt[k].count) ++slots;
    TRUE_("HU9d", "hud", "render targets are counted per size; tiny and absurd sizes are ignored", slots == 1 && r.rt[0].count == 500);
    ResTracker q; for (int k = 0; k < 40; ++k) q.target(100 + k, 100 + k, 1000 + k);
    int used = 0; bool newest = false; for (int k = 0; k < ResTracker::kMax; ++k) { if (q.rt[k].count) ++used; if (q.rt[k].w == 139) newest = true; }
    TRUE_("HU9e", "hud", "more distinct sizes than slots never overflows and keeps the newest", used == ResTracker::kMax && newest); }
  { bool ok = true; char lines[kPageLines][kPageCols];
    const int sizes[][2] = {{960, 544}, {720, 408}, {640, 368}, {1280, 720}, {64, 64}};
    for (auto& sz : sizes) { ResTracker t; t.display(sz[0], sz[1], 1000); t.display(sz[0] == 960 ? 720 : 960, 544, 2000000); t.display(sz[0], sz[1], 3000000);
      t.target(960, 544, 4000000); t.target(sz[0], sz[1], 4000000); t.target(320, 180, 4000000);
      const int n = formatResPage(t, 5000000, lines); ok = ok && n >= 5 && n <= kPageLines;
      for (int i = 0; i < n; ++i) for (const char* p = lines[i]; *p; ++p) ok = ok && findGlyph(*p); }
    TRUE_("HU9f", "hud", "page lines use only drawable characters and fit the line limits", ok);
    ResTracker t; t.display(720, 408, 10); formatResPage(t, 20, lines);
    TRUE_("HU9g", "hud", "720x408 reads as 75% width, 75% height, 56% pixels, scaled down", std::strstr(lines[2], "75% WIDTH  75% HEIGHT  56% PIXELS") && std::strstr(lines[3], "SCALED DOWN"));
    ResTracker f; f.display(960, 544, 10); formatResPage(f, 20, lines);
    TRUE_("HU9h", "hud", "960x544 reads as full size", std::strstr(lines[3], "FULL SIZE") != nullptr);
    ResTracker e; const int n = formatResPage(e, 20, lines);
    TRUE_("HU9i", "hud", "before any frame the page says so instead of showing zeros", n == 2 && std::strstr(lines[1], "NO FRAME")); }
  { bool ok = true; int drawn = 0;
    const int sizes[][2] = {{960, 544}, {640, 368}, {64, 64}, {100, 70}, {720, 408}};
    for (auto& sz : sizes) { const int w = sz[0], h = sz[1], pitch = ((w + 63) / 64) * 64 + 64, guard = 4096;
      std::vector<uint32_t> buf(size_t(guard) + size_t(pitch) * h + guard, 0x12345678u); Surface s{buf.data() + guard, w, h, pitch};
      ResTracker t; t.display(w, h, 1); t.target(w, h, 2); drawResPage(s, t, 3);
      for (int i = 0; i < guard; ++i) ok = ok && buf[size_t(i)] == 0x12345678u && buf[buf.size() - 1 - size_t(i)] == 0x12345678u;
      for (int y = 0; y < h; ++y) for (int x = w; x < pitch; ++x) ok = ok && buf[size_t(guard) + size_t(y) * pitch + x] == 0x12345678u;
      for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (buf[size_t(guard) + size_t(y) * pitch + x] != 0x12345678u) ++drawn; }
    TRUE_("HU9j", "hud", "the resolution page never writes outside the frame, even on tiny frames, and does draw", ok && drawn > 1000); }
  // HU10 resolution item on the HUD line
  { Config c; Readout r; r.fps = 60; r.cpuBusiest = 10; r.tempC = 30; r.dispW = 720; r.dispH = 408; char line[64];
    formatLine(c, r, line, sizeof line); const bool offByDefault = !std::strstr(line, "720");
    c.showRes = 1; formatLine(c, r, line, sizeof line);
    TRUE_("HU10a", "hud", "resolution is off by default and shows as 720x408 when switched on", offByDefault && std::strstr(line, "720x408") != nullptr);
    bool ok = true; for (const char* p = line; *p; ++p) ok = ok && findGlyph(*p);
    TRUE_("HU10b", "hud", "the line with resolution uses only drawable characters", ok);
    unsigned char raw[sizeof(Config)] = {0}; Config old; std::memcpy(&old, raw, sizeof old); old.magic = kHudMagic; old.scale = 1; old.enabled = 1; sanitize(old);
    TRUE_("HU10c", "hud", "a config file saved before this feature (zeros in the new byte) loads with resolution off", old.showRes == 0 && sizeof(Config) == 16); }
  // HU11 frame statistics
  { FrameStats f; uint64_t t = 1000; for (int i = 0; i < 600; ++i) { t += 16667; f.frame(t); } f.update();
    TRUE_("HU11a", "hud", "steady 60 fps: average 60, 1% low 60, worst 16.7 ms", std::fabs(f.avgFps() - 60.f) < 1.f && std::fabs(f.low1Fps() - 60.f) < 3.f && std::fabs(f.worstMs() - 16.7f) < 0.3f);
    FrameStats g; t = 1000; for (int i = 0; i < 600; ++i) { t += (i % 50 == 25) ? 50000 : 16667; g.frame(t); } g.update();
    TRUE_("HU11b", "hud", "a 50 ms hitch every 50 frames: average stays near 55 but the 1% low drops to about 20 and worst is 50 ms", g.avgFps() > 48.f && g.avgFps() < 58.f && g.low1Fps() > 17.f && g.low1Fps() < 23.f && std::fabs(g.worstMs() - 50.f) < 0.6f);
    FrameStats h; t = 1000; for (int i = 0; i < 5; ++i) { t += 16667; h.frame(t); } h.update();
    TRUE_("HU11c", "hud", "fewer than 10 frames gives no numbers instead of nonsense", h.low1Fps() == 0.f && h.worstMs() == 0.f);
    FrameStats w; t = 5; for (int i = 0; i < 2500; ++i) { t += 1 + (i * 7919u) % 400000; w.frame(t); } w.update();
    TRUE_("HU11d", "hud", "2500 random frame gaps (up to 0.4 s) keep every number finite and the window at 600 frames", w.count() == 600 && std::isfinite(w.avgFps()) && std::isfinite(w.low1Fps()) && w.low1Fps() <= w.avgFps() + 0.01f && w.worstMs() <= 400.1f);
    FrameStats z; z.frame(0); z.frame(0); z.frame(0); for (int i = 0; i < 30; ++i) z.frame(10); z.update();
    TRUE_("HU11e", "hud", "repeated timestamps do not divide by zero", std::isfinite(z.avgFps()) && std::isfinite(z.low1Fps()));
    FrameStats r; t = 1000; for (int i = 0; i < 100; ++i) { t += 16667; r.frame(t); } r.idleReset(t + 3000000);
    TRUE_("HU11f", "hud", "a pause of over 2 s starts a fresh window (menu or loading screen)", r.count() == 0);
    TRUE_("HU11g", "hud", "ago(0) is the newest frame and out-of-range asks return 0", std::fabs(f.ago(0) - 16.7f) < 0.2f && f.ago(-1) == 0.f && f.ago(600) == 0.f); }
  { Config c; c.showLow = 1; Readout r; r.fps = 60; r.cpuBusiest = 10; r.tempC = 30; r.low1 = 41.6f; r.worstMs = 38.2f; char line[96]; formatLine(c, r, line, sizeof line);
    bool ok = true; for (const char* p = line; *p; ++p) ok = ok && findGlyph(*p);
    TRUE_("HU11h", "hud", "the line reads '60 FPS  1% 42  WORST 38MS  CPU 10%  30*C' and is drawable", !std::strcmp(line, "60 FPS  1% 42  WORST 38MS  CPU 10%  30*C") && ok);
    Config d; Readout n; n.fps = 60; formatLine(d, n, line, sizeof line);
    TRUE_("HU11i", "hud", "1% low is off by default and left out when there is no data", !std::strstr(line, "1%") && (c.showLow = 1, n.low1 = 0.f, formatLine(c, n, line, sizeof line), !std::strstr(line, "1%"))); }
  { bool ok = true; int drawn = 0;
    const int sizes[][2] = {{960, 544}, {640, 368}, {64, 64}, {130, 70}};
    for (auto& sz : sizes) for (int side = 0; side < 2; ++side) for (int scale = 1; scale <= 3; ++scale) {
      const int w = sz[0], h = sz[1], pitch = ((w + 63) / 64) * 64 + 64, guard = 4096;
      std::vector<uint32_t> buf(size_t(guard) + size_t(pitch) * h + guard, 0x12345678u); Surface s{buf.data() + guard, w, h, pitch};
      FrameStats fs; uint64_t t = 1000; for (int i = 0; i < 300; ++i) { t += (i % 7 == 0) ? 40000 : 16667; fs.frame(t); } fs.update();
      Config c; c.corner = uint8_t(side); c.scale = uint8_t(scale); c.showGraph = 1; c.showLow = 1; Readout r; r.fps = 55; r.low1 = 30; r.worstMs = 40;
      draw(s, c, r, &fs);
      for (int i = 0; i < guard; ++i) ok = ok && buf[size_t(i)] == 0x12345678u && buf[buf.size() - 1 - size_t(i)] == 0x12345678u;
      for (int y = 0; y < h; ++y) for (int x = w; x < pitch; ++x) ok = ok && buf[size_t(guard) + size_t(y) * pitch + x] == 0x12345678u;
      for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (buf[size_t(guard) + size_t(y) * pitch + x] != 0x12345678u) ++drawn; }
    TRUE_("HU11j", "hud", "the graph never draws outside the frame at any size, side or scale, and does draw", ok && drawn > 500); }
  // HU12 dead-pixel list and concealment
  { const char* t = "# comment\nD 10 20\nd 959 543\nD 960 5\nD 5 544\nB 7 7\nD abc 3\nD 100\nD -1 4\nD 12345678 1\nD 480 272 extra\n";
    PixelList l = PixelList::parse(t, std::strlen(t));
    TRUE_("HU12a", "hud", "the list keeps valid dark-pixel lines and skips comments, other kinds, bad numbers and off-screen values", l.n == 3 && l.x[0] == 10 && l.y[0] == 20 && l.x[1] == 959 && l.y[1] == 543 && l.x[2] == 480 && l.y[2] == 272);
    std::string many; for (int i = 0; i < 200; ++i) many += "D 1 1\n"; PixelList m = PixelList::parse(many.data(), many.size());
    TRUE_("HU12b", "hud", "the list never holds more than 64 pixels", m.n == PixelList::kMax);
    TRUE_("HU12c", "hud", "an empty or cut-off file is fine", PixelList::parse("", 0).n == 0 && PixelList::parse("D 1", 3).n == 0 && PixelList::parse(nullptr, 0).n == 0); }
  { const int w = 960, h = 544, pitch = 1024; std::vector<uint32_t> buf(size_t(pitch) * h, 0xFF404040u); Surface s{buf.data(), w, h, pitch};
    PixelList l; l.n = 2; l.x[0] = 100; l.y[0] = 100; l.x[1] = 0; l.y[1] = 0;
    conceal(s, l, 2);
    auto at = [&](int x, int y) { return buf[size_t(y) * pitch + x]; };
    const uint32_t lifted = 0xFF000000u | (0x40u + 0x40u * 25u / 100u) * 0x010101u;
    bool ok = at(99, 100) == lifted && at(101, 100) == lifted && at(100, 99) == lifted && at(100, 101) == lifted && at(100, 100) == 0xFF404040u && at(1, 0) == lifted && at(0, 1) == lifted;
    int changed = 0; for (size_t i = 0; i < buf.size(); ++i) if (buf[i] != 0xFF404040u) ++changed;
    TRUE_("HU12d", "hud", "only the four neighbours of a flagged pixel are lifted (25 % at medium); the pixel itself and the rest are untouched, edges are safe", ok && changed == 6);
    std::vector<uint32_t> b2(size_t(pitch) * h, 0xFFF0F0F0u); Surface s2{b2.data(), w, h, pitch}; conceal(s2, l, 3);
    TRUE_("HU12e", "hud", "bright neighbours clamp at 255 instead of wrapping", b2[size_t(100) * pitch + 99] == 0xFFFFFFFFu);
    std::vector<uint32_t> b3(size_t(pitch) * h, 0xFF404040u); Surface s3{b3.data(), 640, 368, pitch}; conceal(s3, l, 2); conceal(s, l, 0); conceal(s, l, 9);
    int c3 = 0; for (size_t i = 0; i < b3.size(); ++i) if (b3[i] != 0xFF404040u) ++c3;
    TRUE_("HU12f", "hud", "off, invalid strength and any frame other than 960 x 544 do nothing", c3 == 0); }
}
