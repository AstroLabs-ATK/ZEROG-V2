#pragma once
// Minimal test harness. Every check is appended to a results log (CSV with spare columns).
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "zerog/common.h"

struct Row {
  std::string id, area, name, unit, note;
  double measured, expected, tol;
  bool pass;
};
inline std::vector<Row>& rows() {
  static std::vector<Row> r;
  return r;
}
inline void record(const char* id, const char* area, const char* name, double measured, double expected, double tol,
                   const char* unit, bool pass, const char* note = "") {
  rows().push_back({id, area, name, unit, note, measured, expected, tol, pass});
}
// |measured - expected| <= tol
#define NEAR_(id, area, name, measured, expected, tol, unit)                                                   \
  do {                                                                                                         \
    double m__ = (measured), e__ = (expected), t__ = (tol);                                                    \
    record(id, area, name, m__, e__, t__, unit, std::fabs(m__ - e__) <= t__);                                  \
  } while (0)
// measured <= limit
#define MAX_(id, area, name, measured, limit, unit)                                                            \
  do {                                                                                                         \
    double m__ = (measured), l__ = (limit);                                                                    \
    record(id, area, name, m__, l__, 0, unit, m__ <= l__, "max");                                              \
  } while (0)
// measured >= limit
#define MIN_(id, area, name, measured, limit, unit)                                                            \
  do {                                                                                                         \
    double m__ = (measured), l__ = (limit);                                                                    \
    record(id, area, name, m__, l__, 0, unit, m__ >= l__, "min");                                              \
  } while (0)
#define TRUE_(id, area, name, cond)                                                                            \
  do {                                                                                                         \
    bool c__ = (cond);                                                                                         \
    record(id, area, name, c__ ? 1 : 0, 1, 0, "bool", c__);                                                    \
  } while (0)
// informational: recorded, never fails
#define INFO_(id, area, name, measured, unit) record(id, area, name, (measured), 0, 0, unit, true, "info")

inline std::string envString() {
  std::string s = "g++" ;
#ifdef __VERSION__
  s = std::string("cc ") + __VERSION__;
#endif
#ifdef NDEBUG
  s += " NDEBUG";
#else
  s += " debug";
#endif
#if defined(__SANITIZE_ADDRESS__)
  s += " asan";
#endif
  return s;
}

// radix-2 FFT (test utility only)
inline void fft(std::vector<std::complex<double>>& a) {
  const size_t n = a.size();
  for (size_t i = 1, j = 0; i < n; ++i) {
    size_t bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(a[i], a[j]);
  }
  for (size_t len = 2; len <= n; len <<= 1) {
    double ang = -2.0 * zerog::kPiD / double(len);
    std::complex<double> wl(std::cos(ang), std::sin(ang));
    for (size_t i = 0; i < n; i += len) {
      std::complex<double> w(1);
      for (size_t k = 0; k < len / 2; ++k) {
        auto u = a[i + k], v = a[i + k + len / 2] * w;
        a[i + k] = u + v;
        a[i + k + len / 2] = u - v;
        w *= wl;
      }
    }
  }
}
// power spectrum (bins 0..n/2) of a real signal of length n (power of two), rectangular window
inline std::vector<double> powerSpectrum(const std::vector<float>& x, size_t off, size_t n) {
  std::vector<std::complex<double>> a(n);
  for (size_t i = 0; i < n; ++i) a[i] = x[off + i];
  fft(a);
  std::vector<double> p(n / 2 + 1);
  for (size_t k = 0; k <= n / 2; ++k) p[k] = std::norm(a[k]);
  return p;
}

void run_features();
void run_world();
void run_orbit();
void run_input();
void run_dsp();
void run_texture();
void run_texture2();
void run_charrack();
void run_tubeaa();
void run_engine();
void run_fxchain();
void run_portmux();
void run_fxapp();
void run_hud();
void run_hudapp();
void run_space();
void run_universe();
void run_artcache();
void run_wav();
void run_resample();
void run_playq();
void run_analyzer();
void run_xmb();
void run_pluginstatus();
void run_vis();
void run_tinyheap();
void run_perfprofile();
void run_taicfg();
void run_speedstat();
void run_tidy();
void run_fastscroll();
void run_cover();
void run_pluginlist();
void run_devtest();
void run_audiochk();
void run_texgen();
void run_planets();
void run_frameadvice();
void run_bestwindow();
void run_calib();
void run_stream();
void run_layering();
void run_solo();
void run_summer_io();
void run_summer_loud();
void run_summer_third();
void run_summer_circuit();
void run_summer_eq();
void run_summer_voicing();
void run_summer_stage();
void run_summer_chain();
void run_summer_render();
void run_summer_io2();
void run_summer_rt();
void run_usbtee();
void run_taiconfig();
void run_setuplogic();
void run_report();
void run_usbbridge();
