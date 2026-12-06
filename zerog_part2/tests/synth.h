#pragma once
// Synthetic test images. They test the maths, NOT how real photos behave.
#include "zerog/features.h"

namespace synth {
using zerog::Image;
using zerog::Rng;

inline Image flat(int w, int h, int r, int g, int b) {
  Image im(w, h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      auto* p = im.px(x, y);
      p[0] = uint8_t(r);
      p[1] = uint8_t(g);
      p[2] = uint8_t(b);
    }
  return im;
}
inline Image gradX(int w, int h) {
  Image im(w, h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      uint8_t v = uint8_t(255.0 * x / (w - 1));
      auto* p = im.px(x, y);
      p[0] = p[1] = p[2] = v;
    }
  return im;
}
// period in pixels, 50 % duty, dark 20 / light 235
inline Image stripes(int w, int h, int period, bool vertical) {
  Image im(w, h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      int c = vertical ? x : y;
      uint8_t v = ((c / (period / 2)) % 2 == 0) ? 20 : 235;
      auto* p = im.px(x, y);
      p[0] = p[1] = p[2] = v;
    }
  return im;
}
inline Image noise(int w, int h, uint64_t seed, float amp = 1.f, float mid = 0.5f) {
  Image im(w, h);
  Rng rng(seed);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      float v = mid + (rng.uniform() - 0.5f) * amp;
      uint8_t q = uint8_t(zerog::clamp01(v) * 255.f + 0.5f);
      auto* p = im.px(x, y);
      p[0] = p[1] = p[2] = q;
    }
  return im;
}
inline Image scaled(const Image& a, float k) {
  Image im = a;
  for (auto& v : im.rgb) v = uint8_t(std::min(255.f, float(v) * k + 0.5f));
  return im;
}
// left half noise, right half its mirror image
inline Image mirrored(int w, int h, uint64_t seed) {
  Image im = noise(w, h, seed);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w / 2; ++x) {
      auto* a = im.px(x, y);
      auto* b = im.px(w - 1 - x, y);
      b[0] = a[0];
      b[1] = a[1];
      b[2] = a[2];
    }
  return im;
}
// random "scene": colour wash + gradient + optional stripes + optional grain
inline Image scene(uint64_t seed, int w = 128, int h = 96) {
  Rng r(seed);
  float baseR = r.uniform(), baseG = r.uniform(), baseB = r.uniform();
  float bright = r.range(0.15f, 0.9f);
  float gx = r.range(-0.4f, 0.4f), gy = r.range(-0.4f, 0.4f);
  float stripeAmp = r.uniform() < 0.5f ? r.range(0.1f, 0.5f) : 0.f;
  int period = 4 + int(r.uniform() * 24);
  bool vert = r.uniform() < 0.5f;
  float grain = r.uniform() < 0.5f ? r.range(0.f, 0.3f) : 0.f;
  Image im(w, h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      float u = float(x) / (w - 1), v = float(y) / (h - 1);
      float l = bright + gx * (u - 0.5f) + gy * (v - 0.5f);
      int c = vert ? x : y;
      if (stripeAmp > 0.f) l += ((c / std::max(1, period / 2)) % 2 == 0 ? -1.f : 1.f) * stripeAmp * 0.5f;
      l += (r.uniform() - 0.5f) * grain;
      auto* p = im.px(x, y);
      p[0] = uint8_t(zerog::clamp01(l * (0.4f + 0.6f * baseR) * 1.5f) * 255.f);
      p[1] = uint8_t(zerog::clamp01(l * (0.4f + 0.6f * baseG) * 1.5f) * 255.f);
      p[2] = uint8_t(zerog::clamp01(l * (0.4f + 0.6f * baseB) * 1.5f) * 255.f);
    }
  return im;
}
}  // namespace synth
