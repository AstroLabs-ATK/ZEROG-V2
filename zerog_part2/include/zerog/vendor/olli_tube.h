// tube.h - the OlliEQ tube stage.
//
// SPDX-License-Identifier: MIT
//
// Each Color is one triode in a simple resistor-loaded amplifier stage. The tube
// is Norman Koren's triode equation with published SPICE parameters:
//   6DJ8, 12AX7, 12AU7: normankoren.com/Audio/Tubemodspice_article.html
//   300B, 6SN7:         paengdesign.wordpress.com (SPICE model package, 77 triodes)
// Supply voltage, load, bias and the soft grid-current limit are our own choices,
// picked so the five colors have clearly different harmonics. These are fitted
// models, not measurements of audio through real hardware, and there is no
// transformer, supply sag or frequency response in here.
//
// The curves are calculated once when the plugin loads. While audio runs the
// stage only reads a table (at 4x sample rate) and adds what the tube adds:
//   out = x + ( F(d*x)/d - x ),   F = tube curve with gain 1 at small signals
// d = drive. F is scaled so that a sine with d*peak = 1 has 5 % THD.
#pragma once
#include <algorithm>
#include <cmath>

namespace tube {

constexpr int kColors = 5;
constexpr double kMaxDrive = 4.0;      // Intensity 100 %: 5 % THD for a -12 dBFS sine
constexpr double kRange = 8.0;         // table covers d*x in [-8, 8]; flat beyond
constexpr int kSteps = 2048;

struct Stage {
    double mu, ex, kg1, kp, kvb;       // Koren parameters
    double bPlus, load, bias, swing;   // operating point; swing = grid volts for d*x = 1
};

// Order must match the Color parameter and never change.
constexpr Stage kStage[kColors] = {
    {28.0, 1.3, 330.0, 320.0, 300.0,   180.0, 10.0e3,  -2.8,  3.21705},   // Nova      6DJ8  3rd-harmonic forward
    {3.95, 1.4, 1550.0, 65.0, 300.0,   400.0,  5.0e3, -70.0, 29.13762},   // Saturn    300B  2nd with some 3rd
    {21.0, 1.36, 1460.0, 150.0, 400.0, 300.0, 47.0e3,  -8.0,  4.58774},   // Ollie     6SN7  2nd, a trace of 3rd
    {100.0, 1.4, 1060.0, 600.0, 300.0, 250.0, 100.0e3, -1.12, 1.14695},   // Jellybean 12AX7 2nd and 3rd together
    {21.5, 1.3, 1180.0, 84.0, 300.0,   250.0, 47.0e3,  -8.0,  3.19820},   // Honeybun  12AU7 almost pure 2nd
};

// Plate voltage for a grid voltage: where the tube current meets the load line.
inline double plateVolts(const Stage& s, double grid)
{
    // Grid current limits how far the grid can be driven positive.
    if (grid > -0.7) grid = -0.7 + 0.7 * std::tanh((grid + 0.7) / 0.7);
    double lo = 0.0, hi = s.bPlus;
    for (int i = 0; i < 40; ++i) {
        const double v = 0.5 * (lo + hi);
        const double u = s.kp * (1.0 / s.mu + grid / std::sqrt(s.kvb + v * v));
        const double e1 = v / s.kp * (u > 30.0 ? u : std::log1p(std::exp(u)));
        const double ip = e1 > 0.0 ? 2.0 * std::pow(e1, s.ex) / s.kg1 : 0.0;
        if (v - (s.bPlus - s.load * ip) > 0.0) hi = v; else lo = v;
    }
    return 0.5 * (lo + hi);
}

struct Table {
    // g(s) = (F(s) - s) / s^2. Storing it this way keeps the result exact at low drive.
    float g[kSteps + 1];
    double low = 0.0, high = 0.0;      // F(-kRange), F(kRange)

