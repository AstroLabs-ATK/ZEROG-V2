// Menu model for the XMB-style browser: columns run horizontally, the rows of the selected column run vertically.
// Every position is a critically damped spring (exact solution, stable at any frame time). Each column remembers its own row.
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

namespace zerog {
namespace xmb {

struct Spring {
  float x = 0.f, v = 0.f;
  void step(float dt, float target, float w = 14.0f) {
    if (!(dt > 0.f) || !std::isfinite(dt)) return;
    if (dt > 1.0f) dt = 1.0f;
    if (!std::isfinite(target)) return;
    const float c1 = x - target, c2 = v + w * c1, e = std::exp(-w * dt);
    x = target + (c1 + c2 * dt) * e; v = (c2 - w * (c1 + c2 * dt)) * e;
    if (!std::isfinite(x) || !std::isfinite(v)) { x = target; v = 0.f; }
  }
};

class Menu {
 public:
  void setColumns(const std::vector<int>& counts) {
    counts_ = counts; for (int& c : counts_) if (c < 0) c = 0;
    rows_.assign(counts_.size(), 0); rowSpring_.assign(counts_.size(), Spring()); if (col_ >= int(counts_.size())) col_ = counts_.empty() ? 0 : int(counts_.size()) - 1;
    colSpring_.x = float(col_); colSpring_.v = 0.f;
  }
  // dx, dy are single steps (-1, 0, 1) from button presses. dt drives the springs.
  void step(float dt, int dx, int dy) {
    if (counts_.empty()) return;
    if (dx) col_ = std::max(0, std::min(int(counts_.size()) - 1, col_ + (dx > 0 ? 1 : -1)));
    if (dy && counts_[size_t(col_)] > 0) rows_[size_t(col_)] = std::max(0, std::min(counts_[size_t(col_)] - 1, rows_[size_t(col_)] + (dy > 0 ? 1 : -1)));
    colSpring_.step(dt, float(col_));
    for (size_t c = 0; c < counts_.size(); ++c) rowSpring_[c].step(dt, float(rows_[c]));
  }
  int columns() const { return int(counts_.size()); }
  int col() const { return col_; }
  int row() const { return counts_.empty() || counts_[size_t(col_)] == 0 ? -1 : rows_[size_t(col_)]; }
  int rowOf(int c) const { return c >= 0 && c < int(rows_.size()) ? rows_[size_t(c)] : 0; }
  int count(int c) const { return c >= 0 && c < int(counts_.size()) ? counts_[size_t(c)] : 0; }
  float colPos() const { return colSpring_.x; }
  float rowPos(int c) const { return c >= 0 && c < int(rowSpring_.size()) ? rowSpring_[size_t(c)].x : 0.f; }
  float rowPos() const { return rowPos(col_); }
  void select(int c, int r) { if (counts_.empty()) return; col_ = std::max(0, std::min(int(counts_.size()) - 1, c)); if (counts_[size_t(col_)] > 0) rows_[size_t(col_)] = std::max(0, std::min(counts_[size_t(col_)] - 1, r)); }
 private:
  std::vector<int> counts_, rows_; std::vector<Spring> rowSpring_; Spring colSpring_; int col_ = 0;
};

}  // namespace xmb
}  // namespace zerog
