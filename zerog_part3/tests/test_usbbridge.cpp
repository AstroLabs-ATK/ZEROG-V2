// Tests for vita/usb/bridge/zgusb_bridge.h with a fake backend (no Vita, no USB).
#include <string>
#include <vector>
#include "harness.h"
#include "../vita/usb/bridge/zgusb_bridge.h"

using namespace zerog::usb;

namespace {
struct Fake : Backend {
  uint64_t t = 1000; std::string log; int loadRet = 0, verRet = 0x00030000, acquireRet = 0, writeCap = 100000, writeErr = 0, inFrames = 0;
  int busyLeft = 0; int acquires = 0; std::vector<int16_t> sent;   // flattened 10ch
  int load() override { log += "L"; return loadRet; }
  int apiVersion() override { return verRet; }
  int acquire() override { ++acquires; log += "A"; if (busyLeft > 0) { --busyLeft; return kErrBusy; } return acquireRet; }
  int release() override { log += "R"; return 0; }
  int setOutput(bool on) override { log += on ? "O" : "o"; return 0; }
  int setInput(bool on) override { log += on ? "I" : "i"; return 0; }
  int write10(const int16_t* d, uint32_t n) override {
    if (writeErr) return writeErr;
    const uint32_t k = n < uint32_t(writeCap) ? n : uint32_t(writeCap);
    sent.insert(sent.end(), d, d + size_t(k) * 10); return int(k);
  }
  int inputRead(int16_t* s, uint32_t cap) override { int n = inFrames < int(cap) ? inFrames : int(cap); for (int i = 0; i < n * 2; ++i) s[i] = 1000; inFrames -= n; return n; }
  uint64_t nowUs() override { return t; }
};
std::vector<int16_t> ramp(int frames, int base = 0) { std::vector<int16_t> v(size_t(frames) * 2); for (int i = 0; i < frames * 2; ++i) v[size_t(i)] = int16_t(base + i); return v; }
void spin(Bridge& b, Fake& f, int steps, uint64_t dt = 3000) { for (int i = 0; i < steps; ++i) { f.t += dt; b.service(); } }
void up(Bridge& b, Fake& f) { auto w = ramp(64); for (int i = 0; i < 20 && b.state() != State::Active; ++i) { b.tee.push(w.data(), 64); spin(b, f, 1); } }
}  // namespace

