// ZERO-G calibration core (no platform calls): stick centre/deadzone/range correction and gyro/accelerometer offsets.
// The Vita plugin (vita/calib/zgcal.cpp) applies Calib to the controller and motion data a game reads; the LAB app measures and saves it.
// Honest limits: the correction is a software offset and deadzone, not a hardware repair. Orientation fields that the system computes itself
// (quaternion, rotation matrix) are not touched, only acceleration and angular velocity.
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>

namespace zerog { namespace cal {

struct Stick {   // one analogue stick, counts 0..255 (128 = centre)
  uint8_t cx = 128, cy = 128;   // measured rest position
  uint8_t dead = 0;             // deadzone half-width in counts, per axis
  uint8_t loX = 0, hiX = 255, loY = 0, hiY = 255;   // measured extremes (so a full push reaches 0 / 255)
  uint8_t pad = 0;
};

inline int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

// One axis: inside the deadzone -> 128. Outside, each side is stretched so that centre+dead -> 128 and the measured extreme -> 0 or 255.
inline uint8_t mapAxis(int v, int centre, int dead, int lo, int hi) {
  const int d = v - centre;
  if (d >= -dead && d <= dead) return 128;
  if (d > 0) { const int span = hi - centre - dead; if (span < 20) return uint8_t(clampi(v, 0, 255)); return uint8_t(clampi(128 + ((d - dead) * 127 + span / 2) / span, 128, 255)); }
  const int span = centre - lo - dead; if (span < 20) return uint8_t(clampi(v, 0, 255));
  return uint8_t(clampi(128 - ((-d - dead) * 128 + span / 2) / span, 0, 128));
}
// A stick setting is only used when it is plausible; anything else is ignored so a damaged file can never lock a stick.
inline bool sane(const Stick& s) {
  return s.cx >= 88 && s.cx <= 168 && s.cy >= 88 && s.cy <= 168 && s.dead <= 40 && s.loX + 60 <= s.cx && s.hiX >= s.cx + 60 && s.loY + 60 <= s.cy && s.hiY >= s.cy + 60;
}
inline void applyStick(const Stick& s, uint8_t& x, uint8_t& y) {
  if (!sane(s)) return;
  x = mapAxis(x, s.cx, s.dead, s.loX, s.hiX); y = mapAxis(y, s.cy, s.dead, s.loY, s.hiY);
}

constexpr uint32_t kMagic = 0x4C43475Au;   // "ZGCL"
struct Calib {   // exactly what is stored in ux0:data/zerog_cal/cal.bin
  uint32_t magic = kMagic; uint16_t version = 1; uint8_t sticksOn = 0, motionOn = 0, pad[3] = {0, 0, 0};
  Stick left, right;
  float gyro[3] = {0.f, 0.f, 0.f};   // rad/s to subtract
  float accel[2] = {0.f, 0.f};       // g to subtract from x and y (level reference)
  uint32_t check = 0;
};
static_assert(sizeof(Stick) == 8, "Stick is stored as 8 bytes");
static_assert(sizeof(Calib) == 52, "Calib is stored as 52 bytes");

inline uint32_t checksum(const Calib& c) { const uint8_t* p = reinterpret_cast<const uint8_t*>(&c); uint32_t h = 2166136261u; for (size_t i = 0; i + 4 < sizeof c; ++i) { h ^= p[i]; h *= 16777619u; } return h; }
inline void seal(Calib& c) { c.magic = kMagic; c.version = 1; c.check = checksum(c); }
inline bool valid(const Calib& c) { return c.magic == kMagic && c.version == 1 && c.check == checksum(c); }
inline bool finite3(const float* v, int n) { for (int i = 0; i < n; ++i) if (!(v[i] > -1000.f && v[i] < 1000.f)) return false; return true; }
// Reads a stored file; returns false (and leaves 'out' as no-op defaults) when it is not usable.
inline bool load(const void* data, size_t n, Calib& out) {
  Calib c; if (n < sizeof c) { out = Calib(); return false; }
  memcpy(&c, data, sizeof c);
  if (!valid(c) || !finite3(c.gyro, 3) || !finite3(c.accel, 2) || fabsf(c.gyro[0]) > 0.5f || fabsf(c.gyro[1]) > 0.5f || fabsf(c.gyro[2]) > 0.5f || fabsf(c.accel[0]) > 0.3f || fabsf(c.accel[1]) > 0.3f) { out = Calib(); return false; }
  out = c; return true;
}

// ---- measuring -----------------------------------------------------------------------------------------------------------------------
// Hands off for kSeconds: mean = rest position, worst deviation = how far it wanders -> deadzone.
struct RestStat {
  static constexpr float kSeconds = 5.f;
  float t = 0.f; int n = 0; double sx = 0, sy = 0; int minx = 255, maxx = 0, miny = 255, maxy = 0; bool running = false;
  void start() { *this = RestStat(); running = true; }
  void feed(int x, int y, float dt) {
    if (!running) return;
    ++n; sx += x; sy += y; minx = x < minx ? x : minx; maxx = x > maxx ? x : maxx; miny = y < miny ? y : miny; maxy = y > maxy ? y : maxy;
    t += dt; if (t >= kSeconds) running = false;
  }
  bool done() const { return !running && n > 20 && t >= kSeconds; }
  int cx() const { return n ? int(sx / n + 0.5) : 128; }
  int cy() const { return n ? int(sy / n + 0.5) : 128; }
  int spread() const { if (!n) return 0; int a = maxx - minx, b = maxy - miny; return a > b ? a : b; }
  int worstDev() const { if (!n) return 0; const int cxx = cx(), cyy = cy(); int w = 0; const int v[4] = {maxx - cxx, cxx - minx, maxy - cyy, cyy - miny}; for (int i = 0; i < 4; ++i) if (v[i] > w) w = v[i]; return w; }
};
// A deadzone of the worst wander plus 2 counts, never below 3 and never above 24.
inline int proposeDead(const RestStat& r) { return clampi(r.worstDev() + 2, 3, 24); }

// Roll the stick around its edge: remember the lowest and highest value on each axis.
struct ExtentStat {
  int loX = 255, hiX = 0, loY = 255, hiY = 0, n = 0;
  void reset() { *this = ExtentStat(); }
  void feed(int x, int y) { ++n; loX = x < loX ? x : loX; hiX = x > hiX ? x : hiX; loY = y < loY ? y : loY; hiY = y > hiY ? y : hiY; }
  // true when both axes were pushed at least 80 counts either side of the rest position
  bool reached(int cx, int cy) const { return n > 10 && loX <= cx - 80 && hiX >= cx + 80 && loY <= cy - 80 && hiY >= cy + 80; }
};
// Builds the Stick from a rest measurement and (if the sweep was complete) the extremes; without a complete sweep the range stays 0..255.
inline Stick makeStick(const RestStat& r, const ExtentStat& e, bool useExtent) {
  Stick s; s.cx = uint8_t(clampi(r.cx(), 0, 255)); s.cy = uint8_t(clampi(r.cy(), 0, 255)); s.dead = uint8_t(proposeDead(r));
  if (useExtent && e.reached(s.cx, s.cy)) { s.loX = uint8_t(clampi(e.loX + 2, 0, 255)); s.hiX = uint8_t(clampi(e.hiX - 2, 0, 255)); s.loY = uint8_t(clampi(e.loY + 2, 0, 255)); s.hiY = uint8_t(clampi(e.hiY - 2, 0, 255)); }
  return s;
}

// Motion: hold the Vita still for kSeconds. Gyro: mean is the bias, and the reading is refused if it moved (std dev too high).
struct MotionStat {
  static constexpr float kSeconds = 5.f;
  float t = 0.f; int n = 0; double g[3] = {0, 0, 0}, gg[3] = {0, 0, 0}, a[3] = {0, 0, 0}; bool running = false;
  void start() { *this = MotionStat(); running = true; }
  void feed(const float gyro[3], const float acc[3], float dt) {
    if (!running) return;
    ++n; for (int i = 0; i < 3; ++i) { g[i] += gyro[i]; gg[i] += double(gyro[i]) * gyro[i]; a[i] += acc[i]; }
    t += dt; if (t >= kSeconds) running = false;
  }
  bool done() const { return !running && n > 20 && t >= kSeconds; }
  float gyroMean(int i) const { return n ? float(g[i] / n) : 0.f; }
  float gyroStd(int i) const { if (n < 2) return 0.f; const double m = g[i] / n, v = gg[i] / n - m * m; return v > 0 ? float(sqrt(v)) : 0.f; }
  float accMean(int i) const { return n ? float(a[i] / n) : 0.f; }
  bool still() const { for (int i = 0; i < 3; ++i) if (gyroStd(i) > 0.02f || fabsf(gyroMean(i)) > 0.2f) return false; return true; }
  // flat means gravity is almost all on z; x and y are then the level error to cancel
  bool flat() const { return fabsf(accMean(2)) > 0.9f && fabsf(accMean(0)) < 0.12f && fabsf(accMean(1)) < 0.12f; }
};

inline void applyMotion(const Calib& c, float* gyro, float* accel) {
  if (!c.motionOn) return;
  if (gyro) for (int i = 0; i < 3; ++i) gyro[i] -= c.gyro[i];
  if (accel) { accel[0] -= c.accel[0]; accel[1] -= c.accel[1]; }
}

// Tilt in degrees from an accelerometer reading in g (pitch about x, roll about y), for the readout page.
inline void tilt(const float a[3], float& pitchDeg, float& rollDeg) {
  const float r2d = 57.29578f;
  pitchDeg = atan2f(a[1], sqrtf(a[0] * a[0] + a[2] * a[2])) * r2d;
  rollDeg = atan2f(-a[0], a[2] >= 0.f ? fmaxf(a[2], 1e-6f) : fminf(a[2], -1e-6f)) * r2d;
}

}}  // namespace zerog::cal
