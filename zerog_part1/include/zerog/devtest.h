// Logic for ZERO-G TEST: stick rest/drift measurement, the list of marked screen pixels, and the pixel cursor. Platform-free, tested on the PC.
// The pixel list file (ux0:data/zerog_hud/pixels.txt) uses "D x y" (dark dot) and "B x y" (stuck bright). The HUD only reads the D lines.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>
#include "hud.h"

namespace zerog {
namespace devtest {

// ---- sticks: leave them alone for a few seconds and see how far from centre (128) they sit ----
struct StickRest {
  static constexpr float kSeconds = 5.f;
  float t = 0.f; int n = 0; long sx = 0, sy = 0; int minX = 255, maxX = 0, minY = 255, maxY = 0; bool running = false;
  void start() { *this = StickRest(); running = true; }
  void feed(int x, int y, float dt) {   // x, y are the raw 0..255 stick values
    if (!running) return;
    x = std::max(0, std::min(255, x)); y = std::max(0, std::min(255, y));
    ++n; sx += x; sy += y; minX = std::min(minX, x); maxX = std::max(maxX, x); minY = std::min(minY, y); maxY = std::max(maxY, y);
    t += dt; if (t >= kSeconds) running = false;
  }
  bool done() const { return !running && n > 0 && t >= kSeconds; }
  float meanX() const { return n ? float(sx) / float(n) : 128.f; }
  float meanY() const { return n ? float(sy) / float(n) : 128.f; }
  // The biggest distance from centre seen on either axis. A moved stick shows up here as a large number, so the result is only meaningful hands-off.
  int worst() const { return n ? std::max(std::max(std::abs(maxX - 128), std::abs(minX - 128)), std::max(std::abs(maxY - 128), std::abs(minY - 128))) : 0; }
  int centreOffset() const { return int(std::max(std::fabs(meanX() - 128.f), std::fabs(meanY() - 128.f)) + 0.5f); }
};
// 0 = fine, 1 = slight drift, 2 = drifting (games with a small dead zone will see it). Limits are rules of thumb, not a Sony specification.
inline int driftClass(int worstOffset) { return worstOffset <= 6 ? 0 : (worstOffset <= 14 ? 1 : 2); }
inline const char* driftText(int cls) { return cls == 0 ? "OK: the stick rests at centre" : (cls == 1 ? "SLIGHT DRIFT: a game with no dead zone may creep" : "DRIFTING: the stick does not return to centre"); }

// ---- marked pixels ----
struct Mark { char kind; short x, y; };   // kind 'D' = dark dot, 'B' = stuck bright
constexpr int kMaxMarks = 64;
inline bool addMark(std::vector<Mark>& m, char kind, int x, int y) {
  if ((kind != 'D' && kind != 'B') || x < 0 || y < 0 || x >= hud::kFullW || y >= hud::kFullH) return false;
  for (Mark& e : m) if (e.x == x && e.y == y) { e.kind = kind; return true; }   // the same pixel marked again only changes its kind
  if (int(m.size()) >= kMaxMarks) return false;
  m.push_back({kind, short(x), short(y)}); return true;
}
// Removes the marks within `r` pixels of (x, y). Returns how many.
inline int removeNear(std::vector<Mark>& m, int x, int y, int r) {
  const size_t before = m.size();
  m.erase(std::remove_if(m.begin(), m.end(), [&](const Mark& e) { return std::abs(e.x - x) <= r && std::abs(e.y - y) <= r; }), m.end());
  return int(before - m.size());
}
inline std::string serialize(const std::vector<Mark>& m) {
  std::string s = "# ZERO-G TEST pixel list. D = dark dot (the HUD can hide it), B = stuck bright (information only)\n";
  for (const Mark& e : m) { s += e.kind; s += ' '; s += std::to_string(e.x); s += ' '; s += std::to_string(e.y); s += '\n'; }
  return s;
}
inline std::vector<Mark> parse(const std::string& t) {
  std::vector<Mark> m; size_t i = 0;
  while (i < t.size()) {
    size_t e = t.find('\n', i); if (e == std::string::npos) e = t.size();
    const std::string l = t.substr(i, e - i); i = e + 1;
    if (l.size() < 5 || (l[0] != 'D' && l[0] != 'B') || l[1] != ' ') continue;
    char* end = nullptr; const long x = std::strtol(l.c_str() + 2, &end, 10); if (end == l.c_str() + 2 || *end != ' ') continue;
    char* end2 = nullptr; const long y = std::strtol(end + 1, &end2, 10); if (end2 == end + 1) continue;
    addMark(m, l[0], int(x), int(y));
  }
  return m;
}

// ---- pixel cursor ----
inline void moveCursor(int& x, int& y, int dx, int dy) { x = std::max(0, std::min(hud::kFullW - 1, x + dx)); y = std::max(0, std::min(hud::kFullH - 1, y + dy)); }

}  // namespace devtest
}  // namespace zerog
