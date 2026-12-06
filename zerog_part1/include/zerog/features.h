#pragma once
// Photo -> features. Everything is computed from a 64x64 (and one 128x128) area-average of the input,
// so cost does not depend on camera size. All outputs are 0..1 unless noted.
#include "common.h"

namespace zerog {

struct Image {
  int w = 0, h = 0;
  std::vector<uint8_t> rgb;  // interleaved R,G,B
  Image() = default;
  Image(int w_, int h_) : w(w_), h(h_), rgb(size_t(w_) * size_t(h_) * 3, 0) {}
  uint8_t* px(int x, int y) { return &rgb[(size_t(y) * size_t(w) + size_t(x)) * 3]; }
  const uint8_t* px(int x, int y) const { return &rgb[(size_t(y) * size_t(w) + size_t(x)) * 3]; }
};

struct Features {
  // light
  float lightMean = 0, lightSpread = 0, dynRange = 0, shadowShare = 0, highlightShare = 0;
  // colour
  float hue = 0;          // 0..1 turns (0 = red, 0.33 = green, 0.67 = blue)
  float hueStrength = 0;  // how one-sided the hue distribution is
  float sat = 0, warm = 0.5f, colourCount = 0;
  // texture / structure (computed on percentile-normalised luma so exposure matters less)
  float detail = 0, edgeDensity = 0;
  float orientation = 0;  // direction of dominant LINES: 0 = horizontal, 0.5 = vertical (wraps at 1)
  float orientStrength = 0;
  float repeatPeriod = 0;  // fraction of image width/height (0 = none)
  float repeatStrength = 0;
  // layout / clutter
  float symLR = 0, symUD = 0, comX = 0.5f, comY = 0.5f, entropy = 0, noise = 0;
  uint64_t hash = 0;  // coarse image hash: same photo -> same hash
};

namespace detail {

inline void resampleRGB(const Image& im, int N, std::vector<float>& out) {
  out.assign(size_t(N) * size_t(N) * 3, 0.f);
  for (int y = 0; y < N; ++y) {
    int y0 = int((int64_t(y) * im.h) / N);
    int y1 = int((int64_t(y + 1) * im.h + N - 1) / N);
    if (y0 >= im.h) y0 = im.h - 1;
    if (y1 > im.h) y1 = im.h;
    if (y1 <= y0) y1 = y0 + 1;
    for (int x = 0; x < N; ++x) {
      int x0 = int((int64_t(x) * im.w) / N);
      int x1 = int((int64_t(x + 1) * im.w + N - 1) / N);
      if (x0 >= im.w) x0 = im.w - 1;
      if (x1 > im.w) x1 = im.w;
      if (x1 <= x0) x1 = x0 + 1;
      double s0 = 0, s1 = 0, s2 = 0;
      int cnt = 0;
      for (int yy = y0; yy < y1; ++yy)
        for (int xx = x0; xx < x1; ++xx) {
          const uint8_t* p = im.px(xx, yy);
          s0 += p[0];
          s1 += p[1];
          s2 += p[2];
          ++cnt;
        }
      float inv = 1.f / (255.f * float(cnt));
      size_t o = (size_t(y) * size_t(N) + size_t(x)) * 3;
      out[o + 0] = float(s0) * inv;
      out[o + 1] = float(s1) * inv;
      out[o + 2] = float(s2) * inv;
    }
  }
}

inline float lumaOf(float r, float g, float b) { return 0.2126f * r + 0.7152f * g + 0.0722f * b; }

// strongest repeat along one axis. returns lag (0 if none) and strength.
inline void repeatPeak(const std::vector<float>& a, int N, bool alongX, int& lagOut, float& strengthOut) {
  double energy = 0;
  for (float v : a) energy += double(v) * v;
  lagOut = 0;
  strengthOut = 0;
  if (energy < 1e-9) return;
  const int maxLag = N / 2;  // 32
  std::vector<double> acf(size_t(maxLag) + 2, 0.0);
  for (int lag = 0; lag <= maxLag + 1; ++lag) {
    double s = 0;
    for (int y = 0; y < N; ++y)
      for (int x = 0; x < N; ++x) {
        int xx = alongX ? x + lag : x, yy = alongX ? y : y + lag;
        if (xx >= N || yy >= N) continue;
        s += double(a[size_t(y) * N + x]) * double(a[size_t(yy) * N + xx]);
      }
    acf[size_t(lag)] = s / energy;
  }
  double gmax = 0;
  for (int l = 3; l <= maxLag; ++l)
    if (acf[size_t(l)] > acf[size_t(l - 1)] && acf[size_t(l)] >= acf[size_t(l + 1)]) gmax = std::max(gmax, acf[size_t(l)]);
  if (gmax <= 0) return;
  for (int l = 3; l <= maxLag; ++l)
    if (acf[size_t(l)] > acf[size_t(l - 1)] && acf[size_t(l)] >= acf[size_t(l + 1)] && acf[size_t(l)] >= 0.9 * gmax) {
      lagOut = l;
      strengthOut = float(std::min(1.0, acf[size_t(l)]));
      return;
    }
}

}  // namespace detail

inline Features extractFeatures(const Image& im) {
  Features f;
  if (im.w <= 0 || im.h <= 0) return f;
  constexpr int N = 64;
  const size_t NN = size_t(N) * N;
  std::vector<float> rgb;
  detail::resampleRGB(im, N, rgb);

  std::vector<float> Y(NN);
  for (size_t i = 0; i < NN; ++i) Y[i] = detail::lumaOf(rgb[i * 3], rgb[i * 3 + 1], rgb[i * 3 + 2]);

  // ---- light
  double sum = 0, sum2 = 0;
  int hist[256] = {0};
  int shadow = 0, high = 0;
  for (size_t i = 0; i < NN; ++i) {
    sum += Y[i];
    sum2 += double(Y[i]) * Y[i];
    hist[std::min(255, std::max(0, int(Y[i] * 255.f + 0.5f)))]++;
    if (Y[i] < 0.25f) ++shadow;
    if (Y[i] > 0.75f) ++high;
  }
  const double n = double(NN);
  const double mean = sum / n;
  const double sd = std::sqrt(std::max(0.0, sum2 / n - mean * mean));
  f.lightMean = float(mean);
  f.lightSpread = clamp01(float(sd) * 2.5f);
  f.shadowShare = float(shadow) / float(NN);
  f.highlightShare = float(high) / float(NN);
  float p5 = 0, p95 = 1;
  {
    int cum = 0;
    bool got5 = false;
    for (int b = 0; b < 256; ++b) {
      cum += hist[b];
      if (!got5 && cum >= int(0.05 * n)) {
        p5 = float(b) / 255.f;
        got5 = true;
      }
      if (cum >= int(0.95 * n)) {
        p95 = float(b) / 255.f;
        break;
      }
    }
  }
  const float range = p95 - p5;
  f.dynRange = clamp01(range);
  std::vector<float> Yn(NN);
  for (size_t i = 0; i < NN; ++i) Yn[i] = range > 0.05f ? clamp01((Y[i] - p5) / range) : Y[i];

  // ---- colour
  double wSum = 0, cSum = 0, sSum = 0, satAcc = 0, rbNum = 0, rbDen = 0;
  int satCount = 0, hueBins[12] = {0}, hueTotal = 0;
  for (size_t i = 0; i < NN; ++i) {
    float r = rgb[i * 3], g = rgb[i * 3 + 1], b = rgb[i * 3 + 2];
    float mx = std::max(r, std::max(g, b)), mn = std::min(r, std::min(g, b)), d = mx - mn;
    float s = mx > 1e-6f ? d / mx : 0.f, h = 0.f;
    if (d > 1e-6f) {
      if (mx == r) h = std::fmod((g - b) / d, 6.f);
      else if (mx == g) h = (b - r) / d + 2.f;
      else h = (r - g) / d + 4.f;
      h /= 6.f;
      if (h < 0) h += 1.f;
    }
    rbNum += double(r) - double(b);
    rbDen += double(r) + double(b);
    if (mx > 0.1f) {
      satAcc += s;
      ++satCount;
    }
    if (s > 0.15f && mx > 0.1f) {
      double w = double(s) * mx, ang = 2.0 * kPiD * h;
      cSum += w * std::cos(ang);
      sSum += w * std::sin(ang);
      wSum += w;
      hueBins[std::min(11, int(h * 12.f))]++;
      ++hueTotal;
    }
  }
  if (wSum > 0) {
    double hue = std::atan2(sSum, cSum) / (2.0 * kPiD);
    if (hue < 0) hue += 1.0;
    f.hue = float(hue);
    f.hueStrength = float(std::sqrt(cSum * cSum + sSum * sSum) / wSum);
  }
  f.sat = satCount ? float(satAcc / satCount) : 0.f;
  f.warm = clamp01(0.5f + float(rbDen > 1e-9 ? rbNum / rbDen : 0.0));
  {
    int occupied = 0;
    for (int b = 0; b < 12; ++b)
      if (hueTotal > 0 && double(hueBins[b]) >= 0.04 * hueTotal) ++occupied;
    f.colourCount = float(occupied) / 12.f;
  }

  // ---- texture, edges, orientation (on normalised luma)
  double lapSum = 0, Jxx = 0, Jyy = 0, Jxy = 0;
  int edges = 0, cnt = 0;
  auto at = [&](int x, int y) { return Yn[size_t(y) * N + x]; };
  for (int y = 1; y < N - 1; ++y)
    for (int x = 1; x < N - 1; ++x) {
      float c = at(x, y);
      float lap = 4.f * c - at(x, y - 1) - at(x, y + 1) - at(x - 1, y) - at(x + 1, y);
      float gx = (at(x + 1, y - 1) + 2.f * at(x + 1, y) + at(x + 1, y + 1)) - (at(x - 1, y - 1) + 2.f * at(x - 1, y) + at(x - 1, y + 1));
      float gy = (at(x - 1, y + 1) + 2.f * at(x, y + 1) + at(x + 1, y + 1)) - (at(x - 1, y - 1) + 2.f * at(x, y - 1) + at(x + 1, y - 1));
      lapSum += std::fabs(lap);
      if (std::sqrt(gx * gx + gy * gy) / 4.f > 0.15f) ++edges;
      Jxx += double(gx) * gx;
      Jyy += double(gy) * gy;
      Jxy += double(gx) * gy;
      ++cnt;
    }
  f.detail = clamp01(1.f - std::exp(-2.f * float(lapSum / cnt)));
  f.edgeDensity = float(edges) / float(cnt);
  if (Jxx + Jyy > 1e-6) {
    double tg = 0.5 * std::atan2(2.0 * Jxy, Jxx - Jyy);
    double tl = tg + 0.5 * kPiD;
    while (tl < 0) tl += kPiD;
    while (tl >= kPiD) tl -= kPiD;
    f.orientation = float(tl / kPiD);
    f.orientStrength = clamp01(float(std::sqrt((Jxx - Jyy) * (Jxx - Jyy) + 4.0 * Jxy * Jxy) / (Jxx + Jyy)));
  }

  // ---- repeat spacing (autocorrelation of mean-removed normalised luma)
  {
    double m = 0;
    for (float v : Yn) m += v;
    m /= n;
    std::vector<float> a(NN);
    for (size_t i = 0; i < NN; ++i) a[i] = Yn[i] - float(m);
    int lx = 0, ly = 0;
    float sx = 0, sy = 0;
    detail::repeatPeak(a, N, true, lx, sx);
    detail::repeatPeak(a, N, false, ly, sy);
    if (sx >= sy && lx > 0) {
      f.repeatPeriod = float(lx) / float(N);
      f.repeatStrength = sx;
    } else if (ly > 0) {
      f.repeatPeriod = float(ly) / float(N);
      f.repeatStrength = sy;
    }
  }

  // ---- layout / clutter
  {
    double madLR = 0, madUD = 0, wx = 0, wy = 0, wt = 0;
    for (int y = 0; y < N; ++y)
      for (int x = 0; x < N; ++x) {
        madLR += std::fabs(at(x, y) - at(N - 1 - x, y));
        madUD += std::fabs(at(x, y) - at(x, N - 1 - y));
        double w = Y[size_t(y) * N + x];
        wx += w * (x + 0.5) / N;
        wy += w * (y + 0.5) / N;
        wt += w;
      }
    f.symLR = clamp01(1.f - 2.f * float(madLR / n));
    f.symUD = clamp01(1.f - 2.f * float(madUD / n));
    if (wt > 1e-9) {
      f.comX = float(wx / wt);
      f.comY = float(wy / wt);
    }
    int eh[32] = {0};
    for (float v : Yn) eh[std::min(31, int(v * 32.f))]++;
    double H = 0;
    for (int b = 0; b < 32; ++b)
      if (eh[b]) {
        double p = eh[b] / n;
        H -= p * std::log2(p);
      }
    f.entropy = clamp01(float(H / 5.0));
  }
  {  // sensor-style grain: measured on a NATIVE-resolution centre crop (up to 128x128), never on a
     // downsampled copy, so the result does not depend on camera size. Fine texture also counts as grain.
    const int cw = std::min(im.w, 128), ch = std::min(im.h, 128);
    const int ox = (im.w - cw) / 2, oy = (im.h - ch) / 2;
    std::vector<float> L(size_t(cw) * size_t(ch));
    for (int y = 0; y < ch; ++y)
      for (int x = 0; x < cw; ++x) {
        const uint8_t* p = im.px(ox + x, oy + y);
        L[size_t(y) * size_t(cw) + size_t(x)] = detail::lumaOf(p[0] / 255.f, p[1] / 255.f, p[2] / 255.f);
      }
    double dev = 0;
    int c2 = 0;
    for (int y = 1; y < ch - 1; ++y)
      for (int x = 1; x < cw - 1; ++x) {
        double s = 0;
        for (int dy = -1; dy <= 1; ++dy)
          for (int dx = -1; dx <= 1; ++dx) s += L[size_t(y + dy) * size_t(cw) + size_t(x + dx)];
        dev += std::fabs(L[size_t(y) * size_t(cw) + size_t(x)] - s / 9.0);
        ++c2;
      }
    f.noise = c2 > 0 ? clamp01(1.f - std::exp(-20.f * float(dev / c2))) : 0.f;
  }

  // ---- coarse hash (8x8, 3 bits per channel): identical photo -> identical hash
  {
    std::vector<float> s8;
    detail::resampleRGB(im, 8, s8);
    uint64_t h = 1469598103934665603ull;
    for (float v : s8) {
      uint8_t q = uint8_t(std::min(7, int(v * 8.f)));
      h ^= q;
      h *= 1099511628211ull;
    }
    f.hash = h;
  }
  return f;
}

}  // namespace zerog
