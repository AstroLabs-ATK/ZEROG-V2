// ZERO-G space-flight menu core: a row of bubbles along a horizontal axis, a camera that flies to the selected one, a star field,
// and a projector that turns it all into a depth-sorted draw list. Platform-free so it is tested on the PC; the Vita app only
// supplies input and draws the list.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace zerog {
namespace space {

struct Vec3 { float x = 0, y = 0, z = 0; };

inline uint32_t hash32(uint32_t h) { h ^= h >> 16; h *= 0x7feb352dU; h ^= h >> 15; h *= 0x846ca68bU; h ^= h >> 16; return h; }
inline uint32_t hashStr(const char* s) { uint32_t h = 2166136261u; for (; *s; ++s) { h ^= uint8_t(*s); h *= 16777619u; } return h; }
inline float unit(uint32_t h) { return float(h >> 8) * (1.0f / 16777216.0f); }   // 0..1

struct Input {
  float steer = 0;          // -1..1: fly left/right with the stick (free flight); 0 = let the camera settle on a bubble
  float lift = 0;           // -1..1: pitch the view up/down a little (cosmetic)
  int step = 0;             // -1/+1: select the previous/next bubble (d-pad)
  int jump = 0;             // pages of 5 (shoulder buttons)
  bool launch = false;      // dive into the selected bubble
  float dragDx = 0;         // touch drag in screen widths since the last frame (swipe); 0 when no finger is down
};

struct Bubble { Vec3 pos; float radius = 1; uint32_t seed = 0; float phase = 0; };

struct DrawItem { float sx, sy, sr; float depth; int index; float alpha; bool focused; };
struct Star { float sx, sy, len, bright; };

constexpr float kSpacing = 5.0f, kFocal = 520.f, kCamDistance = 6.5f, kNear = 0.4f;

class Scene {
 public:
  void init(const uint32_t* seeds, int n, uint32_t starSeed = 12345, int stars = 240) {
    bubbles_.clear();
    for (int i = 0; i < n; ++i) {
      Bubble b; b.seed = seeds[i];
      const uint32_t h = hash32(seeds[i] ^ 0x9E3779B9u);
      b.pos = {float(i) * kSpacing, (unit(h) - 0.5f) * 3.4f, (unit(hash32(h)) - 0.5f) * 8.0f};   // spread in depth too: the way on is a winding path, not a wall
      b.radius = 1.05f + 0.35f * unit(hash32(h + 7));
      b.phase = unit(hash32(h + 13)) * 6.2831853f;
      bubbles_.push_back(b);
    }
    stars_.clear();
    for (int i = 0; i < stars; ++i) {
      uint32_t h = hash32(starSeed + uint32_t(i) * 2654435761u);
      Vec3 p{unit(h) * kStarSpan, (unit(hash32(h + 1)) - 0.5f) * 40.f, 14.f + unit(hash32(h + 2)) * 60.f};   // far behind the bubbles' plane
      if (unit(hash32(h + 3)) < 0.5f) p.z = -p.z * 0.25f;   // some close ones in front for parallax
      stars_.push_back(p);
    }
    sel_ = 0; camX_ = 0; vel_ = 0; diving_ = 0; launched_ = false; roll_ = 0; pitch_ = 0; time_ = 0;
    if (n) camX_ = bubbles_[0].pos.x;
  }
  int count() const { return int(bubbles_.size()); }
  int selected() const { return sel_; }
  const Bubble& bubble(int i) const { return bubbles_[size_t(i)]; }
  void select(int i, bool snap = false) { if (bubbles_.empty()) return; sel_ = clampi(i, 0, count() - 1); if (snap) { camX_ = bubbles_[size_t(sel_)].pos.x; vel_ = 0; } }
  // The flight path: the camera's height and depth follow a smooth curve through the bubbles (zero slope at each bubble, so it
  // lines up straight in front of the one it reaches and swoops between them).
  void pathAt(float x, float& y, float& z) const {
    const int n = count(); if (n == 0) { y = z = 0; return; }
    float u = x / kSpacing; if (!(u == u)) u = 0;
    u = u < 0 ? 0 : (u > float(n - 1) ? float(n - 1) : u);
    int i = int(u); if (i >= n - 1) i = n - 2 < 0 ? 0 : n - 2;
    const float f = (n > 1) ? ease(u - float(i)) : 0.f; const Bubble& a = bubbles_[size_t(i)]; const Bubble& b = bubbles_[size_t(n > 1 ? i + 1 : i)];
    y = a.pos.y + (b.pos.y - a.pos.y) * f; z = a.pos.z + (b.pos.z - a.pos.z) * f;
  }
  float cameraX() const { return camX_; }
  float speed() const { return vel_; }
  float roll() const { return roll_; }     // radians, bank into the turn
  float pitch() const { return pitch_; }
  float dive() const { return diving_; }   // 0..1 progress of the launch dive
  bool launched() const { return launched_; }   // true once the dive has finished: the app should start the title now

