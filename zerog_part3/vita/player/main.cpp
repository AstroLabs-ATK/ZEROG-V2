// ZERO-G PLAYER: plays 16/24/32-bit PCM and 32-bit float .wav files from ux0:data/zerog_player/<folder>/ with an XMB-style browser and a
// retrofuturistic visualizer. A normal app (no background playback). Design: docs/superpowers/specs/2026-12-05-wav-player-design.md
//
// Menu:        left/right = column, up/down = row, Cross = play, Select-less. Hold Circle 1 s = quit.
// Now playing: Cross/Start = pause, L/R = previous/next, d-pad left/right = seek -/+10 s, Triangle = scene, Square = sound check, Circle = back.
//
// Threads: reader (file -> decode -> resample -> dither -> ring), audio (ring -> sceAudioOutOutput), draw (UI, FFT). The audio thread never waits on drawing.
#include <psp2/audioout.h>
#include <psp2/ctrl.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/rtc.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <string>
#include <vector>
#include <vita2d.h>
#include "zerog/fastscroll.h"
#include "zerog/analyzer.h"
#include "zerog/cover.h"
#include "zerog/dither.h"
#include "zerog/library.h"
#include "zerog/palette.h"
#include "zerog/playq.h"
#include "zerog/pluginstatus.h"
#include "zerog/resample.h"
#include "zerog/vis.h"
#include "zerog/wav.h"
#include "zerog/xmb.h"

namespace pal = zerog::pal;
namespace wav = zerog::wav;
namespace play = zerog::play;
namespace vis = zerog::vis;

static const char* kRoot = "ux0:data/zerog_player";
static const char* kRecent = "ux0:data/zerog_player/recent.txt";
static const char* kPluginStatus = "ux0:data/vitacontrol_status.txt";   // written by the VitaControl boot guard (vita/controller)
static const uint32_t kOutRate = 48000;

// ---------- shared state ----------
static zerog::lib::Library gLib;
static std::vector<wav::Info> gInfo;                 // parallel to library entries
static play::Ring gRing, gVizRing;
static play::Transport gTp;
static std::atomic<bool> gQuit{false};

// Requests from the UI to the reader thread (one at a time; the UI waits for the ack before sending another).
enum ReqKind { ReqNone = 0, ReqPlay, ReqNext, ReqPrev, ReqSeek, ReqRepeat, ReqShuffle };
struct Req { ReqKind kind = ReqNone; std::vector<int> list; int start = 0; float seconds = 0.f; int arg = 0; };
static Req gReq;
static std::atomic<unsigned> gReqSeq{0}, gReqAck{0};

// Where each track started in the output stream, so the UI can show the elapsed time. Written by the reader, read by the UI.
struct Start { uint64_t frame; int track; uint64_t offset; };
static Start gStarts[16];
static std::atomic<unsigned> gStartCount{0};
static std::atomic<bool> gStopped{true};             // nothing queued (end of list or nothing chosen yet)
static std::atomic<bool> gWantPlay{false};
static std::atomic<int> gLoadError{0};

