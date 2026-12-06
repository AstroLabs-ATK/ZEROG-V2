// ZERO-G USB bridge worker logic: portable state machine between the in-game audio hook and the upstream psvita-usb-audio-midi
// client API (MIT). The game's audio thread only touches the lock-free rings in usbtee.h; everything that can block or fail
// (loading the client, taking over MTP, USB writes) happens in service(), called every few ms from a worker thread.
//
// Behaviour:
//  * Nothing is loaded or taken over until the game actually pushes audio (the USB bridge switch is on AND a MAIN port is running).
//  * After kIdleUs without audio the bridge hands USB back (upstream restores MTP) and goes idle again.
//  * BUSY / USB_STATE / CONFLICT / NOT_READY while acquiring -> retry with 1 s, 2 s, 4 s, 8 s (max) back-off.
//  * Version mismatch or a failed client load -> Failed (sticky until retry()), the game's audio is never affected.
// Backend is the only platform seam. NOTHING here has run on a Vita; the Vita backend is zgusb_backend_vita.cpp.
#pragma once
#include <cstdint>
#include <cstring>
#include "zerog/usbtee.h"

namespace zerog {
namespace usb {

// Upstream error codes (psvita_usb_audio_midi.h), duplicated so the logic builds and is tested without the SDK.
constexpr int32_t kErrNotReady = int32_t(0x805d0001u), kErrVersion = int32_t(0x805d0002u), kErrFlags = int32_t(0x805d0003u),
                  kErrBusy = int32_t(0x805d0004u), kErrUsbState = int32_t(0x805d0005u), kErrConflict = int32_t(0x805d0006u),
                  kErrNotOwner = int32_t(0x805d0007u);
constexpr int kApiMajor = 3;   // PSVITA_USB_AUDIO_MIDI_API_VERSION 0x00030000
constexpr int kStreamChannels = 10, kMaxWriteFrames = 512, kMaxReadFrames = 512;

struct Backend {
  virtual ~Backend() {}
  virtual int load() = 0;                       // psvitaUsbAudioMidiClientLoad(path): >= 0 ok
  virtual int apiVersion() = 0;                 // psvitaUsbAudioMidiGetApiVersion()
  virtual int acquire() = 0;                    // psvitaUsbAudioMidiAcquire(REPLACE_MTP): >= 0 ok, else an error code
  virtual int release() = 0;
  virtual int setOutput(bool on) = 0;
  virtual int setInput(bool on) = 0;
  virtual int write10(const int16_t* interleaved10, uint32_t frames) = 0;   // frames accepted (may be < frames) or an error code (< 0)
  virtual int inputRead(int16_t* stereo, uint32_t capFrames) = 0;           // frames read or an error code
  virtual uint64_t nowUs() = 0;
};

enum class State : uint8_t { Off, Loading, Acquiring, Active, Backoff, Failed };
enum class Fail : uint8_t { None, LoadFailed, VersionMismatch, AcquireRejected };

struct Info {
  State state = State::Off; Fail fail = Fail::None; int32_t lastError = 0;
  uint32_t acquireTries = 0; uint64_t framesSent = 0, shortWrites = 0, writeErrors = 0, framesReceived = 0;
};

class Bridge {
 public:
  static constexpr uint64_t kIdleUs = 1500000, kBackoffMinUs = 1000000, kBackoffMaxUs = 8000000;

  // Allocates the rings (once, at plugin start). Not real-time safe.
  void prepare(Backend* be) {
    be_ = be; tee.prepare(8192, 1024); inj.prepare(8192);
    st_ = State::Off; info_ = Info{}; pendingN_ = 0; lastPushed_ = 0; lastActiveUs_ = 0; backoffUs_ = kBackoffMinUs; loaded_ = false;
  }
  // Worker thread, every ~2-5 ms.
  void service() {
    const uint64_t now = be_->nowUs();
    const uint64_t pushed = tee.stats().pushed;
    if (pushed != lastPushed_) { lastPushed_ = pushed; lastActiveUs_ = now ? now : 1; }
    const bool wanted = lastActiveUs_ != 0 && now - lastActiveUs_ < kIdleUs;
    switch (st_) {
      case State::Off:
        if (wanted) st_ = State::Loading;
        break;
      case State::Loading:
        if (!loaded_) {
          if (be_->load() < 0) { fail(Fail::LoadFailed, 0); break; }
          loaded_ = true;
        }
        if (((be_->apiVersion() >> 16) & 0xffff) != kApiMajor) { fail(Fail::VersionMismatch, be_->apiVersion()); break; }
        st_ = State::Acquiring;
        break;
      case State::Acquiring: acquire(now, wanted); break;
      case State::Backoff:
        if (!wanted) { st_ = State::Off; backoffUs_ = kBackoffMinUs; }
        else if (now >= retryAtUs_) st_ = State::Acquiring;
        break;
      case State::Active:
        if (!wanted) { teardown(); st_ = State::Off; break; }
        pumpOut(); pumpIn();
        break;
      case State::Failed: break;
    }
    info_.state = st_;
  }
  // Leaves USB in a clean state (restores MTP). Call on plugin unload / process exit path where possible.
  void shutdown() { if (st_ == State::Active) teardown(); st_ = State::Off; info_.state = st_; }
  void retry() { if (st_ == State::Failed) { st_ = State::Off; info_.fail = Fail::None; loaded_ = false; backoffUs_ = kBackoffMinUs; } }
  const Info& info() const { return info_; }
  State state() const { return st_; }

