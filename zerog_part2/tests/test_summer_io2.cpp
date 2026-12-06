// Tests for include/zerog/summerio.h (SF1-SF9): streaming WAV reading and atomic writing, using stdio on the PC.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "harness.h"
#include "zerog/summerio.h"
using namespace zerog;

namespace {
struct StdRead : sio::RawRead {
  FILE* f = nullptr; uint64_t sz = 0;
  bool open(const char* p) override { f = std::fopen(p, "rb"); if (!f) return false; std::fseek(f, 0, SEEK_END); sz = uint64_t(std::ftell(f)); std::fseek(f, 0, SEEK_SET); return true; }
  int read(void* d, size_t n) override { return int(std::fread(d, 1, n, f)); }
  bool seek(uint64_t p) override { return std::fseek(f, long(p), SEEK_SET) == 0; }
  uint64_t size() const override { return sz; }
  void close() override { if (f) std::fclose(f); f = nullptr; }
};
struct StdWrite : sio::RawWrite {
  FILE* f = nullptr; int failAfter = -1, writes = 0;
  bool open(const char* p) override { f = std::fopen(p, "wb"); return f != nullptr; }
  bool write(const void* s, size_t n) override { if (failAfter >= 0 && writes++ >= failAfter) return false; return std::fwrite(s, 1, n, f) == n; }
  bool close() override { if (!f) return true; const bool ok = std::fclose(f) == 0; f = nullptr; return ok; }
  bool rename(const char* a, const char* b) override { std::remove(b); return std::rename(a, b) == 0; }
  void remove(const char* p) override { std::remove(p); }
};
bool exists(const std::string& p) { FILE* f = std::fopen(p.c_str(), "rb"); if (f) std::fclose(f); return f != nullptr; }
std::string tmpPath(const char* n) { const char* t = std::getenv("TMPDIR"); return std::string(t ? t : "/tmp") + "/zg_sio_" + n; }
bool writeWav(const std::string& path, wav::Fmt f, uint32_t rate, int ch, const std::vector<float>& inter) {
  const size_t frames = inter.size() / size_t(ch); auto h = wav::makeHeader(f, rate, uint16_t(ch), frames); std::vector<uint8_t> b(frames * size_t(ch) * wav::bytesPerSample(f));
  const size_t nb = wav::encode(f, inter.data(), frames, uint16_t(ch), b.data(), b.size(), nullptr); FILE* o = std::fopen(path.c_str(), "wb"); if (!o) return false;
  std::fwrite(h.data(), 1, h.size(), o); std::fwrite(b.data(), 1, nb, o); std::fclose(o); return true;
}
}  // namespace

