// Settings rows for the HUD app (platform-free, tested on the PC).
#pragma once
#include "zerog/hud.h"
namespace zghudapp {
using zerog::hud::Config;
enum { R_ENABLE, R_FPS, R_CPU, R_TEMP, R_LOW, R_GRAPH, R_RES, R_CONCEAL, R_LOG, R_CELSIUS, R_SIDE, R_SCALE, R_SAVE, R_COUNT };
inline const char* const kNames[R_COUNT] = {"HUD on", "Show FPS", "Show CPU load", "Show temperature", "Show 1% low + worst frame", "Show frame-time graph", "Show resolution", "Hide dead pixels", "Frame log for Perf", "Celsius", "Side", "Size", "Save"};
inline void valueText(const Config& c, int id, char* o, size_t n) {
  auto onoff = [&](int v) { std::snprintf(o, n, "%s", v ? "ON" : "off"); };
  switch (id) {
    case R_ENABLE: onoff(c.enabled); break; case R_FPS: onoff(c.showFps); break; case R_CPU: onoff(c.showCpu); break; case R_TEMP: onoff(c.showTemp); break; case R_RES: onoff(c.showRes); break; case R_LOW: onoff(c.showLow); break; case R_GRAPH: onoff(c.showGraph); break; case R_LOG: std::snprintf(o, n, "%s", c.logFrames == 1 ? "best minute" : (c.logFrames == 2 ? "all (every 5 s)" : "off")); break;
    case R_CONCEAL: { static const char* const names[4] = {"off", "low", "medium", "high"}; std::snprintf(o, n, "%s", names[c.conceal & 3]); break; }
    case R_CELSIUS: std::snprintf(o, n, "%s", c.celsius ? "Celsius" : "Fahrenheit"); break;
    case R_SIDE: std::snprintf(o, n, "%s", c.corner ? "top right" : "top left"); break; case R_SCALE: std::snprintf(o, n, "%dx", c.scale); break; default: o[0] = 0;
  }
}
// dir: -1/+1 left/right, 0 = cross. Returns true if the config changed.
inline bool adjust(Config& c, int id, int dir) {
  auto flip = [&](uint8_t& v) { v = v ? 0 : 1; return true; };
  switch (id) {
    case R_ENABLE: return flip(c.enabled); case R_FPS: return flip(c.showFps); case R_CPU: return flip(c.showCpu); case R_TEMP: return flip(c.showTemp); case R_RES: return flip(c.showRes); case R_LOW: return flip(c.showLow); case R_GRAPH: return flip(c.showGraph); case R_LOG: { int v = c.logFrames + (dir < 0 ? -1 : 1); if (v > 2) v = 0; if (v < 0) v = 2; c.logFrames = uint8_t(v); return true; }
    case R_CONCEAL: { int v = c.conceal + (dir < 0 ? -1 : 1); if (v > 3) v = 0; if (v < 0) v = 3; c.conceal = uint8_t(v); return true; }
    case R_CELSIUS: return flip(c.celsius); case R_SIDE: return flip(c.corner);
    case R_SCALE: { int v = c.scale + (dir < 0 ? -1 : 1); if (v > 3) v = dir == 0 ? 1 : 3; if (v < 1) v = 1; c.scale = uint8_t(v); return true; }
  }
  return false;
}
}  // namespace zghudapp
