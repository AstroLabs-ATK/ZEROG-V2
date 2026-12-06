// ZERO-G texture generator: one sound at a time. next() makes a fresh random sound from the vault (or replays the next one if you stepped back),
// back() steps back through what you have heard. The style decides which ranges the random draw may use:
//   kFree    the whole of every dial (ignores what the generator learned),
//   kLearned the ranges learned from what you kept and discarded (default),
//   kNear    a window around a sound you pick, "stick to this style"; the width is yours.
// Platform-free, tested on the PC.
#pragma once
#include <string>
#include <vector>
#include "batch.h"

namespace zerog {
namespace gen {

enum class Style { kFree = 0, kLearned = 1, kNear = 2 };
inline const char* styleName(Style s) { return s == Style::kFree ? "free (anything)" : (s == Style::kLearned ? "learned (what you kept)" : "near this sound"); }

// A range window of +-half around every dial of p (never narrower than the learner's floor, never wider than the whole dial).
inline Ranges nearRanges(const ParamSet& p, float half) {
  Ranges r; const float h = clampf(half, Ranges::kMinHalf, 0.5f);
  for (int i = 0; i < kParams; ++i) { r.c[i] = clamp01(p.v[i]); r.w[i] = h; }
  return r;
}

class Stream {
 public:
  static constexpr size_t kMaxHistory = 200;
  static constexpr float kNearMin = 0.08f, kNearMax = 0.35f, kNearStep = 0.03f;
  void reset() { hist_.clear(); pos_ = -1; step_ = 0; }
  Style style() const { return style_; }
  void setStyle(Style s) { style_ = s; }
  void cycleStyle() { style_ = style_ == Style::kFree ? Style::kLearned : (style_ == Style::kLearned ? Style::kNear : Style::kFree); }
  float nearHalf() const { return nearHalf_; }
  void widen(int dir) { nearHalf_ = clampf(nearHalf_ + kNearStep * float(dir), kNearMin, kNearMax); }
  // The sound that "near" is centred on: set when the style is switched to Near, or by the caller after a keep.
  void setAnchor(const ParamSet& p) { anchor_ = p; haveAnchor_ = true; }
  bool hasAnchor() const { return haveAnchor_; }
  size_t size() const { return hist_.size(); }
  int position() const { return pos_; }
  const Candidate* current() const { return pos_ >= 0 && pos_ < int(hist_.size()) ? &hist_[size_t(pos_)] : nullptr; }
  bool atNewest() const { return pos_ + 1 >= int(hist_.size()); }

  // Forward one sound. When you stepped back, this replays the following one; otherwise it draws a new random sound.
  const Candidate& next(const Vault& v, const Ranges& learned, const Cascade& cas, NameBook& names) {
    if (!atNewest()) { ++pos_; return hist_[size_t(pos_)]; }
    Ranges use;   // default-constructed = the whole dial
    if (style_ == Style::kLearned) use = learned;
    else if (style_ == Style::kNear && haveAnchor_) use = nearRanges(anchor_, nearHalf_);
    Candidate c; c.seed = v.stepSeed(step_++); Rng rng(c.seed); c.p = randomise(use, cas, rng); c.name = names.take(c.seed);
    if (hist_.size() >= kMaxHistory) { hist_.erase(hist_.begin()); --pos_; }
    hist_.push_back(c); pos_ = int(hist_.size()) - 1; return hist_.back();
  }
  const Candidate* back() { if (pos_ <= 0) return nullptr; --pos_; return &hist_[size_t(pos_)]; }
  // Removes what you just threw away from the history so stepping back never returns to it.
  void dropCurrent() { if (pos_ < 0 || pos_ >= int(hist_.size())) return; hist_.erase(hist_.begin() + pos_); if (pos_ >= int(hist_.size())) pos_ = int(hist_.size()) - 1; }
  uint32_t step() const { return step_; }
 private:
  std::vector<Candidate> hist_; int pos_ = -1; uint32_t step_ = 0; Style style_ = Style::kLearned; float nearHalf_ = 0.15f; ParamSet anchor_; bool haveAnchor_ = false;
};

}  // namespace gen
}  // namespace zerog
