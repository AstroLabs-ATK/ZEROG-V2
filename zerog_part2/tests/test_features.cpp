#include <chrono>
#include "harness.h"
#include "synth.h"
#include "zerog/features.h"

using namespace zerog;

void run_features() {
  // F1 flat grey
  {
    Features f = extractFeatures(synth::flat(128, 128, 128, 128, 128));
    MAX_("F1a", "features", "flat: detail", f.detail, 0.02, "0..1");
    MAX_("F1b", "features", "flat: edgeDensity", f.edgeDensity, 0.01, "0..1");
    MAX_("F1c", "features", "flat: noise", f.noise, 0.02, "0..1");
    MAX_("F1d", "features", "flat: entropy", f.entropy, 0.05, "0..1");
    MAX_("F1e", "features", "flat: repeatStrength", f.repeatStrength, 0.01, "0..1");
    NEAR_("F1f", "features", "flat: lightMean", f.lightMean, 128.0 / 255.0, 0.01, "0..1");
  }
  // F2 horizontal ramp
  {
    Features f = extractFeatures(synth::gradX(128, 128));
    MAX_("F2a", "features", "ramp: detail", f.detail, 0.05, "0..1");
    MAX_("F2b", "features", "ramp: symLR (not mirror-symmetric)", f.symLR, 0.10, "0..1");
    MIN_("F2c", "features", "ramp: symUD (symmetric top/bottom)", f.symUD, 0.99, "0..1");
  }
  // F3 vertical stripes, period 8 px on the 64 grid
  {
    Features f = extractFeatures(synth::stripes(64, 64, 8, true));
    NEAR_("F3a", "features", "v-stripes: period (lag of 64)", f.repeatPeriod * 64.0, 8.0, 0.5, "px");
    MIN_("F3b", "features", "v-stripes: repeatStrength", f.repeatStrength, 0.8, "0..1");
    NEAR_("F3c", "features", "v-stripes: orientation (0.5 = vertical)", f.orientation, 0.5, 0.03, "turns");
    MIN_("F3d", "features", "v-stripes: orientStrength", f.orientStrength, 0.9, "0..1");
    // same stripes at 4x size must give the same period fraction (scale invariance)
    Features g = extractFeatures(synth::stripes(256, 256, 32, true));
    NEAR_("F3e", "features", "v-stripes 256px: same period fraction", g.repeatPeriod, f.repeatPeriod, 0.01, "frac");
  }
  // F4 horizontal stripes
  {
    Features f = extractFeatures(synth::stripes(64, 64, 8, false));
    double o = std::min(double(f.orientation), 1.0 - double(f.orientation));
    MAX_("F4a", "features", "h-stripes: orientation distance from horizontal", o, 0.03, "turns");
    NEAR_("F4b", "features", "h-stripes: period (lag of 64)", f.repeatPeriod * 64.0, 8.0, 0.5, "px");
  }
  // F5 random noise
  {
    Features f = extractFeatures(synth::noise(160, 120, 7));
    MIN_("F5a", "features", "noise: detail", f.detail, 0.7, "0..1");
    MIN_("F5b", "features", "noise: noise", f.noise, 0.9, "0..1");
    MIN_("F5c", "features", "noise: entropy", f.entropy, 0.8, "0..1");
    MAX_("F5d", "features", "noise: repeatStrength (random is not a rhythm)", f.repeatStrength, 0.3, "0..1");
    // grain must read the same whatever the camera size (this caught a real bug: it used to drop to 0.59 at 640x480)
    Features n128 = extractFeatures(synth::noise(128, 128, 7)), n256 = extractFeatures(synth::noise(256, 256, 7)),
             n640 = extractFeatures(synth::noise(640, 480, 7));
    MIN_("F5e", "features", "noise at 128x128", n128.noise, 0.9, "0..1");
    MIN_("F5f", "features", "noise at 640x480 (Vita camera size)", n640.noise, 0.9, "0..1");
    MAX_("F5g", "features", "noise: 128 vs 640 sizes agree", std::fabs(n128.noise - n640.noise), 0.1, "0..1");
    MIN_("F5h", "features", "noise at 256x256", n256.noise, 0.9, "0..1");
    MAX_("F5i", "features", "smooth ramp at 640x480: noise", extractFeatures(synth::gradX(640, 480)).noise, 0.05, "0..1");
    MAX_("F5j", "features", "weak grain (amp 0.04 on grey) reads clearly below full noise",
         extractFeatures(synth::noise(640, 480, 9, 0.04f)).noise, n640.noise - 0.3, "0..1");
  }
  // F6 colour
  {
    Features w = extractFeatures(synth::flat(64, 64, 220, 160, 100));
    NEAR_("F6a", "features", "warm tint: hue", w.hue, 0.0833, 0.03, "turns");
    MIN_("F6b", "features", "warm tint: warm", w.warm, 0.65, "0..1");
    Features c = extractFeatures(synth::flat(64, 64, 60, 100, 200));
    NEAR_("F6c", "features", "cool tint: hue", c.hue, 0.619, 0.03, "turns");
    MAX_("F6d", "features", "cool tint: warm", c.warm, 0.35, "0..1");
    MIN_("F6e", "features", "flat colour: hueStrength", w.hueStrength, 0.9, "0..1");
    Features g = extractFeatures(synth::flat(64, 64, 128, 128, 128));
    MAX_("F6f", "features", "grey: hueStrength", g.hueStrength, 0.05, "0..1");
    MAX_("F6g", "features", "grey: sat", g.sat, 0.02, "0..1");
  }
  // F7 exposure robustness: same pattern at half brightness
  {
    Image a = synth::stripes(64, 64, 8, true);
    Image b = synth::scaled(a, 0.5f);
    Features fa = extractFeatures(a), fb = extractFeatures(b);
    MIN_("F7a", "features", "half exposure: lightMean differs", std::fabs(fa.lightMean - fb.lightMean), 0.2, "0..1");
    NEAR_("F7b", "features", "half exposure: detail unchanged", fb.detail, fa.detail, 0.08, "0..1");
    NEAR_("F7c", "features", "half exposure: edgeDensity unchanged", fb.edgeDensity, fa.edgeDensity, 0.08, "0..1");
    NEAR_("F7d", "features", "half exposure: repeatStrength unchanged", fb.repeatStrength, fa.repeatStrength, 0.05, "0..1");
    // a textured scene too (noise + stripes)
    Image s = synth::scene(11);
    Features sa = extractFeatures(s), sb = extractFeatures(synth::scaled(s, 0.5f));
    NEAR_("F7e", "features", "scene at half exposure: detail", sb.detail, sa.detail, 0.12, "0..1");
    NEAR_("F7f", "features", "scene at half exposure: orientation strength", sb.orientStrength, sa.orientStrength, 0.12, "0..1");
  }
  // F8 hash
  {
    Image a = synth::scene(5), b = synth::scene(6);
    TRUE_("F8a", "features", "hash: same image same hash", extractFeatures(a).hash == extractFeatures(a).hash);
    TRUE_("F8b", "features", "hash: different images different hash", extractFeatures(a).hash != extractFeatures(b).hash);
    INFO_("F8c", "features", "hash unchanged after x0.98 brightness (1=yes)",
          extractFeatures(a).hash == extractFeatures(synth::scaled(a, 0.98f)).hash ? 1 : 0, "bool");
  }
  // F9 symmetric
  {
    Features f = extractFeatures(synth::mirrored(128, 128, 3));
    MIN_("F9a", "features", "mirrored: symLR", f.symLR, 0.95, "0..1");
    Features n = extractFeatures(synth::noise(128, 128, 3));
    MAX_("F9b", "features", "plain noise: symLR", n.symLR, f.symLR - 0.1, "0..1");
  }
  // F10 speed (host, not Vita)
  {
    Image big = synth::scene(9, 640, 480);
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 20; ++i) (void)extractFeatures(big);
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 20.0;
    INFO_("F10", "features", "extractFeatures 640x480 on host", ms, "ms");
  }
}
