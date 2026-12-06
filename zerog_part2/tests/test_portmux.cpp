// Tests for vita/fx/audio/portmux.h: port tracking and buffer routing for the in-game audio plugin, with a fake mailbox and clock.
#include <atomic>
#include <thread>
#include <vector>
#include "harness.h"
#include "../vita/fx/audio/portmux.h"

using namespace zerog;

namespace {
struct Fake {
  uint64_t now = 1000;
  fx::Params params = fx::defaults();
  uint32_t seq = 0;
  int polls = 0, statuses = 0, fpIn = 0, fpOut = 0;
  void set(const fx::Params& p) { params = p; ++seq; }
  int teeCalls = 0, mixCalls = 0, teeFrames = 0; std::vector<int16_t> teed;
};
void usbTee(void* c, const int16_t* b, int n) { Fake& f = *static_cast<Fake*>(c); ++f.teeCalls; f.teeFrames += n; f.teed.assign(b, b + n * 2); }
void usbMix(void* c, int16_t* b, int n) { ++static_cast<Fake*>(c)->mixCalls; for (int i = 0; i < n * 2; ++i) b[i] = int16_t(b[i] + 100); }
uint64_t nowUs(void* c) { return static_cast<Fake*>(c)->now; }
int getParams(void* c, void* blob, uint32_t size, uint32_t* seq) {
  Fake& f = *static_cast<Fake*>(c);
  ++f.polls;
  if (*seq == f.seq || f.seq == 0) return 0;
  if (size < sizeof f.params) return -3;
  std::memcpy(blob, &f.params, sizeof f.params);
  *seq = f.seq;
  return int(sizeof f.params);
}
int postStatus(void* c, const void* blob, uint32_t size) { (void)blob; (void)size; ++static_cast<Fake*>(c)->statuses; return 0; }
void fpEnter(void* c, uint32_t* saved) { ++static_cast<Fake*>(c)->fpIn; *saved = 7; }
void fpLeave(void* c, uint32_t saved) { if (saved == 7) ++static_cast<Fake*>(c)->fpOut; }
zgfx::Env env(Fake& f) {
  zgfx::Env e; e.nowUs = nowUs; e.getParams = getParams; e.postStatus = postStatus; e.fpEnter = fpEnter; e.fpLeave = fpLeave; e.ctx = &f;
  return e;
}
std::vector<int16_t> tone(int frames) {
  std::vector<int16_t> v(size_t(frames) * 2);
  for (int i = 0; i < frames; ++i) { v[size_t(2 * i)] = int16_t(12000 * std::sin(i * 0.05)); v[size_t(2 * i + 1)] = int16_t(9000 * std::sin(i * 0.031)); }
  return v;
}
fx::Params onParams() { fx::Params p = fx::defaults(); p.enabled = 1; p.limiter = 0; p.dither = 0; p.eq[2].gainDb = 6.f; p.eq[2].hz = 1500.f; return p; }
}  // namespace