// ---------- helpers ----------
static std::string readFile(const char* path, size_t maxBytes) {
  std::string s; SceUID f = sceIoOpen(path, SCE_O_RDONLY, 0); if (f < 0) return s;
  char buf[512]; int n; while (s.size() < maxBytes && (n = sceIoRead(f, buf, sizeof buf)) > 0) s.append(buf, size_t(n));
  sceIoClose(f); return s;
}
static void writeFile(const char* path, const std::string& data) {
  SceUID f = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666); if (f < 0) return; sceIoWrite(f, data.data(), data.size()); sceIoClose(f);
}
// ---------- album cover: a .jpg in the track's folder (rules and size limits: include/zerog/cover.h) ----------
static vita2d_texture* gCover = nullptr; static std::string gCoverPath, gCoverNote;
static void updateCover(const std::string& trackPath) {
  const std::string dir = zerog::cover::dirOf(trackPath);
  std::vector<std::string> files; SceUID d = sceIoDopen(dir.c_str());
  if (d >= 0) { SceIoDirent e; memset(&e, 0, sizeof e); while (sceIoDread(d, &e) > 0 && files.size() < 2000) { if (!SCE_S_ISDIR(e.d_stat.st_mode)) files.push_back(e.d_name); memset(&e, 0, sizeof e); } sceIoDclose(d); }
  const std::string pick = zerog::cover::pick(files, trackPath), path = pick.empty() ? std::string() : dir + "/" + pick;
  if (path == gCoverPath) return;   // same picture as the last track (the usual case inside one album): keep the loaded texture
  if (gCover) { vita2d_wait_rendering_done(); vita2d_free_texture(gCover); gCover = nullptr; }
  gCoverPath = path; gCoverNote.clear();
  if (path.empty()) return;
  const std::string head = readFile(path.c_str(), 262144); int w = 0, h = 0;
  if (!zerog::cover::jpegSize(reinterpret_cast<const uint8_t*>(head.data()), head.size(), w, h)) { gCoverNote = "cover.jpg is not a readable JPEG"; return; }
  if (!zerog::cover::sizeOk(w, h)) { gCoverNote = "cover too large: max 2048 px side, 4 megapixels"; return; }
  gCover = vita2d_load_JPEG_file(path.c_str());
  if (!gCover) gCoverNote = "cover could not be decoded (CMYK JPEG?)";
}
static void scanDir(const std::string& dir, int depth, int& count, void (*progress)(int)) {
  SceUID d = sceIoDopen(dir.c_str()); if (d < 0) return;
  SceIoDirent e; memset(&e, 0, sizeof e); std::vector<std::string> subs;
  while (sceIoDread(d, &e) > 0) {
    const std::string name = e.d_name, full = dir + "/" + name;
    if (SCE_S_ISDIR(e.d_stat.st_mode)) { if (depth < 3) subs.push_back(full); }
    else if (zerog::lib::isWav(name)) {
      wav::Info in; in.ok = false;
      SceUID f = sceIoOpen(full.c_str(), SCE_O_RDONLY, 0);
      if (f >= 0) {
        const SceOff sz = sceIoLseek(f, 0, SCE_SEEK_END); sceIoLseek(f, 0, SCE_SEEK_SET);
        static uint8_t head[16384]; const int n = sceIoRead(f, head, sizeof head); sceIoClose(f);
        if (n > 0) in = wav::parse(head, size_t(n), uint64_t(sz));
      }
      const uint32_t secs = (in.ok && in.sampleRate) ? uint32_t(in.frames / in.sampleRate) : 0;
      gLib.add(full, in.ok ? in.title : "", secs); gInfo.push_back(in);
      if ((++count & 7) == 0 && progress) progress(count);
    }
    memset(&e, 0, sizeof e);
  }
  sceIoDclose(d);
  for (const std::string& s : subs) scanDir(s, depth + 1, count, progress);
}

// ---------- audio thread ----------
static int audioMain(SceSize, void*) {
  const int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, 256, int(kOutRate), SCE_AUDIO_OUT_MODE_STEREO);
  if (port < 0) return -1;
  static int16_t buf[256 * 2];
  while (!gQuit.load(std::memory_order_acquire)) { gTp.render(buf, 256); sceAudioOutOutput(port, buf); gVizRing.write(buf, 256); }
  sceAudioOutReleasePort(port); return 0;
}

// ---------- reader thread ----------
struct Reader {
  SceUID file = -1; int entry = -1; wav::Info info; zerog::resample::Polyphase rs; zerog::dither::Tpdf dith;
  uint64_t written = 0;                       // output frames written to the ring since the last flush
  play::Queue queue; std::vector<int> list;   // list holds library entry indices; queue holds positions in it
  bool eof = true; int skips = 0;
  std::vector<uint8_t> raw; std::vector<float> in, out; std::vector<int16_t> pcm;