  void step(float dt, const Input& in) {
    if (!(dt > 0)) return;
    if (dt > 0.1f) dt = 0.1f;
    const int n = count();
    if (n == 0) return;
    if (diving_ > 0 || in.launch) {
      if (in.launch && diving_ == 0) diving_ = 1e-4f;
      diving_ = std::min(1.0f, diving_ + dt / 0.7f);
      if (diving_ >= 1.0f) launched_ = true;
    } else {
      if (in.step) select(sel_ + (in.step > 0 ? 1 : -1));
      if (in.jump) select(sel_ + 5 * (in.jump > 0 ? 1 : -1));
      const float free = in.steer;
      if (in.dragDx != 0.f && in.dragDx == in.dragDx) {    // touch swipe: the world follows the finger (1 screen width = 10 units), release flings and settles
        const float dd = clampf(in.dragDx, -0.5f, 0.5f);
        camX_ -= dd * 10.f;
        camX_ = clampf(camX_, bubbles_.front().pos.x - 2.f, bubbles_.back().pos.x + 2.f);
        vel_ += (-dd * 10.f / dt - vel_) * std::min(1.f, dt * 10.f);
        sel_ = nearest(camX_ + vel_ * 0.2f);
      } else if (std::fabs(free) > 0.08f) {                       // free flight: the stick sets velocity; selection follows the nearest bubble
        const float want = free * 14.f;                    // world units per second
        vel_ += (want - vel_) * std::min(1.f, dt * 5.f);
        camX_ += vel_ * dt;
        camX_ = clampf(camX_, bubbles_.front().pos.x - 2.f, bubbles_.back().pos.x + 2.f);
        sel_ = nearest(camX_);
      } else {                                             // settle: critically damped spring onto the selected bubble
        const float tx = bubbles_[size_t(sel_)].pos.x, w = 7.0f;
        float x = camX_ - tx, v = vel_;
        const float e = std::exp(-w * dt), a = x, b = v + w * x;   // exact solution of x'' = -2wx' - w^2 x
        x = (a + b * dt) * e; v = (v - w * b * dt) * e;
        camX_ = tx + x; vel_ = v;
      }
    }
    const float tr = clampf(-vel_ * 0.045f, -0.5f, 0.5f);   // bank into the direction of travel
    roll_ += (tr - roll_) * std::min(1.f, dt * 6.f);
    pitch_ += (clampf(in.lift, -1.f, 1.f) * 0.25f - pitch_) * std::min(1.f, dt * 6.f);
    time_ += dt;
  }

  // Projects bubbles and stars for a screen of w x h. The list is sorted far to near and holds only what is in front of the camera.
  void project(int w, int h, std::vector<DrawItem>& items, std::vector<Star>& stars) const {
    items.clear(); stars.clear();
    const float cx = w * 0.5f, cy = h * 0.5f, f = kFocal * (float(h) / 544.f);
    const float zoom = 1.0f + 5.0f * ease(diving_);                    // the dive flies into the bubble
    const float fov = 1.0f + clampf(std::fabs(vel_) * 0.012f, 0.f, 0.25f);   // widen at speed: a sense of velocity
    const float cr = std::cos(roll_), sr = std::sin(roll_);
    float pathY, pathZ; pathAt(camX_, pathY, pathZ);
    const float camY = pathY + pitch_ * 6.f, camZ = pathZ - kCamDistance + 5.f * ease(diving_);
    auto proj = [&](Vec3 p, float& sx, float& sy, float& depth) {
      float rx = p.x - camX_, ry = p.y - camY, rz = p.z - camZ;
      depth = rz;
      if (depth < kNear) return false;
      const float k = f * zoom / (depth * fov);
      const float px = rx * k, py = ry * k;
      sx = cx + px * cr - py * sr; sy = cy + px * sr + py * cr;
      return true;
    };
    for (int i = 0; i < count(); ++i) {
      const Bubble& b = bubbles_[size_t(i)];
      Vec3 p = b.pos; p.y += 0.12f * std::sin(time_ * 0.9f + b.phase); p.z += 0.10f * std::sin(time_ * 0.7f + b.phase * 1.7f);   // gentle float
      DrawItem d; if (!proj(p, d.sx, d.sy, d.depth)) continue;
      d.sr = b.radius * f * zoom / (d.depth * fov); d.index = i; d.focused = (i == sel_);
      d.alpha = clampf(1.0f - (d.depth - 8.f) / 30.f, 0.15f, 1.f);
      if (d.sx + d.sr < -50 || d.sx - d.sr > w + 50 || d.sy + d.sr < -50 || d.sy - d.sr > h + 50) continue;
      items.push_back(d);
    }
    std::sort(items.begin(), items.end(), [](const DrawItem& a, const DrawItem& b) { return a.depth > b.depth; });
    const float streak = clampf(std::fabs(vel_) * 2.2f, 0.f, 70.f) * (1.f + 3.f * ease(diving_));
    for (const Vec3& s : stars_) {
      Vec3 q = s;
      const float par = q.z > 0 ? 1.f / (1.f + q.z * 0.08f) : 1.f;     // far stars drift past slowly, near ones quickly
      const float rel = q.x - camX_ * par;
      q.x = camX_ + std::fmod(std::fmod(rel, kStarSpan) + kStarSpan, kStarSpan) - kStarSpan * 0.5f;   // wrap around the camera: endless field
      float sx, sy, depth; if (!proj(q, sx, sy, depth)) continue;
      if (sx < -80 || sx > w + 80 || sy < -80 || sy > h + 80) continue;
      Star st{sx, sy, streak * (f / depth) * 0.03f, clampf(1.2f - depth / 70.f, 0.2f, 1.f)};
      stars.push_back(st);
    }
  }

 private:
  static constexpr float kStarSpan = 140.f;
  static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
  static float clampf(float v, float lo, float hi) { return !(v == v) ? lo : (v < lo ? lo : (v > hi ? hi : v)); }
  static float ease(float t) { return t * t * (3.f - 2.f * t); }
  int nearest(float x) const {
    int best = 0; float bd = 1e30f;
    for (int i = 0; i < count(); ++i) { float d = std::fabs(bubbles_[size_t(i)].pos.x - x); if (d < bd) { bd = d; best = i; } }
    return best;
  }
  std::vector<Bubble> bubbles_;
  std::vector<Vec3> stars_;
  float camX_ = 0, vel_ = 0, diving_ = 0, roll_ = 0, pitch_ = 0, time_ = 0;
  int sel_ = 0;
  bool launched_ = false;
};

}  // namespace space
}  // namespace zerog
