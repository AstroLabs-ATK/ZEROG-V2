// comp.h - clean stereo compressor ("GLASS"). No colour, no added delay.
//
// SPDX-License-Identifier: MIT
//
//   side chain: optional high-pass -> louder of left/right -> peak held ~11 ms
//               -> level in dB -> threshold / ratio / 6 dB soft knee
//               -> attack and release -> one gain for both channels
//
// Why it stays clean:
//   * The peak hold is longer than half a cycle of 45 Hz, so a steady tone gives
//     a perfectly still gain, even with the fastest attack and release. A gain
//     that wobbles with the waveform is what makes a compressor distort.
//   * The audio path is only a multiplication. No filters, no oversampling.
//   * Gain of exactly 1 leaves the samples untouched.
// What it gives up: there is no look-ahead (that would delay the audio), so the
// first instant of a sharp hit passes before the gain comes down.
//
// Auto release: two followers, whichever is turning down more wins. A quick one
// (60 ms) handles short peaks; a slow one only builds up on sustained level and
// lets go over about 1.2 s.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace comp {

struct Params {
    bool on = false;
    double thresholdDb = 0, ratio = 2, attackMs = 10, releaseMs = 0 /* 0 = auto */;
    double makeupDb = 0, mix = 1 /* 0..1 */, scHz = 0 /* 0 = no side-chain filter */;
};

// Quick log2 / 2^x (no library calls per sample). Error under 0.001 dB.
inline double log2Fast(double x)
{
    std::uint64_t bits; std::memcpy(&bits, &x, 8);
    int e = (int)((bits >> 52) & 0x7ff) - 1023;
    bits = (bits & 0x000fffffffffffffULL) | 0x3ff0000000000000ULL;
    double m; std::memcpy(&m, &bits, 8);                    // 1 <= m < 2
    if (m > 1.4142135623730951) { m *= 0.5; ++e; }
    const double z = (m - 1.0) / (m + 1.0), z2 = z * z;
    return e + 2.8853900817779268 * z * (1.0 + z2 * (1.0 / 3.0 + z2 * (0.2 + z2 / 7.0)));
}
inline double exp2Fast(double x)
{
    const double n = std::floor(x + 0.5), f = (x - n) * 0.69314718055994531;
    const double p = 1.0 + f * (1.0 + f * (0.5 + f * (1.0 / 6.0 + f * (1.0 / 24.0 + f * (1.0 / 120.0 + f / 720.0)))));
    std::uint64_t bits = (std::uint64_t)((int)n + 1023) << 52;
    double s; std::memcpy(&s, &bits, 8);
    return p * s;
}