  void closeFile() { if (file >= 0) sceIoClose(file); file = -1; }
  void recordStart(int track, uint64_t offset) { const unsigned n = gStartCount.load(std::memory_order_relaxed); gStarts[n & 15] = Start{written, track, offset}; gStartCount.store(n + 1, std::memory_order_release); gTp.pushBoundary(written, track); }
  bool openEntry(int e, uint64_t startFrame) {
    closeFile(); entry = e; info = gInfo[size_t(e)]; if (!info.ok) return false;
    file = sceIoOpen(gLib.entry(e).path.c_str(), SCE_O_RDONLY, 0); if (file < 0) return false;
    if (startFrame >= info.frames) startFrame = 0;
    sceIoLseek(file, SceOff(info.dataOffset + startFrame * info.blockAlign), SCE_SEEK_SET);
    remaining = info.frames - startFrame; rs.init(info.sampleRate, kOutRate); eof = false;
    recordStart(e, startFrame * kOutRate / info.sampleRate); return true;
  }
  uint64_t remaining = 0;
  // Finds the next playable track starting from queue position p (skipping unsupported files). Returns false at the end of the list.
  bool openCurrent(uint64_t startFrame) {
    for (int tries = 0; tries < int(list.size()) + 1; ++tries) {
      const int pos = queue.current(); if (pos < 0) return false;
      if (openEntry(list[size_t(pos)], startFrame)) return true;
      startFrame = 0; if (queue.next() < 0) return false;
    }
    return false;
  }
  void flushAll() {
    gTp.stopFade(); for (int i = 0; i < 200 && !gTp.silent(); ++i) sceKernelDelayThread(1000);
    gTp.flush(); written = 0; gStartCount.store(0, std::memory_order_release);
  }
  void startPlayback(bool play_) { if (play_) gTp.play(); gWantPlay.store(play_); }
  void handle() {
    const unsigned seq = gReqSeq.load(std::memory_order_acquire); if (seq == gReqAck.load()) return;
    const Req r = gReq;   // copy, then ack
    switch (r.kind) {
      case ReqPlay: list = r.list; queue.set(int(list.size()), r.start); flushAll(); gStopped = list.empty() || !openCurrent(0); if (!gStopped) startPlayback(true); break;
      case ReqNext: case ReqPrev: {
        if (list.empty()) break;
        const bool wasPlaying = gWantPlay.load();
        const bool restart = r.kind == ReqPrev && r.seconds > 3.f;   // like a CD player: past 3 s, previous restarts the track
        const int m = restart ? queue.current() : (r.kind == ReqNext ? queue.next() : queue.prev());
        flushAll();
        if (m < 0) { gStopped = true; closeFile(); break; }
        gStopped = !openCurrent(0);
        if (!gStopped) startPlayback(wasPlaying);
        break; }
      case ReqSeek: {
        if (file < 0 || !info.ok) break;
        const bool wasPlaying = gWantPlay.load(); const unsigned n = gStartCount.load(); uint64_t cur = 0;
        if (n) { const Start& s = gStarts[(n - 1) & 15]; const uint64_t pl = gTp.framesPlayed(); cur = (pl > s.frame ? pl - s.frame : 0) + s.offset; }
        double tgt = double(cur) / kOutRate + double(r.seconds); if (tgt < 0) tgt = 0; const uint64_t fr = uint64_t(tgt * info.sampleRate);
        flushAll(); if (fr >= info.frames) { if (queue.next() < 0) { gStopped = true; closeFile(); break; } gStopped = !openCurrent(0); } else gStopped = !openEntry(entry, fr);
        if (!gStopped) startPlayback(wasPlaying);
        break; }
      case ReqRepeat: queue.setRepeat(play::Repeat(r.arg)); break;
      case ReqShuffle: queue.setShuffle(r.arg != 0, 12345u); break;
      default: break;
    }
    gReqAck.store(seq, std::memory_order_release);
  }
  void pump() {
    if (eof || file < 0) { sceKernelDelayThread(8000); return; }
    if (gRing.writable() < 16384) { sceKernelDelayThread(4000); return; }
    const size_t want = size_t(std::min<uint64_t>(remaining, 4096)); size_t got = 0;
    if (want) { raw.resize(want * info.blockAlign); const int n = sceIoRead(file, raw.data(), SceSize(raw.size())); got = n > 0 ? size_t(n) / info.blockAlign : 0; }
    if (got == 0 || remaining == 0) { finishTrack(); return; }
    remaining -= got; in.resize(got * 2); wav::decode(info, raw.data(), got, in.data());
    out.resize(rs.outCapacityFor(got) * 2 + 16); const size_t no = rs.process(in.data(), got, out.data(), out.size() / 2); emit(no);
  }
  void emit(size_t frames) {
    pcm.resize(frames * 2); dith.toInt16(out.data(), pcm.data(), frames * 2);
    size_t done = 0; while (done < frames && !gQuit.load()) { const size_t w = gRing.write(pcm.data() + done * 2, frames - done); done += w; written += w; if (w == 0) sceKernelDelayThread(3000); if (gReqSeq.load() != gReqAck.load()) return; }
  }
  void finishTrack() {
    out.resize(std::max<size_t>(out.size(), 4096)); const size_t n = rs.flush(out.data(), out.size() / 2); emit(n); eof = true;
    const int nx = queue.next(); if (nx < 0) { gStopped = true; closeFile(); return; }
    if (!openCurrent(0)) { gStopped = true; closeFile(); }
  }
};
static int readerMain(SceSize, void*) { static Reader r; while (!gQuit.load(std::memory_order_acquire)) { r.handle(); r.pump(); } r.closeFile(); return 0; }

