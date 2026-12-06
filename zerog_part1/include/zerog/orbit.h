#pragma once
// Kepler orbit, hover (time dilation at aphelion), micro-timing, tumbler lock, gears, escapement.
#include "common.h"

namespace zerog {

struct Orbit {
  float a = 1.f;        // semi-major axis
  float e = 0.3f;       // eccentricity 0..<1
  float period = 4.f;   // seconds for one full orbit
  float M0 = 0.f;       // mean anomaly at t = 0

  static double solveKepler(double M, double e) {
    M = std::fmod(M, 2.0 * kPiD);
    if (M < 0) M += 2.0 * kPiD;
    double E = M + e * std::sin(M);
    for (int i = 0; i < 12; ++i) {
      double d = (E - e * std::sin(E) - M) / (1.0 - e * std::cos(E));
      E -= d;
      if (std::fabs(d) < 1e-13) break;
    }
    return E;
  }
  struct State {
    double r = 0, nu = 0;  // radius, true anomaly [0, 2pi)
    double x = 0, y = 0;   // position in the orbital plane
  };
  State at(double t) const {
    double M = double(M0) + 2.0 * kPiD * t / double(period);
    double E = solveKepler(M, e);
    State s;
    s.nu = 2.0 * std::atan2(std::sqrt(1.0 + e) * std::sin(E / 2.0), std::sqrt(1.0 - e) * std::cos(E / 2.0));
    if (s.nu < 0) s.nu += 2.0 * kPiD;
    s.r = double(a) * (1.0 - e * std::cos(E));
    s.x = s.r * std::cos(s.nu);
    s.y = s.r * std::sin(s.nu);
    return s;
  }
};

// Hover: speed ramps down, holds at zero, ramps back up. Lost time is exactly rampDown/2 + hold + rampUp/2.
struct Hover {
  double hold = 0.5, rampDown = 0.2, rampUp = 0.3;  // seconds
  enum Phase { Idle, Down, Hold, Up };
  Phase phase = Idle;
  double t = 0;
  bool active() const { return phase != Idle; }
  void trigger() {
    phase = Down;
    t = 0;
  }
  double totalDuration() const { return rampDown + hold + rampUp; }
  // returns effective (orbit) time advance for dt wall seconds
  double advance(double dt) {
    double eff = 0, rem = dt;
    while (rem > 1e-15) {
      if (phase == Idle) {
        eff += rem;
        break;
      }
      double len = phase == Down ? rampDown : (phase == Hold ? hold : rampUp);
      double left = len - t;
      double s = std::min(rem, left);
      double f0, f1;
      if (phase == Down) {
        f0 = 1.0 - (len > 0 ? t / len : 1.0);
        f1 = 1.0 - (len > 0 ? (t + s) / len : 1.0);
      } else if (phase == Hold) {
        f0 = f1 = 0.0;
      } else {
        f0 = len > 0 ? t / len : 1.0;
        f1 = len > 0 ? (t + s) / len : 1.0;
      }
      eff += s * 0.5 * (f0 + f1);  // exact for linear ramps
      t += s;
      rem -= s;
      if (t >= len - 1e-15) {
        t = 0;
        phase = phase == Down ? Hold : (phase == Hold ? Up : Idle);
        if (phase == Idle) {
          eff += rem;
          rem = 0;
        }
      }
    }
    return eff;
  }
};

// An orbit that hovers every time it passes aphelion.
class HoveringOrbit {
 public:
  Orbit orbit;
  Hover hover;
  bool armed = true;
  double tEff = 0, lost = 0;
  int hoverEvents = 0;
  Orbit::State step(double dt) {
    double eff = hover.advance(dt);
    lost += dt - eff;
    tEff += eff;
    Orbit::State s = orbit.at(tEff);
    if (armed && !hover.active() && havePrev_ && prevNu_ < kPiD && s.nu >= kPiD && (s.nu - prevNu_) < kPiD) {
      hover.trigger();
      ++hoverEvents;
    }
    prevNu_ = s.nu;
    havePrev_ = true;
    return s;
  }

 private:
  double prevNu_ = 0;
  bool havePrev_ = false;
};

// Dilla-style placement: far from the centre = late, near = early. Returns milliseconds.
inline float microOffsetMs(const Orbit& o, double r, float amountMs) {
  if (o.e < 1e-3f) return 0.f;
  double x = (r - double(o.a)) / (double(o.a) * double(o.e));
  x = std::max(-1.0, std::min(1.0, x));
  return amountMs * float(x);
}

// ---- gears: output angle = -input * teethA / teethB
inline float gearOut(float inAngle, int teethA, int teethB) { return -inAngle * float(teethA) / float(teethB); }

// ---- escapement: ticks forward only (ratchet). returns newly crossed ticks.
class Escapement {
 public:
  explicit Escapement(float tickDeg = 15.f) : tick_(tickDeg) {}
  int update(float angleDeg) {
    int idx = int(std::floor(angleDeg / tick_));
    if (!init_) {
      init_ = true;
      maxIdx_ = idx;
      return 0;
    }
    if (idx > maxIdx_) {
      int n = idx - maxIdx_;
      maxIdx_ = idx;
      return n;
    }
    return 0;
  }
  int count() const { return maxIdx_ + 1; }

 private:
  float tick_;
  bool init_ = false;
  int maxIdx_ = 0;
};

// ---- tumbler / vault lock. Spin right, reverse at target 1, spin left, reverse at target 2, ...
// A step is confirmed at the moment the dial reverses inside the target window.
class Tumbler {
 public:
  enum Event { None, Confirm, Unlock, Reset };
  struct Step {
    float targetDeg, windowDeg;
  };
  explicit Tumbler(std::vector<Step> combo, float hysteresisDeg = 1.5f) : combo_(std::move(combo)), hyst_(hysteresisDeg) {}
  static float wrapDiff(float a, float b) {  // shortest signed a-b in degrees
    float d = std::fmod(a - b, 360.f);
    if (d > 180.f) d -= 360.f;
    if (d < -180.f) d += 360.f;
    return d;
  }
  Event update(float angleDeg) {
    if (!init_) {
      init_ = true;
      ref_ = angleDeg;
      return None;
    }
    float d = wrapDiff(angleDeg, ref_);
    if (std::fabs(d) < hyst_) return None;
    int dirNew = d > 0 ? +1 : -1;
    Event ev = None;
    if (dir_ != 0 && dirNew != dir_) {
      // reversal: the extremum is where the previous direction ended
      int expected = (idx_ % 2 == 0) ? +1 : -1;
      const Step& st = combo_[size_t(idx_)];
      bool inWindow = std::fabs(wrapDiff(ref_, st.targetDeg)) <= st.windowDeg;
      if (dir_ == expected && inWindow) {
        ++idx_;
        if (idx_ == int(combo_.size())) {
          ev = Unlock;
          idx_ = 0;
        } else {
          ev = Confirm;
        }
      } else if (idx_ > 0) {
        idx_ = 0;
        ev = Reset;
      }
    }
    dir_ = dirNew;
    ref_ = angleDeg;
    return ev;
  }
  int progress() const { return idx_; }

 private:
  std::vector<Step> combo_;
  float hyst_;
  bool init_ = false;
  float ref_ = 0.f;
  int dir_ = 0, idx_ = 0;
};

}  // namespace zerog
