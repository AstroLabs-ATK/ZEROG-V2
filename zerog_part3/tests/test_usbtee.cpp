// Tests for include/zerog/usbtee.h (PC only; says nothing about the Vita USB stack).
#include <cmath>
#include <vector>
#include "harness.h"
#include "zerog/usbtee.h"
using namespace zerog;

static std::vector<int16_t> sine16(double f, double sr, size_t n, double amp) {
  std::vector<int16_t> v(n * 2); for (size_t i = 0; i < n; ++i) { const double s = amp * 32767.0 * std::sin(2 * 3.14159265358979323846 * f * double(i) / sr); v[2 * i] = int16_t(std::lround(s)); v[2 * i + 1] = int16_t(std::lround(-s)); } return v;
}

void run_usbtee() {
  { usb::TeeOut t; t.prepare(8192, 512); const auto in = sine16(1000, 48000, 4800, 0.5); std::vector<int16_t> out; std::vector<int16_t> buf(1024 * 2);
    for (size_t i = 0; i < 4800; i += 480) { t.push(in.data() + i * 2, 480); size_t n; while ((n = t.pump(buf.data(), 1024)) > 0) out.insert(out.end(), buf.begin(), buf.begin() + long(n * 2)); }
    TRUE_("UT1a", "usbtee", "48 kHz mode is a bit-exact copy of what the game pushed", out == in);
    TRUE_("UT1b", "usbtee", "...and nothing was dropped", t.stats().dropped == 0 && t.stats().pushed == 4800); }
  { usb::TeeOut t; t.prepare(1024, 512); std::vector<int16_t> blk(512 * 2, 1000); size_t acc = 0; for (int i = 0; i < 4; ++i) acc += t.push(blk.data(), 512);
    TRUE_("UT2a", "usbtee", "a full ring drops the newest frames and counts them (the audio thread never blocks)", acc == 1024 && t.stats().dropped == 1024 && t.stats().pushed == 1024); }
  { usb::TeeOut t; t.prepare(16384, 1024); t.setRate(usb::Rate441); const size_t N = 48000; const auto in = sine16(1000, 48000, N, 0.5); std::vector<int16_t> out; std::vector<int16_t> buf(2048 * 2);
    for (size_t i = 0; i < N; i += 480) { t.push(in.data() + i * 2, 480); size_t n; while ((n = t.pump(buf.data(), 2048)) > 0) out.insert(out.end(), buf.begin(), buf.begin() + long(n * 2)); }
    const double frames = double(out.size() / 2); NEAR_("UT3a", "usbtee", "48 -> 44.1 kHz: one second in gives 44100 frames out (within the filter delay)", frames, 44100.0, 80.0, "frames");
    double pk = 0; for (size_t i = 8000 * 2; i + 2 < out.size() - 8000 * 2; i += 2) pk = std::max(pk, std::fabs(double(out[i])) / 32768.0);
    NEAR_("UT3b", "usbtee", "48 -> 44.1 kHz: a 1 kHz sine at 0.5 keeps its level within 0.05 dB", 20 * std::log10(pk / 0.5), 0.0, 0.05, "dB");
    int zc = 0; for (size_t i = 8000 * 2 + 2; i < out.size() - 8000 * 2; i += 2) if ((out[i - 2] < 0) != (out[i] < 0)) ++zc;
    const double secs = double(out.size() / 2 - 16000) / 44100.0; NEAR_("UT3c", "usbtee", "...and stays at 1 kHz", zc / 2.0 / secs, 1000.0, 3.0, "Hz");
    double ch = 0; for (size_t i = 8000 * 2; i + 1 < out.size() - 8000 * 2; i += 2) ch = std::max(ch, std::fabs(double(out[i]) + double(out[i + 1]))); MAX_("UT3d", "usbtee", "channels stay separate: R is still the inverse of L", ch, 3.0, "LSB"); }
  { usb::TeeOut t; t.prepare(8192, 512); t.setRate(usb::Rate441); std::vector<int16_t> hot(512 * 2, 32767); std::vector<int16_t> out(2048 * 2); size_t n = 0; for (int i = 0; i < 6; ++i) { t.push(hot.data(), 512); n = t.pump(out.data(), 2048); }
    bool ok = n > 100; for (size_t i = n > 100 ? n * 2 - 100 : 0; i < n * 2; ++i) ok = ok && out[i] > 30000;   // a wrap would show up as a large negative value
    TRUE_("UT4a", "usbtee", "full-scale DC stays high after conversion (clipped, never wrapped negative)", ok); }
  { usb::TeeOut t; t.prepare(8192, 512); const auto in = sine16(440, 48000, 512, 0.3); t.push(in.data(), 512); t.flush(); TRUE_("UT5a", "usbtee", "flush empties the ring", t.readableFrames() == 0); }
  { usb::InjectIn x; x.prepare(4096); std::vector<int16_t> host(256 * 2, 1000), game(256 * 2, 2000);
    x.mixInto(game.data(), 256); TRUE_("UT6a", "usbtee", "inject is a no-op while disabled", game[0] == 2000 && x.underrunFrames() == 0);
    x.setEnabled(true); x.feed(host.data(), 256); x.mixInto(game.data(), 256); TRUE_("UT6b", "usbtee", "enabled: host audio is added to the game's block at unity gain", game[0] == 3000 && game[511] == 3000);
    x.feed(host.data(), 100); std::vector<int16_t> g2(256 * 2, 0); x.mixInto(g2.data(), 256);
    TRUE_("UT6c", "usbtee", "a short ring mixes what it has and counts the missing 156 frames", g2[0] == 1000 && g2[199] == 1000 && g2[200] == 0 && x.underrunFrames() == 156);
    x.setGainQ8(128); x.feed(host.data(), 10); std::vector<int16_t> g3(10 * 2, 0); x.mixInto(g3.data(), 10); TRUE_("UT6d", "usbtee", "gain 128/256 halves the host level", g3[0] == 500);
    std::vector<int16_t> loud(8 * 2, 30000), hostLoud(8 * 2, 30000); x.setGainQ8(256); x.feed(hostLoud.data(), 8); x.mixInto(loud.data(), 8); TRUE_("UT6e", "usbtee", "mixing saturates at the 16-bit limits instead of wrapping", loud[0] == 32767);
    x.setEnabled(false); TRUE_("UT6f", "usbtee", "disabling clears whatever was queued", x.readableFrames() == 0); }
  NEAR_("UT7a", "usbtee", "upstream prime depth 6144 frames at 48 kHz", usb::primeLatencyMs(6144, usb::Rate48), 128.0, 0.01, "ms");
  INFO_("UT7b", "usbtee", "same prime depth at 44.1 kHz", usb::primeLatencyMs(6144, usb::Rate441), "ms");
  INFO_("UT7c", "usbtee", "a 1024-frame prime at 48 kHz (what a low-latency setting might use)", usb::primeLatencyMs(1024, usb::Rate48), "ms");
}
