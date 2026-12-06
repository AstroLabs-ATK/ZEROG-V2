#pragma once
// Input logic that does not depend on any device API: aim cone, grab, sound cue, motion clutch, table mode.
#include "common.h"

namespace zerog {

// ---- aim: invisible cone, sticky (hysteresis), no visible reticle needed
class Aimer {
 public:
  float enterDeg = 6.f, stayDeg = 10.f, switchMarginDeg = 2.f;
  int current = -1;
  // returns the aimed planet index or -1
  int update(Vec3 origin, Vec3 aimDir, const std::vector<Vec3>& planets) {
    aimDir = normalized(aimDir);
    int best = -1;
    float bestAng = 1e9f, curAng = 1e9f;
    for (int i = 0; i < int(planets.size()); ++i) {
      Vec3 d = planets[size_t(i)] - origin;
      float l = length(d);
      if (l < 1e-6f) continue;
      float c = clampf(dot(aimDir, d * (1.f / l)), -1.f, 1.f);
      float ang = std::acos(c) * 180.f / kPi;
      if (ang < bestAng) {
        bestAng = ang;
        best = i;
      }
      if (i == current) curAng = ang;
    }
    if (current >= 0 && curAng <= stayDeg) {
      if (best != current && bestAng <= enterDeg && bestAng + switchMarginDeg < curAng) current = best;
    } else {
      current = (best >= 0 && bestAng <= enterDeg) ? best : -1;
    }
    return current;
  }
};

// ---- grab: planet follows the aim ray at a fixed (adjustable) distance
struct Grab {
  bool active = false;
  int index = -1;
  float dist = 1.f;
  void begin(int idx, Vec3 origin, Vec3 planetPos) {
    active = true;
    index = idx;
    dist = std::max(0.1f, length(planetPos - origin));
  }
  void adjust(float delta) { dist = clampf(dist + delta, 0.1f, 20.f); }
  Vec3 target(Vec3 origin, Vec3 aimDir) const { return origin + normalized(aimDir) * dist; }
  void end() {
    active = false;
    index = -1;
  }
};

// ---- aim cue: off / tick / lift, optional learning fade, always silent in table mode
enum class CueLevel { Off, Tick, Lift };

struct CueOut {
  bool tick = false;
  float lift = 0.f;  // 0..1 filter-lift amount to apply to the aimed planet
};

class Cue {
 public:
  CueLevel level = CueLevel::Tick;
  bool learningFade = false;
  float attackMs = 20.f, releaseMs = 100.f;
  void noteGrab(int idx) {
    if (idx < 0) return;
    if (size_t(idx) >= grabs_.size()) grabs_.resize(size_t(idx) + 1, 0);
    ++grabs_[size_t(idx)];
  }
  float gainFor(int idx) const {
    if (!learningFade || idx < 0 || size_t(idx) >= grabs_.size()) return 1.f;
    return 1.f / (1.f + float(grabs_[size_t(idx)]) / 4.f);
  }
  CueOut update(int aimed, bool tableMode, float dt) {
    CueOut o;
    if (tableMode || level == CueLevel::Off) {
      lift_ = 0.f;
      lastAimed_ = aimed;
      return o;
    }
    if (aimed >= 0 && aimed != lastAimed_) o.tick = true;
    lastAimed_ = aimed;
    float target = (level == CueLevel::Lift && aimed >= 0) ? gainFor(aimed) : 0.f;
    float ms = target > lift_ ? attackMs : releaseMs;
    float a = 1.f - std::exp(-dt * 1000.f / ms);
    lift_ += (target - lift_) * a;
    o.lift = lift_;
    return o;
  }

 private:
  std::vector<int> grabs_;
  int lastAimed_ = -1;
  float lift_ = 0.f;
};

// ---- motion clutch (one axis, radians). Relative: engaging never jumps; locked holds the value.
class AxisClutch {
 public:
  float rejectRate = 3.0f;   // rad/s: faster than any musical gesture (rolling over, sitting up)
  float settleTime = 0.4f;   // s of calm before motion is accepted again
  bool engaged = true;
  static float wrap(float d) {
    while (d > kPi) d -= 2.f * kPi;
    while (d < -kPi) d += 2.f * kPi;
    return d;
  }
  // rawAngle: absolute sensor angle in radians. returns the output value (accumulated, relative).
  float update(float rawAngle, float dt) {
    if (!init_) {
      init_ = true;
      ref_ = rawAngle;
      return out_;
    }
    float d = wrap(rawAngle - ref_);
    ref_ = rawAngle;
    if (!engaged) {
      calm_ = 0.f;
      rejecting_ = false;
      return out_;
    }
    float rate = dt > 0 ? std::fabs(d) / dt : 0.f;
    if (rate > rejectRate) {
      rejecting_ = true;
      calm_ = 0.f;
    } else if (rejecting_) {
      calm_ += dt;
      if (calm_ >= settleTime) rejecting_ = false;
    }
    if (!rejecting_) out_ += d;
    return out_;
  }
  float value() const { return out_; }
  bool rejecting() const { return rejecting_; }

 private:
  bool init_ = false, rejecting_ = false;
  float ref_ = 0.f, out_ = 0.f, calm_ = 0.f;
};

// ---- table mode: flat + still for a while -> "I put it down and I'm sampling"
class TableDetector {
 public:
  Vec3 normal{0, 0, 1};     // screen normal in sensor axes (set after measuring on the device)
  float faceUpSign = 1.f;   // accel . normal = +1 g when face up (sign convention is device specific)
  float enterDeg = 12.f, exitDeg = 25.f;
  float stillRate = 0.05f;  // rad/s
  float holdSeconds = 1.5f;
  float exitRate = 0.8f;    // rad/s pick-up
  float dynamicGate = 0.25f;  // ignore accel samples whose magnitude is off 1 g by more than this (taps)
  bool table() const { return table_; }
  bool update(Vec3 accelG, float gyroMag, float dt) {
    float mag = length(accelG);
    if (std::fabs(mag - 1.f) <= dynamicGate && mag > 1e-6f) {
      float c = clampf(dot(accelG * (1.f / mag), normalized(normal)) * faceUpSign, -1.f, 1.f);
      angle_ = std::acos(c) * 180.f / kPi;
    }
    if (!table_) {
      if (angle_ < enterDeg && gyroMag < stillRate) {
        timer_ += dt;
        if (timer_ >= holdSeconds) table_ = true;
      } else {
        timer_ = 0.f;
      }
    } else if (angle_ > exitDeg || gyroMag > exitRate) {
      table_ = false;
      timer_ = 0.f;
    }
    return table_;
  }
  float angleDeg() const { return angle_; }

 private:
  bool table_ = false;
  float timer_ = 0.f, angle_ = 180.f;
};

}  // namespace zerog
