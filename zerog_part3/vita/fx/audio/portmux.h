// Platform-free core of the in-game audio plugin: tracks the game's audio ports and decides, for every sceAudioOutOutput call,
// which buffer the real function should receive. The plugin (zgfx_audio.cpp) is only the taiHEN glue around this class, so the
// logic is tested on the PC with a fake mailbox and clock (tests/test_portmux.cpp).
//
// Rules:
//  * The game's buffer is never written to. Processed audio goes to a private scratch buffer; the original is forwarded
//    untouched whenever anything is off, unsupported, invalid or late.
//  * Only stereo 16-bit ports of type MAIN or BGM at 48 kHz with 64..1024 frames are processed (the chain's constants are for 48 kHz).
//  * At most kMaxChains ports are processed at once (a third port is passed through).
//  * Settings are fetched from the kernel mailbox every 50 ms by each port on its own (no shared mutable state between ports).
#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>
#include "zerog/fxchain.h"
#include "../shared/zgfx_api.h"

namespace zgfx {
namespace fx = ::zerog::fx;

// Values of the SDK enums (checked against <psp2/audioout.h> when built for the Vita).
constexpr int kTypeMain = 0, kTypeBgm = 1;
constexpr int kModeMono = 0, kModeStereo = 1;
constexpr int kMaxFrames = 1024, kMinFrames = 64, kMaxChains = 2, kMaxPorts = 16;
constexpr uint32_t kPollUs = 50000, kStatusUs = 500000;

struct Env {
  uint64_t (*nowUs)(void*) = nullptr;
  int (*getParams)(void*, void* blob, uint32_t size, uint32_t* seq) = nullptr;   // > 0 bytes if changed, 0 unchanged, < 0 error
  int (*postStatus)(void*, const void* blob, uint32_t size) = nullptr;
  void (*fpEnter)(void*, uint32_t* saved) = nullptr;                              // set flush-to-zero, remember the old state
  void (*fpLeave)(void*, uint32_t saved) = nullptr;
  // USB bridge (optional). Called on the audio thread, only for the single MAIN port that owns the bridge, only while Params::usb is on.
  // usbTee gets the game's final block (after the effects), usbMix then adds host audio into it. Both must be lock-free and never block.
  void (*usbTee)(void*, const int16_t* stereo, int frames) = nullptr;
  void (*usbMix)(void*, int16_t* stereo, int frames) = nullptr;
  void* ctx = nullptr;
};

class PortMux {
 public:
  void init(const Env& e) {
    env_ = e;
    for (auto& p : ports_) p.port.store(-1);
    for (auto& c : chains_) c.busy.store(false);
    usbOwner_.store(-1);
  }
  // Call after the real sceAudioOutOpenPort succeeded (port >= 0).
  void onOpen(int port, int type, int len, int freq, int mode) {
    if (port < 0) return;
    onRelease(port);  // a reused id replaces a stale entry
    Port* p = claimPort(port);
    if (!p) return;
    p->type = type; p->len = len; p->freq = freq; p->mode = mode;
    attach(*p);
  }
  // Call after the real sceAudioOutSetConfig succeeded. A negative value means "unchanged".
  void onSetConfig(int port, int len, int freq, int mode) {
    Port* p = find(port);
    if (!p) return;
    if (len >= 0) p->len = len;
    if (freq >= 0) p->freq = freq;
    if (mode >= 0) p->mode = mode;
    detach(*p);
    attach(*p);
  }
  void onRelease(int port) {
    Port* p = find(port);
    if (!p) return;
    detach(*p);
    p->port.store(-1);
  }
  // Returns the buffer the real sceAudioOutOutput must be given.
  const void* onOutput(int port, const void* buf) {
    if (!buf) return buf;
    Port* p = find(port);
    if (!p || !p->chain) return buf;
    const uint64_t now = env_.nowUs ? env_.nowUs(env_.ctx) : 0;
    if (now - p->lastPoll >= kPollUs || p->lastPoll == 0) {
      p->lastPoll = now ? now : 1;
      pollParams(*p);
    }
    fx::Chain& c = p->chain->chain;
    const bool usb = usbWanted(*p);
    if (!c.active() && !usb) return buf;
    const int n = p->len;
    std::memcpy(p->scratch, buf, size_t(n) * 4);
    bool did = false;
    if (c.active()) {
      uint32_t saved = 0;
      if (env_.fpEnter) env_.fpEnter(env_.ctx, &saved);
      const uint64_t t0 = env_.nowUs ? env_.nowUs(env_.ctx) : 0;
      did = c.processS16(p->scratch, n);
      const uint64_t t1 = env_.nowUs ? env_.nowUs(env_.ctx) : 0;
      if (env_.fpLeave) env_.fpLeave(env_.ctx, saved);
      c.endBlock(double(t1 - t0) * 1e-6, n);
      if (now - p->lastStatus >= kStatusUs) { p->lastStatus = now; postStatus(*p); }
    }
    if (usb) {
      env_.usbTee(env_.ctx, p->scratch, n);   // the game's own sound goes to the host first ...
      if (env_.usbMix) env_.usbMix(env_.ctx, p->scratch, n);   // ... then host audio is added, so it is never sent straight back
      did = true;
    }
    return did ? static_cast<const void*>(p->scratch) : buf;
  }
  int activePorts() const {
    int n = 0;
    for (const auto& p : ports_) if (p.port.load() >= 0 && p.chain) ++n;
    return n;
  }
  // Test hooks
  fx::Chain* chainOf(int port) { Port* p = find(port); return p && p->chain ? &p->chain->chain : nullptr; }
  bool processedPort(int port) { Port* p = find(port); return p && p->chain; }