    void build(const Stage& s)
    {
        const double h = 1.0e-3;
        const double v0 = plateVolts(s, s.bias);
        const double slope = (plateVolts(s, s.bias + h * s.swing) - plateVolts(s, s.bias - h * s.swing)) / (2.0 * h);
        auto F = [&](double x) { return (plateVolts(s, s.bias + x * s.swing) - v0) / slope; };
        for (int i = 0; i <= kSteps; ++i) {
            const double x = -kRange + i * (2.0 * kRange / kSteps);
            if (i != kSteps / 2) g[i] = (float)((F(x) - x) / (x * x));
        }
        g[kSteps / 2] = 0.5f * (g[kSteps / 2 - 1] + g[kSteps / 2 + 1]);
        low = F(-kRange); high = F(kRange);
    }

    // What the tube adds to the sample x at drive d (d > 0).
    double added(double x, double d) const
    {
        const double s = d * x;
        if (s >= kRange)  return high / d - x;
        if (s <= -kRange) return low / d - x;
        const double at = (s + kRange) * (kSteps / (2.0 * kRange));
        const int i = std::min((int)at, kSteps - 1);
        const double f = at - i;
        return (g[i] + f * (g[i + 1] - g[i])) * s * x;
    }
};

// Built the first time a plugin is created (never on the audio thread).
inline const Table* tables()
{
    static const struct All { Table t[kColors]; All() { for (int c = 0; c < kColors; ++c) t[c].build(kStage[c]); } } all;
    return all.t;
}

// ----- 4x oversampling -------------------------------------------------------
// Two stages of polyphase all-pass half-bands (80 dB and 89 dB stop bands). Up
// followed by down is an all-pass: the level is flat at every frequency, only
// the phase turns.
constexpr double kFirst[6]  = {0.0602973910, 0.2159714446, 0.4125907204,    // 1x <-> 2x
                               0.6043586265, 0.7727156537, 0.9238861387};
constexpr double kSecond[3] = {0.0702240593, 0.2850862804, 0.6845413589};   // 2x <-> 4x

// One of the two all-pass chains of a half-band: every second coefficient.
template <int N> struct Path {
    double x[N] = {}, y[N] = {};
    double run(double in, const double* coeff)
    {
        for (int i = 0; i < N; ++i) {
            const double out = (in - y[i]) * coeff[2 * i] + x[i];
            x[i] = in; y[i] = out; in = out;
        }
        return in;
    }
};

struct First {
    Path<3> a, b;
    void up(double x, double& o0, double& o1) { o0 = a.run(x, kFirst); o1 = b.run(x, kFirst + 1); }
    double down(double v0, double v1) { return 0.5 * (a.run(v1, kFirst) + b.run(v0, kFirst + 1)); }
};
struct Second {
    Path<2> a; Path<1> b;
    void up(double x, double& o0, double& o1) { o0 = a.run(x, kSecond); o1 = b.run(x, kSecond + 1); }
    double down(double v0, double v1) { return 0.5 * (a.run(v1, kSecond) + b.run(v0, kSecond + 1)); }
};

struct Channel {
    First up1, down1;
    Second up2, down2;
    double dcX = 0.0, dcY = 0.0;
    double added = 0.0, signal = 0.0;   // energy of the last sample, for the Heat gauge

    // One input sample. shape(u) returns what the tube adds to the 4x sample u.
    template <class Shape> double run(double x, double dcPole, const Shape& shape)
    {
        double half[2], out[2];
        up1.up(x, half[0], half[1]);
        added = signal = 0.0;
        for (int i = 0; i < 2; ++i) {
            double u0, u1;
            up2.up(half[i], u0, u1);
            // DC blocker on the added part only (even harmonics create an offset).
            const double a0 = shape(u0);
            const double b0 = a0 - dcX + dcPole * dcY; dcX = a0; dcY = b0;
            const double a1 = shape(u1);
            const double b1 = a1 - dcX + dcPole * dcY; dcX = a1; dcY = b1;
            out[i] = down2.down(u0 + b0, u1 + b1);
            added  += b0 * b0 + b1 * b1;
            signal += u0 * u0 + u1 * u1;
        }
        return down1.down(out[0], out[1]);
    }
};

} // namespace tube
