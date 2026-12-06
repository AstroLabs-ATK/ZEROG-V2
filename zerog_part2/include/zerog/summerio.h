// File plumbing for ZERO-G SUMMER, kept platform-free so it is tested on the PC: a streaming WAV Source and an atomic Sink on top of two tiny
// raw-file interfaces. The Vita app implements RawRead/RawWrite with sceIo; the tests implement them with stdio.
//   WavFileSource: reads 8/16/24/32-bit PCM and 32-bit float WAV (the formats wav.h parses), mono or stereo, in blocks.
//   AtomicSink:    writes "<final>.zgtmp", and only commit() moves it into place (removing an older file first); abort() removes the temp file, so a
//                  cancelled or failed render never leaves a partial file under its final name.
// Tests: tests/test_summer_io2.cpp.
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include "summerrender.h"
#include "wav.h"

namespace zerog {
namespace sio {

class RawRead {
 public:
  virtual ~RawRead() {}
  virtual bool open(const char* path) = 0;
  virtual int read(void* dst, size_t n) = 0;       // bytes read, 0 at end, <0 on error
  virtual bool seek(uint64_t pos) = 0;
  virtual uint64_t size() const = 0;
  virtual void close() = 0;
};
class RawWrite {
 public:
  virtual ~RawWrite() {}
  virtual bool open(const char* path) = 0;         // create/truncate
  virtual bool write(const void* src, size_t n) = 0;
  virtual bool close() = 0;                        // false if the final flush failed
  virtual bool rename(const char* from, const char* to) = 0;   // replaces `to`
  virtual void remove(const char* path) = 0;
};

class WavFileSource : public render::Source {
 public:
  explicit WavFileSource(RawRead* io, std::string path = std::string()) : io_(io), path_(std::move(path)) {}
  ~WavFileSource() { if (io_ && open_) io_->close(); }
  // Returns false with error() set when the file cannot be used (not a WAV, more than 2 channels, unsupported format...).
  bool open(const char* path) {
    path_ = path ? path : ""; err_.clear(); if (open_) { io_->close(); open_ = false; }
    if (!io_->open(path_.c_str())) { err_ = "cannot open the file"; return false; }
    open_ = true; uint8_t head[4096]; const int n = io_->read(head, sizeof head);
    if (n <= 0) { err_ = "cannot read the file"; return false; }
    info_ = wav::parse(head, size_t(n), io_->size());
    if (!info_.ok) { err_ = info_.error; return false; }
    if (info_.channels < 1 || info_.channels > 2) { err_ = "only mono and stereo files are supported"; return false; }
    if (info_.sampleRate < 8000 || info_.sampleRate > 192000) { err_ = "sample rate out of range"; return false; }
    return rewind();
  }
  size_t read(float* out, size_t frames) override {
    if (!open_ || !info_.ok) return 0;
    const uint64_t left = info_.frames - pos_; size_t n = frames < left ? frames : size_t(left); if (n > kChunk) n = kChunk;
    if (n == 0) return 0;
    raw_.resize(n * info_.blockAlign); size_t got = 0;
    while (got < raw_.size()) { const int r = io_->read(raw_.data() + got, raw_.size() - got); if (r <= 0) break; got += size_t(r); }
    n = got / info_.blockAlign; if (n == 0) { pos_ = info_.frames; return 0; }
    st_.resize(n * 2); wav::decode(info_, raw_.data(), n, st_.data()); pos_ += n;
    if (info_.channels == 1) for (size_t i = 0; i < n; ++i) out[i] = st_[2 * i]; else std::memcpy(out, st_.data(), n * 2 * sizeof(float));
    return n;
  }
  bool rewind() override { if (!open_ || !info_.ok) return false; pos_ = 0; return io_->seek(info_.dataOffset); }
  uint32_t rate() const override { return info_.sampleRate; }
  int channels() const override { return info_.channels; }
  uint64_t frames() const override { return info_.ok ? info_.frames : 0; }
  std::string name() const override { const size_t p = path_.find_last_of("/:"); std::string n = p == std::string::npos ? path_ : path_.substr(p + 1); const size_t d = n.rfind('.'); return d == std::string::npos ? n : n.substr(0, d); }
  const std::string& error() const { return err_; }
  const wav::Info& info() const { return info_; }
 private:
  static constexpr size_t kChunk = 4096;
  RawRead* io_; std::string path_, err_; wav::Info info_; bool open_ = false; uint64_t pos_ = 0; std::vector<uint8_t> raw_; std::vector<float> st_;
};

class AtomicSink : public render::Sink {
 public:
  AtomicSink(RawWrite* io, std::string finalPath) : io_(io), final_(std::move(finalPath)), tmp_(final_ + ".zgtmp") {}
  ~AtomicSink() { if (open_) abort(); }
  bool write(const uint8_t* d, size_t n) override {
    if (done_) return false;
    if (!open_) { if (!io_->open(tmp_.c_str())) { done_ = true; return false; } open_ = true; }
    if (!io_->write(d, n)) return false;
    return true;
  }
  bool commit() override {
    if (done_ || !open_) return false;
    open_ = false; done_ = true;
    if (!io_->close()) { io_->remove(tmp_.c_str()); return false; }
    if (!io_->rename(tmp_.c_str(), final_.c_str())) { io_->remove(tmp_.c_str()); return false; }
    return true;
  }
  void abort() override { if (open_) { io_->close(); open_ = false; } io_->remove(tmp_.c_str()); done_ = true; }
  const std::string& path() const { return final_; }
 private:
  RawWrite* io_; std::string final_, tmp_; bool open_ = false, done_ = false;
};

}  // namespace sio
}  // namespace zerog
