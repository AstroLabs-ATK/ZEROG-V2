// Art level policy for the SPACE launcher: which level of artwork each planet should have right now.
// Platform-free. The app performs the loads/frees; this decides what and keeps the budget.
//   Far   = 64x64 icon, wanted for every app (loaded a few per frame at start)
//   Icon  = icon0.png 128x128, when the planet is at least ~40 px on screen
//   Large = startup.png (then bg0.png), when the planet is at least ~160 px; only for the nearest few
// Levels have hysteresis (separate up/down thresholds plus a hold time) so nothing flickers while you drift.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>
#include "zerog/universe.h"

namespace zerog {
namespace art {

enum Level { None = 0, Far = 1, Icon = 2, Large = 3 };
struct Request { int index = 0; Level level = None; };

constexpr float kIconUp = 40.f, kIconDown = 32.f, kLargeUp = 160.f, kLargeDown = 128.f;
constexpr int kLargeHold = 30, kIconHold = 90;       // frames a level must be unwanted before it is dropped
constexpr size_t kLargeEstimate = 840u * 500u * 4u;  // used for budgeting before the real size is known
constexpr int kMaxFarPerFrame = 8, kMaxIconPerFrame = 3, kMaxResidentIcons = 24;

class Cache {
 public:
  void init(int n, size_t largeBudgetBytes, int maxLarge) {
    st_.assign(size_t(n > 0 ? n : 0), State()); budget_ = largeBudgetBytes; maxLarge_ = maxLarge < 1 ? 1 : maxLarge;
  }
  // items = this frame's visible planets; loads = what to load now; downgrades = what to free (level = the level to keep)
  void update(const universe::DrawPlanet* items, int count, uint64_t frame, std::vector<Request>& loads, std::vector<Request>& downgrades) {
    loads.clear(); downgrades.clear();
    const int n = int(st_.size()); if (n == 0) return;
    std::vector<float> sr(size_t(n), 0.f); std::vector<char> foc(size_t(n), 0);
    for (int k = 0; k < count && items; ++k) { const int i = items[k].index; if (i < 0 || i >= n) continue; sr[size_t(i)] = items[k].sr; foc[size_t(i)] = items[k].focused ? 1 : 0; }
    for (int i = 0; i < n; ++i) {
      State& s = st_[size_t(i)]; const float r = sr[size_t(i)];
      if (!s.wantIcon && r >= kIconUp) s.wantIcon = true; else if (s.wantIcon && r < kIconDown) s.wantIcon = false;
      if (!s.wantLarge && r >= kLargeUp) s.wantLarge = true; else if (s.wantLarge && r < kLargeDown) s.wantLarge = false;
      if (s.wantIcon) s.iconSeen = frame;
      if (s.wantLarge) s.largeSeen = frame;
      if (r > 0) s.lastUsed = frame;
    }
    // which planets may hold Large: focused first, then the biggest on screen
    std::vector<int> cand; for (int i = 0; i < n; ++i) if (st_[size_t(i)].wantLarge) cand.push_back(i);
    std::sort(cand.begin(), cand.end(), [&](int a, int b) { if (foc[size_t(a)] != foc[size_t(b)]) return foc[size_t(a)] > foc[size_t(b)]; return sr[size_t(a)] > sr[size_t(b)]; });
    std::vector<char> allowed(size_t(n), 0); for (size_t k = 0; k < cand.size() && int(k) < maxLarge_; ++k) allowed[size_t(cand[k])] = 1;
    // downgrade Large that is no longer allowed after its hold time (never the focused one)
    for (int i = 0; i < n; ++i) { State& s = st_[size_t(i)]; if (s.level != Large || foc[size_t(i)]) continue;
      const bool hold = frame - s.largeSeen < uint64_t(kLargeHold); if (!allowed[size_t(i)] && !hold) { s.level = Icon; downgrades.push_back({i, Icon}); } }
    // over budget or over count: drop the least recently used non-focused Large
    for (;;) { int cnt = 0; size_t bytes = 0; int victim = -1; uint64_t oldest = ~0ull;
      for (int i = 0; i < n; ++i) { const State& s = st_[size_t(i)]; if (s.level != Large) continue; ++cnt; bytes += s.largeBytes ? s.largeBytes : kLargeEstimate;
        if (!foc[size_t(i)] && s.lastUsed < oldest) { oldest = s.lastUsed; victim = i; } }
      if ((cnt <= maxLarge_ && bytes <= budget_) || victim < 0) break;
      st_[size_t(victim)].level = Icon; downgrades.push_back({victim, Icon}); }
    // too many Icons resident: drop the oldest that are not wanted
    for (;;) { int cnt = 0, victim = -1; uint64_t oldest = ~0ull;
      for (int i = 0; i < n; ++i) { const State& s = st_[size_t(i)]; if (s.level != Icon) continue; ++cnt; if (!s.wantIcon && s.lastUsed < oldest) { oldest = s.lastUsed; victim = i; } }
      if (cnt <= kMaxResidentIcons || victim < 0) break;
      st_[size_t(victim)].level = Far; downgrades.push_back({victim, Far}); }
    for (int i = 0; i < n; ++i) { State& s = st_[size_t(i)]; if (s.level == Icon && !s.wantIcon && frame - s.iconSeen >= uint64_t(kIconHold) && sr[size_t(i)] <= 0) { s.level = Far; downgrades.push_back({i, Far}); } }
    // loads: one Large, a few Icons, a few Far
    for (int i : cand) { State& s = st_[size_t(i)]; if (!allowed[size_t(i)] || s.level >= Large || s.failedLarge) continue;
      if (s.level < Icon && !s.failedIcon) continue;   // need Icon first (it is the fallback while Large loads)
      int cnt = 0; size_t bytes = 0; for (const State& o : st_) if (o.level == Large) { ++cnt; bytes += o.largeBytes ? o.largeBytes : kLargeEstimate; }
      if (cnt >= maxLarge_ || bytes + kLargeEstimate > budget_) continue;
      loads.push_back({i, Large}); break; }
    int icons = 0; for (int i = 0; i < n && icons < kMaxIconPerFrame; ++i) { const State& s = st_[size_t(i)]; if (s.wantIcon && s.level < Icon && !s.failedIcon) { loads.push_back({i, Icon}); ++icons; } }
    int fars = 0; for (int i = 0; i < n && fars < kMaxFarPerFrame; ++i) { const State& s = st_[size_t(i)]; if (s.level < Far && !s.failedFar) { loads.push_back({i, Far}); ++fars; } }
  }
  void onLoaded(int i, Level l, size_t bytes) { if (!ok(i)) return; State& s = st_[size_t(i)]; if (l > s.level) s.level = l; if (l == Large) s.largeBytes = bytes; }
  void onFailed(int i, Level l) { if (!ok(i)) return; State& s = st_[size_t(i)]; if (l == Large) s.failedLarge = true; else if (l == Icon) s.failedIcon = true; else if (l == Far) s.failedFar = true; }
  Level resident(int i) const { return ok(i) ? st_[size_t(i)].level : None; }
  size_t residentBytes() const { size_t b = 0; for (const State& s : st_) { if (s.level == Large) b += s.largeBytes ? s.largeBytes : kLargeEstimate; } return b; }
  int residentLarge() const { int c = 0; for (const State& s : st_) c += s.level == Large; return c; }

 private:
  struct State { Level level = None; bool wantIcon = false, wantLarge = false, failedFar = false, failedIcon = false, failedLarge = false; uint64_t lastUsed = 0, iconSeen = 0, largeSeen = 0; size_t largeBytes = 0; };
  bool ok(int i) const { return i >= 0 && i < int(st_.size()); }
  std::vector<State> st_; size_t budget_ = 0; int maxLarge_ = 4;
};

}  // namespace art
}  // namespace zerog
