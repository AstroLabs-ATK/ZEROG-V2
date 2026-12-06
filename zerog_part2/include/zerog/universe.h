// ZERO-G SPACE universe: layout of the apps as planets in galaxies, a free-flight camera with a log "size" scale,
// perspective projection to a draw list, and warp flights. Platform-free, header-only, tested on PC.
// The camera always faces +z. x is right, y is up, z is forward. Position and scale are doubles.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include "zerog/spacefly.h"   // hash32, unit, Star

namespace zerog {
namespace universe {

using space::hash32;
using space::Star;

constexpr double kPlanetRadius = 1.0;      // typical radius, each planet varies 0.85..1.15 of it
constexpr double kMinGap = 0.6;            // minimum surface gap between two planets
constexpr double kBaseSpeed = 3.0;         // world units per second at scale 1
constexpr double kMinLogScale = -9.0;      // you can shrink to about 1.2e-4
constexpr double kMaxLogScale = 4.1;       // and grow to about 60
constexpr double kBank = 0.15;             // maximum roll, radians
constexpr double kNear = 0.05;             // near plane, in units of your scale
constexpr double kFarFade = 400.0;         // fog starts at this many scales away, gone at three times that
constexpr double kReachPx = 60.0;          // a focused planet this big on screen can be launched

struct V3d { double x = 0, y = 0, z = 0; };

inline char letterOf(char c) {
  const unsigned char u = static_cast<unsigned char>(c);
  if (u >= 'A' && u <= 'Z') return char(u);
  if (u >= 'a' && u <= 'z') return char(u - 'a' + 'A');
  return '#';
}

struct AppKey { uint32_t seed = 0; char letter = '#'; bool recent = false; };
struct Planet { V3d pos; double radius = 1; uint32_t seed = 0; int galaxy = 0; char letter = '#'; };
struct Galaxy { V3d center; double radius = 0; char label = '*'; };
struct WarpTarget { char label = '*'; int planet = 0; };   // '*' means Recent

class Universe {
 public:
  void build(const AppKey* keys, int n) {
    planets_.clear(); galaxies_.clear(); targets_.clear();
    if (!keys || n < 0) n = 0;
    planets_.resize(size_t(n));
    // group 0 = Recent, 1..26 = A..Z, 27 = '#'
    std::vector<std::vector<int>> groups(28);
    for (int i = 0; i < n; ++i) {
      const char L = letterOf(keys[i].letter);
      const int g = keys[i].recent ? 0 : (L == '#' ? 27 : 1 + (L - 'A'));
      groups[size_t(g)].push_back(i);
      Planet& p = planets_[size_t(i)];
      p.seed = keys[i].seed; p.letter = L; p.radius = kPlanetRadius * (0.85 + 0.3 * u(hash32(keys[i].seed ^ 0xA5A5A5A5u)));
    }
    // 1. each group is laid out around its own centre
    std::vector<int> galaxyOfGroup(28, -1);
    std::vector<std::vector<int>> members;
    for (int g = 0; g < 28; ++g) {
      if (groups[size_t(g)].empty() && g != 0) continue;
      galaxyOfGroup[size_t(g)] = int(galaxies_.size());
      Galaxy G; G.label = g == 0 ? '*' : (g == 27 ? '#' : char('A' + g - 1));
      G.radius = layoutGroup(groups[size_t(g)]);
      galaxies_.push_back(G); members.push_back(groups[size_t(g)]);
    }
    // 2. galaxies are placed on a golden-angle spiral, pushed outward until clear of every earlier galaxy
    for (size_t k = 1; k < galaxies_.size(); ++k) {
      const double theta = double(k) * 2.399963229728653;
      double R = galaxies_[0].radius + galaxies_[k].radius + 8.0; V3d c;
      for (int guard = 0; guard < 100000; ++guard, R += 3.0) {
        const double zj = (u(hash32(uint32_t(k) * 7919u + 11u)) - 0.5) * R * 0.8;
        c = {R * std::cos(theta), R * std::sin(theta) * 0.6, zj};
        bool clear = true;
        for (size_t j = 0; j < k && clear; ++j) clear = dist(c, galaxies_[j].center) >= galaxies_[k].radius + galaxies_[j].radius + 8.0;
        if (clear) break;
      }
      galaxies_[k].center = c;
    }
    for (size_t k = 0; k < galaxies_.size(); ++k)
      for (int i : members[k]) { Planet& p = planets_[size_t(i)]; p.pos = {p.pos.x + galaxies_[k].center.x, p.pos.y + galaxies_[k].center.y, p.pos.z + galaxies_[k].center.z}; p.galaxy = int(k); }
    // warp targets: Recent, then each letter group present
    if (!groups[0].empty()) targets_.push_back({'*', groups[0].front()});
    for (int g = 1; g < 28; ++g) if (!groups[size_t(g)].empty()) targets_.push_back({g == 27 ? '#' : char('A' + g - 1), groups[size_t(g)].front()});
    const double r0 = galaxies_.empty() ? 0.0 : galaxies_[0].radius;
    home_ = {0, 0, -(std::max(r0, 3.0) * 1.8 + 4.0)};
  }
  const std::vector<Planet>& planets() const { return planets_; }
  const std::vector<Galaxy>& galaxies() const { return galaxies_; }
  const std::vector<WarpTarget>& warpTargets() const { return targets_; }
  V3d home() const { return home_; }