  TeeOut tee;      // game audio thread pushes, worker pumps
  InjectIn inj;    // worker feeds, game audio thread mixes

 private:
  void fail(Fail f, int32_t err) { st_ = State::Failed; info_.fail = f; info_.lastError = err; }
  void acquire(uint64_t now, bool wanted) {
    if (!wanted) { st_ = State::Off; return; }
    ++info_.acquireTries;
    const int r = be_->acquire();
    if (r >= 0) {
      be_->setOutput(true); be_->setInput(true);
      tee.flush(); pendingN_ = 0; inj.setEnabled(true);
      backoffUs_ = kBackoffMinUs; st_ = State::Active; return;
    }
    info_.lastError = r;
    if (r == kErrBusy || r == kErrUsbState || r == kErrConflict || r == kErrNotReady) {
      retryAtUs_ = now + backoffUs_;
      backoffUs_ = backoffUs_ * 2 > kBackoffMaxUs ? kBackoffMaxUs : backoffUs_ * 2;
      st_ = State::Backoff;
    } else {
      fail(Fail::AcquireRejected, r);
    }
  }
  void teardown() {
    inj.setEnabled(false);
    be_->setOutput(false); be_->setInput(false); be_->release();
    tee.flush(); pendingN_ = 0;
  }
  void lost(int32_t err) {   // the lease went away under us (cable pulled, other app took USB): clean up and retry later
    info_.lastError = err; ++info_.writeErrors;
    inj.setEnabled(false); tee.flush(); pendingN_ = 0;
    be_->release();
    retryAtUs_ = be_->nowUs() + backoffUs_; st_ = State::Backoff;
  }
  void sendPending() {
    if (!pendingN_) return;
    for (uint32_t i = 0; i < pendingN_; ++i) {
      wide_[i * 10 + 0] = pending_[i * 2]; wide_[i * 10 + 1] = pending_[i * 2 + 1];
      for (int c = 2; c < kStreamChannels; ++c) wide_[i * 10 + c] = 0;
    }
    const int r = be_->write10(wide_, pendingN_);
    if (r < 0) { if (r == kErrNotOwner || r == kErrUsbState) lost(r); else { info_.lastError = r; ++info_.writeErrors; pendingN_ = 0; } return; }
    const uint32_t took = uint32_t(r) > pendingN_ ? pendingN_ : uint32_t(r);
    info_.framesSent += took;
    if (took < pendingN_) {
      ++info_.shortWrites;
      std::memmove(pending_, pending_ + size_t(took) * 2, size_t(pendingN_ - took) * 4);
    }
    pendingN_ -= took;
  }
  void pumpOut() {
    for (int guard = 0; guard < 4 && st_ == State::Active; ++guard) {
      sendPending();
      if (pendingN_ || st_ != State::Active) return;   // backend is full: leave the rest in the ring (the game side drops, never blocks)
      const size_t n = tee.pump(pending_, kMaxWriteFrames);
      if (!n) return;
      pendingN_ = uint32_t(n);
    }
  }
  void pumpIn() {
    if (st_ != State::Active) return;
    int16_t buf[kMaxReadFrames * 2];
    const int r = be_->inputRead(buf, kMaxReadFrames);
    if (r > 0) { inj.feed(buf, size_t(r)); info_.framesReceived += uint64_t(r); }
    else if (r == kErrNotOwner) lost(r);
  }

  Backend* be_ = nullptr; State st_ = State::Off; Info info_;
  uint64_t lastPushed_ = 0, lastActiveUs_ = 0, retryAtUs_ = 0, backoffUs_ = kBackoffMinUs; bool loaded_ = false;
  int16_t pending_[kMaxWriteFrames * 2]; uint32_t pendingN_ = 0;
  int16_t wide_[kMaxWriteFrames * kStreamChannels];
};

}  // namespace usb
}  // namespace zerog