// ---------- UI ----------
static std::string fmtTime(uint32_t s) { char b[16]; snprintf(b, sizeof b, "%u:%02u", s / 60, s % 60); return b; }
static std::string tagFor(const wav::Info& i) {
  if (!i.ok) return "unsupported";
  char b[32];
  if (i.sampleRate % 1000 == 0) snprintf(b, sizeof b, "%uk/%u%s", i.sampleRate / 1000, i.bits, i.isFloat ? "f" : ""); else snprintf(b, sizeof b, "%.1fk/%u%s", i.sampleRate / 1000.0, i.bits, i.isFloat ? "f" : "");
  return b;
}
static void drawPrims(const vis::PrimList& l) {
  for (int i = 0; i < l.size(); ++i) {
    const vis::Prim& p = l.at(i);
    switch (p.kind) {
      case vis::Line: vita2d_draw_line(p.x0, p.y0, p.x1, p.y1, p.col); break;
      case vis::Rect: vita2d_draw_rectangle(p.x0, p.y0, p.x1 - p.x0, p.y1 - p.y0, p.col); break;
      case vis::Disc: vita2d_draw_fill_circle(p.x0, p.y0, p.x1, p.col); break;
      case vis::Ring: {
        const int seg = p.x1 < 120.f ? 24 : 40; const int passes = p.y1 > 2.5f ? 2 : 1; float px = 0, py = 0;
        for (int k = 0; k < passes; ++k) { const float r = p.x1 + float(k); for (int s = 0; s <= seg; ++s) { const float a = 6.2831853f * float(s) / float(seg), x = p.x0 + std::cos(a) * r, y = p.y0 + std::sin(a) * r; if (s) vita2d_draw_line(px, py, x, y, p.col); px = x; py = y; } }
        break; }
    }
  }
}
static void drawRibbons(float t) {
  for (int k = 0; k < 4; ++k) {
    float px = 0, py = 0; const uint32_t c = pal::withAlpha(k & 1 ? pal::amethyst : pal::sapphire, 0.22f);
    for (int s = 0; s <= 32; ++s) { const float x = 960.f * float(s) / 32.f, y = 300.f + float(k) * 34.f + 40.f * std::sin(x * 0.006f + t * (0.25f + 0.07f * float(k)) + float(k)); if (s) vita2d_draw_line(px, py, x, y, c); px = x; py = y; }
  }
}