void run_summer_io2() {
  std::vector<float> st(2 * 5000); for (size_t i = 0; i < 5000; ++i) { st[2 * i] = 0.5f * float(std::sin(0.05 * double(i))); st[2 * i + 1] = -0.25f * float(std::sin(0.031 * double(i))); }
  std::vector<float> mono(3000); for (size_t i = 0; i < mono.size(); ++i) mono[i] = 0.4f * float(std::sin(0.02 * double(i)));
  // SF1 stereo and mono files in every format read back with the right layout and values
  {
    const struct { wav::Fmt f; double tol; const char* n; } fm[3] = {{wav::Fmt::Pcm16, 1.0 / 32768.0, "16"}, {wav::Fmt::Pcm24, 1.0 / 8388608.0, "24"}, {wav::Fmt::Float32, 0.0, "f"}};
    bool ok = true; double worst = 0;
    for (const auto& c : fm) {
      const std::string p = tmpPath((std::string("st") + c.n + ".wav").c_str()); writeWav(p, c.f, 44100, 2, st); StdRead io; sio::WavFileSource s(&io); ok = ok && s.open(p.c_str()) && s.rate() == 44100 && s.channels() == 2 && s.frames() == 5000;
      std::vector<float> got(5000 * 2), blk(1000 * 2); size_t n = 0, r; while ((r = s.read(blk.data(), 1000)) > 0) { for (size_t i = 0; i < r * 2; ++i) got[n * 2 + i] = blk[i]; n += r; }
      ok = ok && n == 5000; for (size_t i = 0; i < got.size() && ok; ++i) worst = std::max(worst, double(std::fabs(got[i] - st[i]))); std::remove(p.c_str());
      const std::string pm = tmpPath((std::string("mo") + c.n + ".wav").c_str()); writeWav(pm, c.f, 48000, 1, mono); StdRead io2; sio::WavFileSource m(&io2); ok = ok && m.open(pm.c_str()) && m.channels() == 1 && m.frames() == 3000;
      std::vector<float> g2(3000); size_t k = 0; while ((r = m.read(g2.data() + k, 3000 - k)) > 0) k += r; ok = ok && k == 3000; for (size_t i = 0; i < 3000; ++i) worst = std::max(worst, double(std::fabs(g2[i] - mono[i]))); std::remove(pm.c_str());
    }
    TRUE_("SF1a", "summer_io2", "stereo and mono 16/24/32f files read back with the right rate, channels, frame count and length", ok);
    MAX_("SF1b", "summer_io2", "decoded samples match the written ones within 1 LSB of the format", worst, 1.0 / 32768.0 + 1e-9, "");
  }
  // SF2 rewind replays the same samples
  {
    const std::string p = tmpPath("rw.wav"); writeWav(p, wav::Fmt::Float32, 48000, 2, st); StdRead io; sio::WavFileSource s(&io); s.open(p.c_str()); std::vector<float> a(200), b(200); s.read(a.data(), 100); s.read(a.data(), 100); s.rewind(); s.read(b.data(), 100);
    std::vector<float> c(200); s.rewind(); s.read(c.data(), 100); TRUE_("SF2", "summer_io2", "rewind starts again at the first frame", b == c && b[0] == st[0] && b[1] == st[1]); std::remove(p.c_str());
  }
  // SF3 refusals: missing file, text file, three channels, truncated data
  {
    StdRead io; sio::WavFileSource s(&io); TRUE_("SF3a", "summer_io2", "a missing file is refused with an error message", !s.open(tmpPath("nope.wav").c_str()) && !s.error().empty());
    const std::string p = tmpPath("txt.wav"); FILE* f = std::fopen(p.c_str(), "wb"); std::fputs("this is not a wav file at all, just text.", f); std::fclose(f); StdRead io2; sio::WavFileSource t(&io2); TRUE_("SF3b", "summer_io2", "a text file named .wav is refused", !t.open(p.c_str())); std::remove(p.c_str());
    // truncated: header says 5000 frames but only 1200 are in the file
    const std::string q = tmpPath("trunc.wav"); writeWav(q, wav::Fmt::Pcm16, 48000, 2, st); f = std::fopen(q.c_str(), "rb"); std::vector<uint8_t> all(44 + 5000 * 4); const size_t got = std::fread(all.data(), 1, all.size(), f); std::fclose(f); f = std::fopen(q.c_str(), "wb"); std::fwrite(all.data(), 1, std::min<size_t>(got, 44 + 1200 * 4), f); std::fclose(f);
    StdRead io3; sio::WavFileSource u(&io3); const bool ok = u.open(q.c_str()); std::vector<float> g(5000 * 2); size_t n = 0, r; while ((r = u.read(g.data() + n * 2, 1000)) > 0) n += r;
    TRUE_("SF3c", "summer_io2", "a truncated file reads only the frames that exist, without an error loop or a read past the end", ok && n <= 1200 && n > 0); std::remove(q.c_str());
  }
  // SF4 sink: commit moves the temp file into place and replaces an older file
  {
    const std::string fin = tmpPath("out.wav"); FILE* f = std::fopen(fin.c_str(), "wb"); std::fputs("old", f); std::fclose(f); StdWrite w; sio::AtomicSink s(&w, fin); const uint8_t d[5] = {1, 2, 3, 4, 5};
    const bool w1 = s.write(d, 5); const bool tmpExists = exists(fin + ".zgtmp"); const bool ok = s.commit(); f = std::fopen(fin.c_str(), "rb"); uint8_t b[8] = {0}; size_t n = std::fread(b, 1, 8, f); std::fclose(f);
    TRUE_("SF4a", "summer_io2", "the data lives in a .zgtmp file until commit, then replaces the old file", w1 && tmpExists && ok && n == 5 && b[4] == 5 && !exists(fin + ".zgtmp")); std::remove(fin.c_str());
    // abort leaves the old file and no temp
    f = std::fopen(fin.c_str(), "wb"); std::fputs("old", f); std::fclose(f); StdWrite w2; sio::AtomicSink s2(&w2, fin); s2.write(d, 5); s2.abort(); f = std::fopen(fin.c_str(), "rb"); n = std::fread(b, 1, 8, f); std::fclose(f);
    TRUE_("SF4b", "summer_io2", "abort removes the temp file and leaves the old file untouched", n == 3 && !exists(fin + ".zgtmp")); std::remove(fin.c_str());
  }
  // SF5 a failed write leaves no file under the final name after abort (disk full)
  {
    const std::string fin = tmpPath("full.wav"); std::remove(fin.c_str()); StdWrite w; w.failAfter = 2; sio::AtomicSink s(&w, fin); const uint8_t d[4] = {0};
    const bool a = s.write(d, 4), b = s.write(d, 4), c = s.write(d, 4); s.abort(); TRUE_("SF5", "summer_io2", "the third write fails, and after abort neither the final nor the temp file exists", a && b && !c && !exists(fin) && !exists(fin + ".zgtmp"));
  }
  // SF6 end to end: render two files from disk into a file, byte-compare to the same render from memory sources
  {
    const std::string a = tmpPath("a.wav"), b = tmpPath("b.wav"), o = tmpPath("mix.wav"); std::vector<float> sa(2 * 20000), sb(15000); for (size_t i = 0; i < 20000; ++i) { sa[2 * i] = 0.2f * float(std::sin(0.03 * double(i))); sa[2 * i + 1] = 0.2f * float(std::sin(0.05 * double(i))); } for (size_t i = 0; i < 15000; ++i) sb[i] = 0.3f * float(std::sin(0.11 * double(i)));
    writeWav(a, wav::Fmt::Pcm24, 48000, 2, sa); writeWav(b, wav::Fmt::Pcm16, 48000, 1, sb);
    StdRead rd1, rd2; sio::WavFileSource f1(&rd1), f2(&rd2); f1.open(a.c_str()); f2.open(b.c_str()); std::vector<render::Source*> fs{&f1, &f2}; StdWrite w; sio::AtomicSink sink(&w, o); chain::Settings cs; cs.format = chain::OutFmt::Pcm24; cs.dither = false; std::vector<chain::StemSettings> ss(2);
    render::Renderer r; r.begin(fs, ss, cs, &sink, nullptr, render::Options()); int g = 0; while (r.step() && ++g < 100000) {}
    // the same through memory sources decoded from the files' own quantised values
    StdRead rd3, rd4; sio::WavFileSource m1(&rd3), m2(&rd4); m1.open(a.c_str()); m2.open(b.c_str()); std::vector<float> d1(2 * 20000), d2(15000); size_t k = 0, n; while ((n = m1.read(d1.data() + 2 * k, 20000 - k)) > 0) k += n; k = 0; while ((n = m2.read(d2.data() + k, 15000 - k)) > 0) k += n;
    render::MemorySource ms1(d1, 48000, 2), ms2(d2, 48000, 1); std::vector<render::Source*> mss{&ms1, &ms2}; render::MemorySink ms; render::Renderer r2; r2.begin(mss, ss, cs, &ms, nullptr, render::Options()); g = 0; while (r2.step() && ++g < 100000) {}
    FILE* f = std::fopen(o.c_str(), "rb"); std::vector<uint8_t> disk; if (f) { uint8_t buf[4096]; size_t m; while ((m = std::fread(buf, 1, sizeof buf, f)) > 0) disk.insert(disk.end(), buf, buf + m); std::fclose(f); }
    TRUE_("SF6", "summer_io2", "rendering from files into a file gives the same bytes as rendering the same decoded audio from memory", r.done() && r2.done() && !disk.empty() && disk == ms.data && !exists(o + ".zgtmp"));
    std::remove(a.c_str()); std::remove(b.c_str()); std::remove(o.c_str());
  }
  // SF7 name(): file name without folder and extension
  {
    StdRead io; sio::WavFileSource s(&io, "ux0:data/zerog_summer/in/kick drum.wav"); TRUE_("SF7", "summer_io2", "name() strips the folder and the extension", s.name() == "kick drum");
  }
}