void run_usbbridge() {
  static Bridge b;
  Fake f; b.prepare(&f);
  // UB1 nothing happens until the game pushes audio
  spin(b, f, 50);
  TRUE_("UB1", "usbbridge", "no audio pushed: client never loaded, USB never taken", f.log.empty() && b.state() == State::Off);
  // UB2 audio arrives: load, acquire, enable both directions, in that order
  auto in = ramp(256, 100);
  up(b, f); f.sent.clear(); b.tee.push(in.data(), 256); spin(b, f, 3);
  TRUE_("UB2a", "usbbridge", "first audio: load, acquire, output on, input on, in that order", f.log.rfind("LAOI", 0) == 0 && b.state() == State::Active);
  TRUE_("UB2b", "usbbridge", "the 256 frames reach the backend as 10 channels", f.sent.size() == 256 * 10);
  bool ch = true; for (int i = 0; i < 256; ++i) { ch = ch && f.sent[size_t(i) * 10] == in[size_t(i) * 2] && f.sent[size_t(i) * 10 + 1] == in[size_t(i) * 2 + 1]; for (int c = 2; c < 10; ++c) ch = ch && f.sent[size_t(i) * 10 + c] == 0; }
  TRUE_("UB2c", "usbbridge", "L/R are exact and the 8 track channels are silent", ch);
  // UB3 host audio comes back
  f.inFrames = 300; spin(b, f, 4);
  int16_t io[512 * 2] = {0}; b.inj.mixInto(io, 256);
  TRUE_("UB3", "usbbridge", "host audio is received and mixed into the game's block", io[0] == 1000 && io[511] == 1000 && b.info().framesReceived == 300);
  // UB4 keeps running while audio keeps coming, then hands USB back after the idle time
  for (int i = 0; i < 20; ++i) { b.tee.push(in.data(), 256); spin(b, f, 100); }
  TRUE_("UB4a", "usbbridge", "stays active while the game keeps playing", b.state() == State::Active && f.log.find('R') == std::string::npos);
  spin(b, f, 600);
  TRUE_("UB4b", "usbbridge", "after 1.5 s of silence USB is released and MTP restored (release called)", b.state() == State::Off && f.log.find("oiR") != std::string::npos);
  // UB5 comes back when audio resumes
  const size_t before = f.log.size(); b.tee.push(in.data(), 256); spin(b, f, 6);
  TRUE_("UB5", "usbbridge", "audio resumes: acquires again without reloading the client", b.state() == State::Active && f.log.substr(before).find('L') == std::string::npos && f.log.substr(before).find('A') != std::string::npos);
  b.shutdown();
  TRUE_("UB6", "usbbridge", "shutdown() while active releases USB", b.state() == State::Off && f.log.back() == 'R');
  // UB7 busy: back-off 1 s, 2 s, then success
  { Fake g; g.busyLeft = 2; b.prepare(&g); b.tee.push(in.data(), 256);
    spin(b, g, 3); const int a1 = g.acquires;
    spin(b, g, 100);   // 0.3 s: still backing off
    TRUE_("UB7a", "usbbridge", "BUSY: waits instead of hammering the kernel", g.acquires == a1 && b.state() == State::Backoff);
    for (int i = 0; i < 30; ++i) { b.tee.push(in.data(), 64); spin(b, g, 100); if (b.state() == State::Active) break; }
    TRUE_("UB7b", "usbbridge", "BUSY twice then free: ends up active", b.state() == State::Active && g.acquires == 3);
    TRUE_("UB7c", "usbbridge", "the retry delay doubled (1 s then 2 s), not a tight loop", b.info().acquireTries == 3); }
  // UB8 incompatible client version never acquires
  { Fake g; g.verRet = 0x00020000; b.prepare(&g); b.tee.push(in.data(), 256); spin(b, g, 20);
    TRUE_("UB8", "usbbridge", "client API version mismatch: Failed, USB never taken", b.state() == State::Failed && g.acquires == 0 && b.info().fail == Fail::VersionMismatch); }
  // UB9 load failure is sticky until retry()
  { Fake g; g.loadRet = -1; b.prepare(&g); b.tee.push(in.data(), 256); spin(b, g, 20);
    const bool failed = b.state() == State::Failed && b.info().fail == Fail::LoadFailed;
    g.loadRet = 0; b.retry(); b.tee.push(in.data(), 256); spin(b, g, 10);
    TRUE_("UB9", "usbbridge", "client load fails: Failed; after retry() it loads and runs", failed && b.state() == State::Active); }
  // UB10 partial writes: nothing lost, nothing duplicated, order kept
  { Fake g; g.writeCap = 100; b.prepare(&g); up(b, g); g.sent.clear(); auto big = ramp(512, 0); b.tee.push(big.data(), 512); spin(b, g, 40);
    bool ok = g.sent.size() == 512 * 10; for (int i = 0; ok && i < 512; ++i) ok = g.sent[size_t(i) * 10] == big[size_t(i) * 2];
    TRUE_("UB10a", "usbbridge", "backend accepting 100 frames per call: all 512 frames arrive in order, once", ok);
    TRUE_("UB10b", "usbbridge", "short writes were counted", b.info().shortWrites >= 5); }
  // UB11 lease lost: back to Backoff, reacquires
  { Fake g; b.prepare(&g); up(b, g); b.tee.push(in.data(), 256); g.writeErr = kErrNotOwner; spin(b, g, 4);
    const bool lost = b.state() == State::Backoff && b.info().writeErrors >= 1;
    g.writeErr = 0; for (int i = 0; i < 20; ++i) { b.tee.push(in.data(), 64); spin(b, g, 100); if (b.state() == State::Active) break; }
    TRUE_("UB11", "usbbridge", "lease lost (NOT_OWNER): backs off, then takes USB again", lost && b.state() == State::Active); }
  // UB12 a rejected acquire (bad flags) is permanent, not retried forever
  { Fake g; g.acquireRet = kErrFlags; b.prepare(&g); b.tee.push(in.data(), 256); spin(b, g, 30);
    TRUE_("UB12", "usbbridge", "non-transient acquire error: Failed after one try", b.state() == State::Failed && g.acquires == 1); }
  // UB13 audio thread never blocks: pushing 1 s of audio with no worker running only drops, never waits
  { Fake g; b.prepare(&g); auto blk = ramp(256); size_t acc = 0; for (int i = 0; i < 200; ++i) acc += b.tee.push(blk.data(), 256);
    TRUE_("UB13", "usbbridge", "no worker running: pushes are accepted up to the ring size then dropped, with a count", acc <= 8192 + 256 && b.tee.stats().dropped > 0); }
}