 private:
  struct ChainSlot { std::atomic<bool> busy{false}; fx::Chain chain; };
  struct Port {
    std::atomic<int> port{-1};
    int type = 0, len = 0, freq = 0, mode = 0;
    ChainSlot* chain = nullptr;
    uint32_t seq = 0;
    uint8_t usb = 0;
    uint64_t lastPoll = 0, lastStatus = 0;
    int16_t scratch[kMaxFrames * 2];
  };
  Port* find(int port) {
    for (auto& p : ports_) if (p.port.load() == port) return &p;
    return nullptr;
  }
  Port* claimPort(int port) {
    for (auto& p : ports_) {
      int expect = -1;
      if (p.port.compare_exchange_strong(expect, port)) { p.chain = nullptr; p.usb = 0; p.seq = 0; p.lastPoll = p.lastStatus = 0; return &p; }
    }
    return nullptr;
  }
  static bool eligible(const Port& p) {
    return (p.type == kTypeMain || p.type == kTypeBgm) && p.freq == 48000 && p.mode == kModeStereo && p.len >= kMinFrames && p.len <= kMaxFrames;
  }
  void attach(Port& p) {
    if (!eligible(p)) return;
    for (auto& c : chains_) {
      bool expect = false;
      if (c.busy.compare_exchange_strong(expect, true)) {
        c.chain.prepare(48000.0, p.len);   // allocates (limiter delay lines): done here, on the game's open call, never inside the output call
        p.chain = &c;
        p.seq = 0;
        p.lastPoll = 0;
        return;
      }
    }
  }
  // True when this port is the one MAIN port that owns the bridge and the switch is on. Only one port may ever tee, so two
  // MAIN ports cannot interleave into the same USB stream.
  bool usbWanted(Port& p) {
    const int me = p.port.load();
    if (!p.usb || p.type != kTypeMain || !env_.usbTee) { int e = me; usbOwner_.compare_exchange_strong(e, -1); return false; }
    int cur = usbOwner_.load();
    if (cur == me) return true;
    if (cur >= 0) return false;
    int e = -1;
    return usbOwner_.compare_exchange_strong(e, me);
  }
  void detach(Port& p) {
    { int e = p.port.load(); usbOwner_.compare_exchange_strong(e, -1); }
    p.usb = 0;
    ChainSlot* c = p.chain;
    p.chain = nullptr;
    if (c) c->busy.store(false);
  }
  void pollParams(Port& p) {
    if (!env_.getParams) return;
    alignas(4) uint8_t blob[ZGFX_PARAM_BYTES];
    const int n = env_.getParams(env_.ctx, blob, sizeof blob, &p.seq);
    if (n == int(sizeof(fx::Params))) {
      fx::Params q;
      std::memcpy(&q, blob, sizeof q);
      p.chain->chain.setParams(q);   // ignored by the chain if the header is wrong
      fx::Params qq = q;
      if (fx::sanitize(qq)) p.usb = qq.usb;
    }
  }
  void postStatus(Port& p) {
    if (!env_.postStatus) return;
    const fx::Status& s = p.chain->chain.status();
    ZgfxStatusBlob b;
    std::memset(&b, 0, sizeof b);
    b.magic = ZGFX_STATUS_MAGIC; b.seq = s.blocks; b.activePorts = uint32_t(activePorts()); b.shedLevel = s.shedLevel;
    b.blocks = s.blocks; b.late = s.late; b.loadEma = s.loadEma; b.loadWorst = s.loadWorst; b.predictedPct = s.predictedPct;
    b.peakDb = s.peakDb; b.reductionDb = s.reductionDb;
    env_.postStatus(env_.ctx, &b, sizeof b);
  }
  Env env_;
  std::atomic<int> usbOwner_{-1};
  Port ports_[kMaxPorts];
  ChainSlot chains_[kMaxChains];
};

}  // namespace zgfx