  static double dist(const V3d& a, const V3d& b) { const double dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z; return std::sqrt(dx * dx + dy * dy + dz * dz); }
  static double u(uint32_t h) { return double(h >> 8) * (1.0 / 16777216.0); }

 private:
  // Places the group's planets inside a sphere around the origin without overlap; returns the radius enclosing them.
  double layoutGroup(const std::vector<int>& idx) {
    const int c = int(idx.size());
    double G = 2.2 * std::cbrt(double(std::max(c, 1))) + 1.8; double enclose = 0;
    for (int a = 0; a < c; ++a) {
      Planet& p = planets_[size_t(idx[size_t(a)])];
      for (uint32_t attempt = 0;; ++attempt) {
        if (attempt > 0 && attempt % 40 == 0) G *= 1.08;
        const uint32_t h = hash32(p.seed ^ (attempt * 0x9E3779B1u));
        const double zc = 2.0 * u(hash32(h + 1)) - 1.0, phi = 2.0 * 3.141592653589793 * u(hash32(h + 2)), rr = std::sqrt(std::max(0.0, 1.0 - zc * zc));
        const double r = G * std::cbrt(u(hash32(h + 3)));
        const V3d cand = {r * rr * std::cos(phi), r * rr * std::sin(phi), r * zc};
        bool ok = true;
        for (int b = 0; b < a && ok; ++b) { const Planet& q = planets_[size_t(idx[size_t(b)])]; ok = dist(cand, q.pos) >= p.radius + q.radius + kMinGap; }
        if (ok) { p.pos = cand; break; }
      }
      enclose = std::max(enclose, std::sqrt(p.pos.x * p.pos.x + p.pos.y * p.pos.y + p.pos.z * p.pos.z) + p.radius);
    }
    return enclose;
  }
  std::vector<Planet> planets_; std::vector<Galaxy> galaxies_; std::vector<WarpTarget> targets_; V3d home_;
};

struct FlightInput {
  float sx = 0, sy = 0, z = 0;       // sticks and the z buttons: -1..1 (y up, z forward)
  float shrink = 0;                  // >0 shrinks you, <0 grows you (held)
  float pinch = 0;                   // log-scale delta from a pinch gesture (>0 grows)
  float dragX = 0, dragY = 0;        // touch drag, fraction of the screen (y positive = finger moved down)
  bool warp = false; int warpTarget = -1;   // start a warp to this planet (edge-triggered by the caller)
  bool home = false;                 // fly home (edge-triggered by the caller)
};

struct DrawPlanet { float sx = 0, sy = 0, sr = 0, depth = 0, alpha = 1; int index = 0; bool focused = false, reachable = false; };
struct Hud { int focus = -1; double distance = 0; double scaleLog10 = 0; };

class Flight {
 public:
  void init(const Universe* uni) { uni_ = uni; setPos(uni ? uni->home() : V3d{}); roll_ = 0; Loff_ = 0; }
  void setPos(const V3d& p) { pos_ = p; vel_ = {}; warp_.on = false; Loff_ = 0; L_ = autoL(p); }

  V3d pos() const { return pos_; }
  double logScale() const { return L_; }
  double scale() const { return std::exp(L_); }
  float roll() const { return float(roll_); }
  double speed() const { return std::sqrt(vel_.x * vel_.x + vel_.y * vel_.y + vel_.z * vel_.z); }
  bool warping() const { return warp_.on; }
  double nearestSurface() const { return surfaceAt(pos_); }
  Hud hud() const { return hud_; }

  void warpTo(int planet) {
    if (!uni_ || planet < 0 || planet >= int(uni_->planets().size())) return;
    const Planet& pl = uni_->planets()[size_t(planet)];
    V3d end = {pl.pos.x, pl.pos.y, pl.pos.z - 3.0 * pl.radius};
    const double mult[] = {3.0, 4.5, 7.0, 10.0};
    for (double m : mult) {
      const V3d c = {pl.pos.x, pl.pos.y, pl.pos.z - m * pl.radius}; bool clear = true;
      for (size_t i = 0; i < uni_->planets().size() && clear; ++i) { if (int(i) == planet) continue; const Planet& q = uni_->planets()[i]; clear = Universe::dist(c, q.pos) - q.radius >= 0.3; }
      if (clear) { end = c; break; }
    }
    startWarp(end);
  }
  void goHome() { if (uni_) startWarp(uni_->home()); }

