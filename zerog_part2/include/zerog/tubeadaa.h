#pragma once
// ZERO-G: first-order antiderivative anti-aliasing (ADAA1) for the Tube table.
//
// The tube output is y(x) = F(d*x)/d where F is the table of vendor/olli_tube.h and d is the drive. One antiderivative
// G(s) = integral of F(s) ds therefore works for every drive: the average of y over the step x0 -> x1 is
//   (G(d*x1) - G(d*x0)) / (d*x1 - d*x0) / d.
// G is built once per colour from the same g(s) table (never on the audio thread). Inside one table cell F is linear, so G is
// exactly quadratic there; beyond +-kRange F is flat and G is linear.
//
// Cost per sample: one G lookup (the previous one is kept) and one divide; when the step is smaller than a table cell the
// average of F over the step is taken at its midpoint instead (no divide). ADAA1 delays the shaped signal by half a sample.
//
// Source of the method: Parker, Zavalishin and Le Bivic, "Reducing the aliasing of nonlinear waveshaping using
// continuous-time convolution" (DAFx 2016). I have not re-read that paper in this session; the implementation here is checked
// only by the tests in tests/test_tubeaa.cpp.
#include <cmath>
#include "vendor/olli_tube.h"

namespace zerog {
namespace chr {

struct AdaaTable {
  static constexpr int N = tube::kSteps;
  double h = 0, invH = 0;
  double lo = 0, hi = 0;   // F(-kRange), F(kRange)
  double F[N + 1];
  double G[N + 1];         // G[0] = 0

  void build(const tube::Table& t) {
    h = 2.0 * tube::kRange / N;
    invH = 1.0 / h;
    lo = t.low;
    hi = t.high;
    for (int i = 0; i <= N; ++i) {
      const double s = -tube::kRange + i * h;
      F[i] = s + double(t.g[i]) * s * s;
    }
    G[0] = 0.0;
    for (int i = 1; i <= N; ++i) G[i] = G[i - 1] + 0.5 * h * (F[i] + F[i - 1]);
  }
  double f(double s) const {
    if (s >= tube::kRange) return hi;
    if (s <= -tube::kRange) return lo;
    const double at = (s + tube::kRange) * invH;
    int i = int(at);
    if (i > N - 1) i = N - 1;
    return F[i] + (at - i) * (F[i + 1] - F[i]);
  }
  double g(double s) const {
    if (s >= tube::kRange) return G[N] + hi * (s - tube::kRange);
    if (s <= -tube::kRange) return lo * (s + tube::kRange);
    const double at = (s + tube::kRange) * invH;
    int i = int(at);
    if (i > N - 1) i = N - 1;
    const double t = (at - i) * h;
    return G[i] + F[i] * t + 0.5 * (F[i + 1] - F[i]) * invH * t * t;
  }
  // Average of F over the step s0 -> s1.
  double avgF(double s0, double s1) const {
    const double ds = s1 - s0;
    if (std::fabs(ds) < h) return f(0.5 * (s0 + s1));
    return (g(s1) - g(s0)) / ds;
  }
};

inline const AdaaTable* adaaTables() {
  static const struct All {
    AdaaTable t[tube::kColors];
    All() {
      const tube::Table* src = tube::tables();
      for (int c = 0; c < tube::kColors; ++c) t[c].build(src[c]);
    }
  } all;
  return all.t;
}

}  // namespace chr
}  // namespace zerog