void run_portmux() {
  static zgfx::PortMux mux;   // large: keep it off the stack
  Fake f;
  mux.init(env(f));
  auto x = tone(256);
  // PM1 ineligible ports are passed through untouched, with the same pointer
  {
    f.set(onParams());
    mux.onOpen(1, zgfx::kTypeMain, 256, 44100, zgfx::kModeStereo);
    mux.onOpen(2, zgfx::kTypeMain, 256, 48000, zgfx::kModeMono);
    mux.onOpen(3, 2 /* voice */, 256, 48000, zgfx::kModeStereo);
    mux.onOpen(4, zgfx::kTypeMain, 32, 48000, zgfx::kModeStereo);
    mux.onOpen(5, zgfx::kTypeMain, 2048, 48000, zgfx::kModeStereo);
    bool same = true;
    for (int p = 1; p <= 5; ++p) { f.now += 60000; same = same && mux.onOutput(p, x.data()) == x.data() && !mux.processedPort(p); }
    TRUE_("PM1", "portmux", "44.1 kHz, mono, voice, too-short and too-long ports are never processed", same);
    for (int p = 1; p <= 5; ++p) mux.onRelease(p);
  }
  // PM2 an eligible port: processed copy, original untouched, settings applied
  {
    mux.onOpen(7, zgfx::kTypeMain, 256, 48000, zgfx::kModeStereo);
    auto orig = x;
    f.now += 60000;
    const void* out = mux.onOutput(7, x.data());
    TRUE_("PM2a", "portmux", "eligible port: the game's buffer is never modified", x == orig);
    TRUE_("PM2b", "portmux", "eligible port: a different (scratch) buffer is returned when settings are on", out != x.data());
    bool changed = false;
    const int16_t* o = static_cast<const int16_t*>(out);
    for (int i = 0; i < 512; ++i) changed = changed || o[i] != x[size_t(i)];
    TRUE_("PM2c", "portmux", "processed audio differs from the input (EQ +6 dB at 1.5 kHz)", changed);
    TRUE_("PM2d", "portmux", "flush-to-zero is entered and left around the DSP", f.fpIn > 0 && f.fpIn == f.fpOut);
  }
  // PM3 settings off: the original pointer comes back
  {
    fx::Params off = fx::defaults(); off.enabled = 0; f.set(off);
    const void* out = nullptr;
    for (int i = 0; i < 40; ++i) { f.now += 60000; out = mux.onOutput(7, x.data()); }
    TRUE_("PM3", "portmux", "settings switched off: after the fade the game's own buffer is forwarded", out == x.data());
    TRUE_("PM3b", "portmux", "a NULL buffer is passed straight through", mux.onOutput(7, nullptr) == nullptr);
  }
  // PM4 polling cadence and status cadence
  {
    Fake g; zgfx::PortMux* m = new zgfx::PortMux; m->init(env(g));
    g.set(onParams());
    m->onOpen(1, zgfx::kTypeMain, 256, 48000, zgfx::kModeStereo);
    for (int i = 0; i < 200; ++i) { g.now += 5333; m->onOutput(1, x.data()); }   // about 1.07 s of 256-frame blocks
    INFO_("PM4i", "portmux", "mailbox polls in 1.07 s of audio", g.polls, "polls");
    TRUE_("PM4a", "portmux", "the mailbox is polled about every 50 ms, not every block (15..30 polls per second)", g.polls >= 15 && g.polls <= 30);
    TRUE_("PM4b", "portmux", "status posted about every 500 ms (1..3 in 1.07 s)", g.statuses >= 1 && g.statuses <= 3);
    delete m;
  }
  // PM5 chain pool and release
  {
    mux.onRelease(7);
    mux.onOpen(1, zgfx::kTypeMain, 256, 48000, zgfx::kModeStereo);
    mux.onOpen(2, zgfx::kTypeBgm, 256, 48000, zgfx::kModeStereo);
    mux.onOpen(3, zgfx::kTypeMain, 256, 48000, zgfx::kModeStereo);
    TRUE_("PM5a", "portmux", "two ports are processed, a third is passed through", mux.processedPort(1) && mux.processedPort(2) && !mux.processedPort(3));
    mux.onRelease(1);
    mux.onOpen(4, zgfx::kTypeMain, 128, 48000, zgfx::kModeStereo);
    TRUE_("PM5b", "portmux", "releasing a port frees its chain for the next open", mux.processedPort(4) && !mux.processedPort(1));
    mux.onSetConfig(4, 512, -1, -1);
    TRUE_("PM5c", "portmux", "SetConfig keeps the port processed with the new length", mux.processedPort(4));
    mux.onSetConfig(4, -1, 44100, -1);
    TRUE_("PM5d", "portmux", "SetConfig to 44.1 kHz drops processing for that port", !mux.processedPort(4));
    mux.onRelease(2); mux.onRelease(3); mux.onRelease(4);
    TRUE_("PM5e", "portmux", "everything released: no active ports", mux.activePorts() == 0);
  }
  // PM6 odd inputs: unknown port, double open, double release, negative port
  {
    bool ok = mux.onOutput(99, x.data()) == x.data();
    mux.onRelease(99); mux.onRelease(-1); mux.onOpen(-5, 0, 256, 48000, 1);
    mux.onOpen(8, zgfx::kTypeMain, 256, 48000, zgfx::kModeStereo);
    mux.onOpen(8, zgfx::kTypeMain, 256, 48000, zgfx::kModeStereo);   // same id again
    ok = ok && mux.activePorts() == 1;
    mux.onRelease(8); mux.onRelease(8);
    TRUE_("PM6", "portmux", "unknown ports, repeated open/release and negative ids are handled without leaks", ok && mux.activePorts() == 0);
  }
  // PM7 threads: two ports run while a third thread opens and releases other ports
  {
    Fake g; zgfx::PortMux* m = new zgfx::PortMux; m->init(env(g));
    g.set(onParams());
    m->onOpen(1, zgfx::kTypeMain, 256, 48000, zgfx::kModeStereo);
    m->onOpen(2, zgfx::kTypeBgm, 256, 48000, zgfx::kModeStereo);
    std::atomic<bool> stop{false};
    std::atomic<int> bad{0};
    auto worker = [&](int port) { auto buf = tone(256); auto copy = buf; while (!stop) { const void* o = m->onOutput(port, buf.data()); if (!o) ++bad; if (buf != copy) ++bad; } };
    std::thread a(worker, 1), b(worker, 2);
    std::thread c([&] { for (int i = 0; i < 2000; ++i) { m->onOpen(10 + (i & 3), zgfx::kTypeMain, 256, 48000, zgfx::kModeStereo); m->onRelease(10 + (i & 3)); } });
    c.join(); stop = true; a.join(); b.join();
    TRUE_("PM7", "portmux", "two ports processing while a third thread opens and releases ports: no corruption of the game's buffers", bad == 0);
    delete m;
  }
  // PM8 USB bridge: tee then mix, only the single MAIN port that owns it, only while the switch is on, with the effects off too
  {
    Fake g; zgfx::PortMux* m = new zgfx::PortMux; zgfx::Env e = env(g); e.usbTee = usbTee; e.usbMix = usbMix; m->init(e);
    auto in = tone(256); const auto orig = in;
    fx::Params p = fx::defaults(); p.enabled = 0; p.usb = 0; g.set(p);
    m->onOpen(1, zgfx::kTypeMain, 256, 48000, zgfx::kModeStereo);
    m->onOpen(2, zgfx::kTypeMain, 256, 48000, zgfx::kModeStereo);
    m->onOpen(3, zgfx::kTypeBgm, 256, 48000, zgfx::kModeStereo);
    TRUE_("PM8a", "portmux", "USB switch off: no tee, no mix, the game's own pointer is returned", m->onOutput(1, in.data()) == in.data() && g.teeCalls == 0 && g.mixCalls == 0);
    p.usb = 1; g.set(p); g.now += 100000;
    const void* o1 = m->onOutput(1, in.data());
    TRUE_("PM8b", "portmux", "USB switch on, effects off: the MAIN port is teed once and mixed once, from a scratch copy", o1 != in.data() && g.teeCalls == 1 && g.mixCalls == 1 && g.teeFrames == 256);
    TRUE_("PM8c", "portmux", "the game's buffer is never written to", in == orig);
    TRUE_("PM8d", "portmux", "the tee sees the game's audio BEFORE the host audio is mixed in (no loopback to the host)", g.teed.size() == 512 && g.teed[10] == orig[10]);
    TRUE_("PM8e", "portmux", "the returned block holds game + host audio", static_cast<const int16_t*>(o1)[10] == int16_t(orig[10] + 100));
    g.now += 100000; const void* o2 = m->onOutput(2, in.data());
    TRUE_("PM8f", "portmux", "a second MAIN port is not teed while the first owns the bridge", o2 == in.data() && g.teeCalls == 1);
    g.now += 100000; m->onOutput(3, in.data());
    TRUE_("PM8g", "portmux", "BGM ports are never teed", g.teeCalls == 1);
    m->onRelease(1); g.now += 100000;
    const void* o4 = m->onOutput(2, in.data());
    TRUE_("PM8h", "portmux", "when the owner closes, the next MAIN port takes over", o4 != in.data() && g.teeCalls == 2);
    p.usb = 0; g.set(p); g.now += 100000; m->onOutput(2, in.data());
    TRUE_("PM8i", "portmux", "switching USB off stops the tee within one poll", g.teeCalls == 2);
    p.usb = 1; p.enabled = 1; p.limiter = 0; p.dither = 0; p.eq[2].gainDb = 6.f; p.eq[2].hz = 1500.f; g.set(p); g.now += 100000;
    m->onOutput(2, in.data());
    TRUE_("PM8j", "portmux", "effects and USB together: tee sees the processed block", g.teeCalls == 3 && g.teed != std::vector<int16_t>(orig.begin(), orig.end()));
    delete m;
  }
  // PM9 no hooks installed: USB flag is ignored safely
  {
    Fake g; zgfx::PortMux* m = new zgfx::PortMux; m->init(env(g));
    fx::Params p = fx::defaults(); p.usb = 1; g.set(p); auto in = tone(256);
    m->onOpen(1, zgfx::kTypeMain, 256, 48000, zgfx::kModeStereo);
    TRUE_("PM9", "portmux", "USB flag on but no USB hooks present: audio passes through untouched", m->onOutput(1, in.data()) == in.data());
    delete m;
  }
}
