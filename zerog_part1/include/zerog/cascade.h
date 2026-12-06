// ZERO-G texture generator: the parameter layout of one instance (two layers + six texture amounts) and the cascade, where turning one dial moves others.
// Platform-free, tested on the PC. Every link weight is a FIRST GUESS to be tuned by ear.
#pragma once
#include "common.h"

namespace zerog {
namespace gen {

enum LayerParam { kLevel = 0, kPitch, kWave, kTone, kReso, kMotion, kRate, kDrift, kSub, kNoise, kSpread, kLayerParams };
constexpr int kSlots = 6;                                   // texture rack slots: Wobble, Dropout, Noise, Worn, Vinyl, Stutter
constexpr int kParams = 2 * kLayerParams + kSlots;          // 28
constexpr int layerBase(int layer) { return layer * kLayerParams; }
constexpr int slotIndex(int slot) { return 2 * kLayerParams + slot; }

inline const char* layerParamName(int p) {
  static const char* n[kLayerParams] = {"Level", "Pitch", "Wave", "Tone", "Reso", "Motion", "Rate", "Drift", "Sub", "Noise", "Spread"};
  return (p >= 0 && p < kLayerParams) ? n[p] : "?";
}
inline const char* slotName(int s) {
  static const char* n[kSlots] = {"Wobble", "Dropout", "NoiseBed", "Worn", "Vinyl", "Stutter"};
  return (s >= 0 && s < kSlots) ? n[s] : "?";
}
inline const char* paramName(int i) { return i < 2 * kLayerParams ? layerParamName(i % kLayerParams) : slotName(i - 2 * kLayerParams); }

struct ParamSet {
  float v[kParams];
  ParamSet() { for (int i = 0; i < kParams; ++i) v[i] = 0.5f; for (int l = 0; l < 2; ++l) v[layerBase(l) + kLevel] = l == 0 ? 0.7f : 0.5f; for (int s = 0; s < kSlots; ++s) v[slotIndex(s)] = 0.f; }
};

struct Link { int16_t from, to; float weight; };   // moving `from` by d moves `to` by weight * d

// The default links: one pass, at most two hops, each dial moved at most once per turn, so the cascade cannot loop or run away.
inline const Link* defaultLinks(int& n) {
  static const Link L[] = {
    {kTone, kReso, -0.25f},        {kNoise, kTone, 0.30f},        {kWave, kSub, -0.35f},       {kMotion, kRate, 0.30f},
    {kMotion, kDrift, 0.20f},      {kPitch, kTone, 0.25f},        {kSub, kLevel, 0.10f},       {kSpread, kDrift, 0.15f},
    {kLayerParams + kLevel, kLevel, -0.30f},                      {kLevel, kLayerParams + kLevel, -0.30f},
    {kLayerParams + kPitch, kPitch, 0.15f},                       {kPitch, kLayerParams + kPitch, 0.15f},
    {kMotion, slotIndex(0), 0.40f}, {kLayerParams + kMotion, slotIndex(0), 0.40f},                // Motion drives Wobble
    {kNoise, slotIndex(2), 0.40f},  {kLayerParams + kNoise, slotIndex(2), 0.40f},                 // Noise drives NoiseBed
    {kDrift, slotIndex(3), 0.35f},  {kLayerParams + kDrift, slotIndex(3), 0.35f},                 // Drift drives Worn
    {slotIndex(4), kTone, -0.20f},  {slotIndex(4), kLayerParams + kTone, -0.20f},                 // more Vinyl darkens the tone
    {slotIndex(5), kRate, 0.15f},
  };
  n = int(sizeof L / sizeof L[0]); return L;
}

class Cascade {
 public:
  Cascade() { links_ = defaultLinks(n_); }
  void setLinks(const Link* l, int n) { links_ = l; n_ = n; }
  // Sets dial i to value (0..1) and lets the links move the others. Returns how many other dials moved.
  int turn(ParamSet& p, int i, float value) const {
    if (i < 0 || i >= kParams) return 0;
    bool seen[kParams] = {false}; float delta[kParams] = {0};
    const float nv = clamp01(value == value ? value : 0.f); delta[i] = nv - p.v[i]; p.v[i] = nv; seen[i] = true;
    int moved = 0; bool frontier[kParams] = {false}; frontier[i] = true;
    for (int hop = 0; hop < 2; ++hop) {   // hop 0: direct links at full weight; hop 1: links of what just moved, at half weight
      float add[kParams] = {0}; bool hit[kParams] = {false};
      for (int k = 0; k < n_; ++k) {
        const Link& l = links_[k];
        if (l.from < 0 || l.from >= kParams || l.to < 0 || l.to >= kParams) continue;
        if (!frontier[l.from] || seen[l.to]) continue;
        add[l.to] += l.weight * delta[l.from] * (hop ? 0.5f : 1.f); hit[l.to] = true; }
      bool next[kParams] = {false}; float nd[kParams] = {0};
      for (int j = 0; j < kParams; ++j) if (hit[j]) { const float b = p.v[j]; p.v[j] = clamp01(b + add[j]); nd[j] = p.v[j] - b; seen[j] = true; next[j] = true; if (nd[j] != 0.f) ++moved; }
      for (int j = 0; j < kParams; ++j) { frontier[j] = next[j]; delta[j] = nd[j]; }
    }
    return moved;
  }
 private:
  const Link* links_ = nullptr; int n_ = 0;
};

}  // namespace gen
}  // namespace zerog