class Compressor {
public:
    void prepare(double sampleRate)
    {
        fs_ = sampleRate;
        block_ = std::max(1, (int)std::ceil(0.011 * sampleRate / kBlocks));
        smooth_ = coeff(0.012);
        autoFastRel_ = coeff(0.060); autoSlowAtt_ = coeff(0.600); autoSlowRel_ = coeff(1.200);
    }
    // Jump to the settings and forget the past.
    void reset(const Params& p)
    {
        set(p);
        thr_.snap(thrT_); slope_.snap(slopeT_); makeup_.snap(makeupT_); wet_.snap(wetT_);
        std::memset(hold_, 0, sizeof(hold_));
        now_ = held_ = fast_ = slow_ = gr_ = 0.0;
        for (auto& s : sc_) s = Filter();
        count_ = slot_ = 0;
    }
    // Cheap enough to call once per audio block.
    void set(const Params& p)
    {
        thrT_ = p.thresholdDb;
        slopeT_ = 1.0 - 1.0 / std::max(1.0, p.ratio);
        makeupT_ = p.makeupDb;
        wetT_ = p.on ? std::min(1.0, std::max(0.0, p.mix)) : 0.0;
        if (p.attackMs != attackMs_) { attackMs_ = p.attackMs; attack_ = coeff(0.001 * std::max(0.05, p.attackMs)); }
        if (p.releaseMs != releaseMs_) { releaseMs_ = p.releaseMs; if (p.releaseMs > 0) release_ = coeff(0.001 * p.releaseMs); }
        auto_ = p.releaseMs <= 0;
        if (p.scHz != scHz_) {
            scHz_ = p.scHz;
            if (scHz_ > 0) {
                const double g = std::tan(3.14159265358979323846 * scHz_ / fs_);
                a1_ = 1.0 / (1.0 + g * (g + kK)); a2_ = g * a1_; a3_ = g * a2_;
            }
        }
    }
    void process(double& l, double& r)
    {
        thr_.step(thrT_, smooth_); slope_.step(slopeT_, smooth_); makeup_.step(makeupT_, smooth_); wet_.step(wetT_, smooth_);

        // Side chain. A bad sample must not stick in the filters or the followers.
        double a = std::isfinite(l) ? l : 0.0, b = std::isfinite(r) ? r : 0.0;
        const double ha = sc_[0].highPass(a, a1_, a2_, a3_), hb = sc_[1].highPass(b, a1_, a2_, a3_);
        if (scHz_ > 0) { a = ha; b = hb; }
        const double level = std::max(std::fabs(a), std::fabs(b));

        // Largest peak of the last 11 ms or so.
        now_ = std::max(now_, level);
        const double peak = std::max(now_, held_);
        if (++count_ >= block_) {
            count_ = 0; hold_[slot_] = now_; slot_ = (slot_ + 1) % kBlocks; now_ = 0.0;
            held_ = 0.0; for (double v : hold_) held_ = std::max(held_, v);
        }

        double target = 0.0;   // wanted reduction in dB
        if (peak > 1.0e-6) {
            const double over = 6.0205999132796240 * log2Fast(peak) - thr_.v;
            if (over >= 3.0) target = slope_.v * over;
            else if (over > -3.0) target = slope_.v * (over + 3.0) * (over + 3.0) / 12.0;
        }

        follow(fast_, target, attack_, auto_ ? autoFastRel_ : release_);
        if (auto_) { follow(slow_, target, autoSlowAtt_, autoSlowRel_); gr_ = std::max(fast_, slow_); }
        else { slow_ = fast_; gr_ = fast_; }

        if (wet_.v == 0.0 || (gr_ == 0.0 && makeup_.v == 0.0)) return;   // untouched
        const double gain = exp2Fast((makeup_.v - gr_) * 0.16609640474436813);
        const double k = 1.0 + wet_.v * (gain - 1.0);
        l *= k; r *= k;
    }
    // What is being turned down right now, in dB (0 when switched off).
    double reductionDb() const { return wet_.v > 0.0 ? gr_ : 0.0; }

private:
    static constexpr int kBlocks = 8;
    static constexpr double kK = 1.4142135623730951;   // Butterworth
    struct Filter {
        double z1 = 0, z2 = 0;
        double highPass(double x, double a1, double a2, double a3)
        {
            const double v3 = x - z2, v1 = a1 * z1 + a2 * v3, v2 = z2 + a2 * z1 + a3 * v3;
            z1 = 2.0 * v1 - z1; z2 = 2.0 * v2 - z2;
            return x - kK * v1 - v2;
        }
    };
    // Two one-pole smoothers in series, so a control starts and stops gently.
    struct Glide {
        double v = 0, m = 0;
        void snap(double t) { v = m = t; }
        void step(double t, double a)
        {
            if (v == t && m == t) return;
            m += a * (t - m); v += a * (m - v);
            if (std::fabs(t - v) < 1.0e-5 && std::fabs(t - m) < 1.0e-5) v = m = t;
        }
    };
    double coeff(double seconds) const { return 1.0 - std::exp(-1.0 / (seconds * fs_)); }
    static void follow(double& env, double target, double up, double down)
    {
        env += (target > env ? up : down) * (target - env);
        if (target == 0.0 && env < 1.0e-4) env = 0.0;
    }

    double fs_ = 44100, smooth_ = 1;
    Glide thr_, slope_, makeup_, wet_;
    double thrT_ = 0, slopeT_ = 0, makeupT_ = 0, wetT_ = 0;
    double attack_ = 1, release_ = 1, attackMs_ = -1, releaseMs_ = -1, scHz_ = 0, a1_ = 0, a2_ = 0, a3_ = 0;
    double autoFastRel_ = 1, autoSlowAtt_ = 1, autoSlowRel_ = 1;
    bool auto_ = true;
    int block_ = 61, count_ = 0, slot_ = 0;
    double hold_[kBlocks] = {}, now_ = 0, held_ = 0, fast_ = 0, slow_ = 0, gr_ = 0;
    Filter sc_[2];
};

} // namespace comp