  void step(double dt, const FlightInput& raw) {
    dt = (dt > 0 && std::isfinite(dt)) ? std::min(dt, 0.1) : 0.0;
    FlightInput in = raw;
    in.sx = cl(in.sx, 1); in.sy = cl(in.sy, 1); in.z = cl(in.z, 1); in.shrink = cl(in.shrink, 1); in.pinch = cl(in.pinch, 0.5); in.dragX = cl(in.dragX, 1); in.dragY = cl(in.dragY, 1);
    if (in.home) goHome(); else if (in.warp) warpTo(in.warpTarget);
    const bool moving = std::fabs(in.sx) > 0.05 || std::fabs(in.sy) > 0.05 || std::fabs(in.z) > 0.05 || std::fabs(in.shrink) > 0.05 || std::fabs(in.pinch) > 0 || in.dragX != 0 || in.dragY != 0;
    const double rollTarget = kBank * in.sx;
    if (warp_.on && !(moving && !in.home && !in.warp)) {   // warp in progress
      warp_.t += dt; const double uu = std::min(1.0, warp_.t / warp_.dur), s = uu * uu * (3 - 2 * uu);
      pos_ = {warp_.a.x + (warp_.b.x - warp_.a.x) * s, warp_.a.y + (warp_.b.y - warp_.a.y) * s, warp_.a.z + (warp_.b.z - warp_.a.z) * s};
      L_ = clampL(warp_.L0 + (warp_.L1 - warp_.L0) * s + warp_.bump * std::sin(3.141592653589793 * s));
      vel_ = {}; collide();
      roll_ += (0 - roll_) * (1 - std::exp(-dt * 5));
      if (uu >= 1.0) { warp_.on = false; pos_ = warp_.b; collide(); Loff_ = 0; L_ = clampL(warp_.L1); }
      return;
    }
    if (warp_.on) { warp_.on = false; vel_ = {}; }
    const double sc = std::exp(L_);
    V3d want = {double(in.sx), double(in.sy), double(in.z)};
    const double m = std::sqrt(want.x * want.x + want.y * want.y + want.z * want.z);
    if (m > 1.0) { want.x /= m; want.y /= m; want.z /= m; }
    const double k = 1 - std::exp(-dt * 6.0), v = sc * kBaseSpeed;
    vel_.x += (want.x * v - vel_.x) * k; vel_.y += (want.y * v - vel_.y) * k; vel_.z += (want.z * v - vel_.z) * k;
    pos_.x += vel_.x * dt + -double(in.dragX) * sc * 12.0; pos_.y += vel_.y * dt + double(in.dragY) * sc * 12.0; pos_.z += vel_.z * dt;
    collide();
    if (in.shrink != 0) Loff_ -= double(in.shrink) * dt * 1.5; else Loff_ *= std::exp(-dt * 2.0);
    Loff_ = std::max(-5.0, std::min(5.0, Loff_ + double(in.pinch)));
    L_ = clampL(L_ + (clampL(autoL(pos_) + Loff_) - L_) * (1 - std::exp(-dt * 2.5)));
    roll_ += (rollTarget - roll_) * (1 - std::exp(-dt * 5));
  }