int main(int, char**) {
  sceIoMkdir("ux0:data", 0777); sceIoMkdir(kRoot, 0777);
  vita2d_init(); vita2d_set_clear_color(pal::graphite); vita2d_pgf* font = vita2d_load_default_pgf();
  sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
  gLib.setRoot(kRoot);
  { static vita2d_pgf* f = font; static void (*prog)(int) = [](int n) { (void)n; vita2d_start_drawing(); vita2d_clear_screen(); vita2d_pgf_draw_textf(f, 340, 272, pal::text, 1.1f, "Reading library... %d files", n); vita2d_end_drawing(); vita2d_swap_buffers(); };
    int count = 0; scanDir(kRoot, 0, count, prog); }
  gLib.finalize(); gLib.loadRecent(readFile(kRecent, 1 << 16));
  gRing.init(1 << 15); gVizRing.init(1 << 13); gTp.attach(&gRing);
  SceUID audioThread = sceKernelCreateThread("zerog_player_audio", audioMain, 0x10000080, 0x4000, 0, 0, nullptr); if (audioThread >= 0) sceKernelStartThread(audioThread, 0, nullptr);
  SceUID readerThread = sceKernelCreateThread("zerog_player_read", readerMain, 0x10000100, 0x10000, 0, 0, nullptr); if (readerThread >= 0) sceKernelStartThread(readerThread, 0, nullptr);

  zerog::xmb::Menu menu; const int libCols = gLib.categoryCount(), settingsCol = libCols;
  auto counts = [&] { std::vector<int> c; for (int i = 0; i < libCols; ++i) c.push_back(int(gLib.items(i).size())); c.push_back(5); return c; };
  menu.setColumns(counts()); menu.select(gLib.items(0).empty() ? 1 : 0, 0);
  zerog::analyze::Analyzer an; an.init(float(kOutRate)); vis::Synthwave sw; vis::Tunnel tu; vis::Console cn; vis::LedFade leds; vis::PrimList prims;
  bool nowPlaying = false, overlay = false; int scene = 2, repeat = 0; bool shuffle = false, paused = false; float t = 0.f, quitHold = 0.f, pluginTimer = 0.f; std::string pluginLine;
  zerog::FastScroll fastNav; unsigned prevButtons = 0; float holdTimer[2] = {0, 0}; int shownTrack = -2; uint64_t lastTick = sceKernelGetProcessTimeWide();
  while (!gQuit.load()) {
    const uint64_t now = sceKernelGetProcessTimeWide(); float dt = float(now - lastTick) / 1e6f; lastTick = now; if (dt > 0.1f) dt = 0.1f; t += dt;
    pluginTimer -= dt; if (pluginTimer <= 0.f) { pluginTimer = 5.f; SceRtcTick rt; const unsigned long long nowUs = sceRtcGetCurrentTick(&rt) >= 0 ? rt.tick : 0ull; pluginLine = zerog::plugin::describe(zerog::plugin::classify(readFile(kPluginStatus, 400), nowUs, double(sceKernelGetSystemTimeWide()) / 1e6)); }
    SceCtrlData pad; memset(&pad, 0, sizeof pad); sceCtrlPeekBufferPositive(0, &pad, 1);
    const unsigned down = pad.buttons & ~prevButtons; prevButtons = pad.buttons;
    auto rep = [&](unsigned mask, int idx) { if (!(pad.buttons & mask)) { holdTimer[idx] = 0; return false; } if (down & mask) { holdTimer[idx] = -0.35f; return true; } holdTimer[idx] += dt; if (holdTimer[idx] >= 0.07f) { holdTimer[idx] = 0; return true; } return false; };
    const bool ready = gReqSeq.load() == gReqAck.load();
    auto send = [&](Req r) { if (!ready) return; gReq = r; gReqSeq.fetch_add(1, std::memory_order_release); };

    // transport state for display
    const int curEntry = gStopped.load() ? -1 : gTp.currentTrack(); float elapsed = 0.f;
    { const unsigned n = gStartCount.load(std::memory_order_acquire); const uint64_t pl = gTp.framesPlayed(); for (unsigned i = n > 16 ? n - 16 : 0; i < n; ++i) { const Start& s = gStarts[i & 15]; if (s.frame <= pl) elapsed = float(double(pl - s.frame + s.offset) / kOutRate); } }
    if (curEntry != shownTrack && curEntry >= 0) updateCover(gLib.entry(curEntry).path);
    if (curEntry != shownTrack) { shownTrack = curEntry; if (curEntry >= 0) leds.set(wav::ledFor(gInfo[size_t(curEntry)])); else leds.set(wav::LedPair()); }
    if (gStopped.load() && nowPlaying && ready && gTp.silent()) nowPlaying = false;

    if (!nowPlaying) {
      int dx = 0, dy = 0; if (rep(SCE_CTRL_RIGHT, 0)) dx = 1; if (rep(SCE_CTRL_LEFT, 0)) dx = -1; 
      const int dm = fastNav.step(pad.buttons & SCE_CTRL_DOWN, pad.buttons & SCE_CTRL_UP, down & SCE_CTRL_DOWN, down & SCE_CTRL_UP, dt);   // accelerates while held
      menu.step(dt, dx, 0); for (int k = dm < 0 ? -dm : dm; k > 0; --k) menu.step(0.f, 0, dm < 0 ? -1 : 1); (void)dy;
      if ((down & SCE_CTRL_CROSS) && menu.row() >= 0) {
        if (menu.col() == settingsCol) {
          switch (menu.row()) { case 0: repeat = (repeat + 1) % 3; { Req r; r.kind = ReqRepeat; r.arg = repeat; send(r); } break;
            case 1: shuffle = !shuffle; { Req r; r.kind = ReqShuffle; r.arg = shuffle; send(r); } break;
            case 2: break;   // rescan needs a restart in this version
            case 3: pluginTimer = 0.f; break;   // check the controller plugin again
            default: break; }
        } else { Req r; r.kind = ReqPlay; r.list = gLib.items(menu.col()); r.start = menu.row(); if (!r.list.empty()) { const int e = r.list[size_t(r.start)]; gLib.touchRecent(e); writeFile(kRecent, gLib.recentText()); send(r); nowPlaying = true; paused = false; } }
      }
      if (down & SCE_CTRL_START && !gStopped.load()) nowPlaying = true;
      if (pad.buttons & SCE_CTRL_CIRCLE) { quitHold += dt; if (quitHold >= 1.f) gQuit = true; } else quitHold = 0.f;
    } else {
      if (down & (SCE_CTRL_CROSS | SCE_CTRL_START)) { paused = !paused; if (paused) { gTp.pause(); gWantPlay = false; } else { gTp.play(); gWantPlay = true; } }
      if (down & SCE_CTRL_RTRIGGER) { Req r; r.kind = ReqNext; send(r); paused = false; }
      if (down & SCE_CTRL_LTRIGGER) { Req r; r.kind = ReqPrev; r.seconds = elapsed; send(r); paused = false; }
      if (down & SCE_CTRL_RIGHT) { Req r; r.kind = ReqSeek; r.seconds = 10.f; send(r); }
      if (down & SCE_CTRL_LEFT) { Req r; r.kind = ReqSeek; r.seconds = -10.f; send(r); }
      if (down & SCE_CTRL_TRIANGLE) scene = (scene + 1) % 3;
      if (down & SCE_CTRL_SQUARE) overlay = !overlay;
      if (down & SCE_CTRL_CIRCLE) nowPlaying = false;
    }
    // analysis
    { static int16_t tmp[2048 * 2]; static float ftmp[2048 * 2]; size_t got; int guard = 0;
      while ((got = gVizRing.read(tmp, 2048)) > 0 && guard++ < 4) { for (size_t i = 0; i < got * 2; ++i) ftmp[i] = float(tmp[i]) / 32768.f; an.push(ftmp, got); }
      an.update(dt); leds.update(dt); }

    vita2d_start_drawing(); vita2d_clear_screen();
    if (!nowPlaying) {
      drawRibbons(t);
      const float colW = 170.f, cx0 = 150.f;
      for (int c = 0; c <= settingsCol; ++c) {
        const float x = cx0 + (float(c) - menu.colPos()) * colW; if (x < -120.f || x > 1040.f) continue; const bool sel = c == menu.col();
        const char* name = c == settingsCol ? "Settings" : gLib.categoryName(c).c_str();
        vita2d_pgf_draw_text(font, int(x), 70, sel ? pal::rubellite : pal::dim, sel ? 1.25f : 1.0f, name);
      }
      const int c = menu.col();
      if (c == settingsCol) {
        const char* names[5] = {"Repeat", "Shuffle", "Rescan (restart app)", "", "ZERO-G PLAYER 1.0"}; const char* rv[3] = {"off", "one", "all"};
        for (int i = 0; i < 5; ++i) { const float y = 200.f + (float(i) - menu.rowPos()) * 36.f; if (y < 110.f || y > 520.f) continue; const bool sel = i == menu.row(); if (sel) vita2d_draw_rectangle(60, y - 24, 840, 32, pal::panel);
          if (i == 3) { vita2d_pgf_draw_text(font, 80, int(y), sel ? pal::text : pal::dim, 0.8f, pluginLine.empty() ? "Controller plugin: checking..." : pluginLine.c_str()); continue; }
          char b[64]; if (i == 0) snprintf(b, sizeof b, "%s: %s", names[i], rv[repeat]); else if (i == 1) snprintf(b, sizeof b, "%s: %s", names[i], shuffle ? "on" : "off"); else snprintf(b, sizeof b, "%s", names[i]);
          vita2d_pgf_draw_text(font, 80, int(y), sel ? pal::text : pal::dim, 1.0f, b); }
      } else {
        const std::vector<int>& items = gLib.items(c);
        if (items.empty()) vita2d_pgf_draw_text(font, 80, 220, pal::dim, 1.0f, c == 0 ? "Nothing played yet." : "No .wav files here. Put them in ux0:data/zerog_player/<folder>/");
        for (size_t i = 0; i < items.size(); ++i) {
          const float y = 200.f + (float(i) - menu.rowPos()) * 36.f; if (y < 110.f || y > 520.f) continue; const bool sel = int(i) == menu.row(); const auto& e = gLib.entry(items[i]); const wav::Info& inf = gInfo[size_t(items[i])];
          if (sel) vita2d_draw_rectangle(60, y - 24, 840, 32, pal::panel);
          vita2d_pgf_draw_text(font, 80, int(y), sel ? pal::text : (inf.ok ? pal::dim : pal::ruby), 1.0f, e.title.c_str());
          const std::string right = (inf.ok ? fmtTime(e.seconds) + "   " : std::string()) + tagFor(inf); vita2d_pgf_draw_text(font, 900 - vita2d_pgf_text_width(font, 0.9f, right.c_str()), int(y), sel ? pal::citrine : pal::dim, 0.9f, right.c_str());
        }
      }
      vita2d_pgf_draw_text(font, 16, 534, pal::dim, 0.7f, "cross play   hold circle quit   (in player: triangle scene, square sound check, L/R track, d-pad seek)");
      if (quitHold > 0.f) vita2d_draw_rectangle(0, 538, 960.f * quitHold, 6, pal::rubellite);
    } else {
      prims.clear(); const zerog::analyze::Readout& r = an.read();
      if (scene == 0) sw.frame(r, dt, prims); else if (scene == 1) tu.frame(r, dt, prims); else cn.frame(r, dt, prims);
      drawPrims(prims);
      const std::string title = curEntry >= 0 ? gLib.entry(curEntry).title : std::string("");
      vita2d_pgf_draw_text(font, 28, 44, pal::text, 1.2f, title.c_str());
      if (gCover) {   // top right, fitted inside 150 x 150 keeping its shape
        const float cw = float(vita2d_texture_get_width(gCover)), ch = float(vita2d_texture_get_height(gCover)), k = 150.f / (cw > ch ? cw : ch);
        const float x = 794.f + (150.f - cw * k) * 0.5f, y = 16.f + (150.f - ch * k) * 0.5f;
        vita2d_draw_rectangle(x - 3.f, y - 3.f, cw * k + 6.f, ch * k + 6.f, pal::panel);
        vita2d_draw_texture_scale(gCover, x, y, k, k);
      } else if (!gCoverNote.empty()) vita2d_pgf_draw_text(font, 28, 70, pal::dim, 0.8f, gCoverNote.c_str());
      if (curEntry >= 0) {
        const wav::Info& inf = gInfo[size_t(curEntry)]; const uint32_t total = inf.sampleRate ? uint32_t(inf.frames / inf.sampleRate) : 0; const uint32_t el = uint32_t(elapsed);
        char tm[32]; snprintf(tm, sizeof tm, "%s / %s", fmtTime(el > total ? total : el).c_str(), fmtTime(total).c_str());
        vita2d_pgf_draw_text(font, 28, 510, pal::text, 1.0f, tm); prims.clear(); leds.draw(prims, 40.f + vita2d_pgf_text_width(font, 1.0f, tm) + 24.f, 502.f); drawPrims(prims);
        vita2d_draw_rectangle(28, 520, 904, 4, pal::panel); if (total) vita2d_draw_rectangle(28, 520, 904.f * std::min(1.f, elapsed / float(total)), 4, scene == 2 ? pal::orange : pal::rubellite);
        vita2d_pgf_draw_text(font, 700, 510, pal::dim, 0.9f, tagFor(inf).c_str());
      }
      if (paused) vita2d_pgf_draw_text(font, 440, 272, pal::text, 1.4f, "paused");
      if (overlay) { prims.clear(); vis::drawSoundCheck(prims, r, 600.f, 60.f, 340.f, 380.f); drawPrims(prims);
        char b[64]; snprintf(b, sizeof b, "peak %.1f  rms %.1f dBFS", r.peakDb, r.rmsDb); vita2d_pgf_draw_text(font, 612, 128, pal::text, 0.8f, b);
        snprintf(b, sizeof b, "corr %+.2f  width %.2f%s", r.correlation, r.width, vis::monoWarn(r) ? "  MONO!" : ""); vita2d_pgf_draw_text(font, 612, 148, vis::monoWarn(r) ? pal::ruby : pal::dim, 0.8f, b); }
    }
    vita2d_end_drawing(); vita2d_swap_buffers();
  }
  gQuit = true; gTp.stopFade();
  if (readerThread >= 0) sceKernelWaitThreadEnd(readerThread, nullptr, nullptr);
  if (audioThread >= 0) sceKernelWaitThreadEnd(audioThread, nullptr, nullptr);
  if (gCover) { vita2d_wait_rendering_done(); vita2d_free_texture(gCover); }
  vita2d_free_pgf(font); vita2d_fini(); sceKernelExitProcess(0); return 0;
}