  void project(float w, float h, std::vector<DrawPlanet>& out, std::vector<Star>& stars) {
    out.clear(); stars.clear(); hud_ = Hud{};
    const double cx = w * 0.5, cy = h * 0.5, f = 0.9 * h, sc = std::exp(L_), cr = std::cos(roll_), sr = std::sin(roll_);
    hud_.scaleLog10 = L_ / 2.302585092994046;
    if (uni_) {
      const auto& pls = uni_->planets();
      for (size_t i = 0; i < pls.size(); ++i) {
        const Planet& p = pls[i]; const double rx = p.pos.x - pos_.x, ry = p.pos.y - pos_.y, dz = p.pos.z - pos_.z;
        if (!(dz > kNear * sc)) continue;
        const double x0 = f * rx / dz, y0 = -f * ry / dz, rad = f * p.radius / dz;
        const double sx = cx + x0 * cr - y0 * sr, sy = cy + x0 * sr + y0 * cr;
        if (!std::isfinite(sx) || !std::isfinite(sy) || !std::isfinite(rad) || rad < 0.4) continue;
        if (sx + rad < 0 || sx - rad > w || sy + rad < 0 || sy - rad > h) continue;
        const double rel = dz / sc, a = rel <= kFarFade ? 1.0 : std::max(0.0, 1.0 - (rel - kFarFade) / (2 * kFarFade));
        if (a <= 0) continue;
        DrawPlanet d; d.sx = float(sx); d.sy = float(sy); d.sr = float(rad); d.depth = float(dz); d.alpha = float(a); d.index = int(i); out.push_back(d);
      }
      std::sort(out.begin(), out.end(), [](const DrawPlanet& a, const DrawPlanet& b) { return a.depth > b.depth; });
      int inside = -1, near = -1; double bestRatio = 1.2;
      for (size_t k = 0; k < out.size(); ++k) {
        const DrawPlanet& d = out[k]; const double ratio = std::hypot(double(d.sx) - cx, double(d.sy) - cy) / std::max(1e-6, double(d.sr));
        if (ratio <= 1.0) inside = int(k);                    // out is far to near, so the last one inside is the nearest
        else if (ratio < bestRatio) { bestRatio = ratio; near = int(k); }
      }
      const int fk = inside >= 0 ? inside : near;
      if (fk >= 0) { DrawPlanet& d = out[size_t(fk)]; d.focused = true; d.reachable = d.sr >= kReachPx; hud_.focus = d.index; hud_.distance = Universe::dist(pos_, pls[size_t(d.index)].pos) - pls[size_t(d.index)].radius; }
    }
    // stars: expand outward as you fly forward
    const double relv = std::max(-1.0, std::min(1.0, vel_.z / (sc * kBaseSpeed)));
    for (uint32_t i = 0; i < 200; ++i) {
      const uint32_t hh = hash32(i * 2654435761u + 17u); const double ang = 2.0 * 3.141592653589793 * Universe::u(hh), layer = 0.25 + 0.75 * Universe::u(hash32(hh + 1)), r0 = Universe::u(hash32(hh + 2));
      double rr = r0 + pos_.z * 0.002 * layer; rr -= std::floor(rr);
      const double rad = rr * rr * 0.7 * w, x0 = std::cos(ang) * rad, y0 = std::sin(ang) * rad;
      const double sx = cx + x0 * cr - y0 * sr, sy = cy + x0 * sr + y0 * cr;
      if (sx < 0 || sx >= w || sy < 0 || sy >= h || !std::isfinite(sx) || !std::isfinite(sy)) continue;
      Star s; s.sx = float(sx); s.sy = float(sy); s.len = float(std::max(0.0, relv) * 14.0 * rr * layer); s.bright = float((0.3 + 0.7 * layer) * std::min(1.0, rr * 3.0)); stars.push_back(s);
    }
  }

 private:
  struct Warp { bool on = false; V3d a, b; double L0 = 0, L1 = 0, bump = 0, t = 0, dur = 1; };
  static double cl(double v, double lim) { return std::isfinite(v) ? std::max(-lim, std::min(lim, v)) : 0.0; }
  static double clampL(double v) { return std::isfinite(v) ? std::max(kMinLogScale, std::min(kMaxLogScale, v)) : 0.0; }
  double surfaceAt(const V3d& p) const {
    double m = 1e300; if (!uni_) return m;
    for (const Planet& q : uni_->planets()) m = std::min(m, Universe::dist(p, q.pos) - q.radius);
    return m;
  }
  double autoL(const V3d& p) const { const double d = surfaceAt(p); return d > 1e200 ? 0.0 : clampL(std::log(std::max(0.35 * d, 1e-12))); }
  void collide() {
    if (!uni_) return;
    for (const Planet& q : uni_->planets()) {
      double dx = pos_.x - q.pos.x, dy = pos_.y - q.pos.y, dz = pos_.z - q.pos.z; const double d = std::sqrt(dx * dx + dy * dy + dz * dz), minD = q.radius * 1.02;
      if (d >= minD) continue;
      if (d < 1e-9) { dx = 0; dy = 0; dz = -1; } else { dx /= d; dy /= d; dz /= d; }
      pos_ = {q.pos.x + dx * minD, q.pos.y + dy * minD, q.pos.z + dz * minD};
      const double vn = vel_.x * dx + vel_.y * dy + vel_.z * dz; if (vn < 0) { vel_.x -= vn * dx; vel_.y -= vn * dy; vel_.z -= vn * dz; }
    }
  }
  void startWarp(const V3d& end) {
    const double d = Universe::dist(pos_, end);
    warp_.on = true; warp_.a = pos_; warp_.b = end; warp_.L0 = L_; warp_.L1 = autoL(end); warp_.t = 0;
    warp_.dur = std::min(6.0, 1.2 + 0.9 * std::log(1.0 + d)); warp_.bump = std::min(3.0, 0.5 * std::log(1.0 + d)); vel_ = {};
  }
  const Universe* uni_ = nullptr; V3d pos_, vel_; double L_ = 0, Loff_ = 0, roll_ = 0; Warp warp_; Hud hud_;
};

}  // namespace universe
}  // namespace zerog
