// ZERO-G TEXGEN: texture generator. Four tracks, two synth layers each, a texture rack per track. The vault (three dials) decides every random draw, so a result can
// be recalled from its code. It makes five candidates at a time with galactic names; you audition, keep or discard them, and the generator learns which ranges you keep.
//
// Honest limits: written on a PC and checked against the Vita headers with a host compiler only. Never built by the VitaSDK or run on a Vita until a CI log and your own
// report say so. The cost numbers for layers are ESTIMATES; the texture module costs come from the B5 measurements. Nothing here has been judged by ear.
// The master level is held low (about -9 dBFS peak) and soft-clipped. Start with the headphone volume low.
//
// Controls: L/R track, up/down candidate, Cross audition, Square keep, Start discard, Triangle new batch, Circle mute track,
//           left/right turn the vault dial (hold Select + left/right to pick the dial), Select + Cross restore the track's previous sound.
//           Hold Select + Start for 1 s to quit.
// Optional: put a picture at ux0:data/zerog_texgen/seed.jpg. At start it leans the learned ranges toward the picture (strength 0.4), sets the vault from the picture,
// and the four heaviest planets of its world are drawn as the tracks. Aiming at a planet with the motion sensor is NOT in this version; L/R pick the track.
#include <psp2/audioout.h>
#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <vector>
#include <vita2d.h>
#include "../common/vitafs.h"
#include "zerog/batch.h"
#include "zerog/stream.h"
#include "zerog/cover.h"
#include "zerog/features.h"
#include "zerog/planets.h"
#include "zerog/fastscroll.h"
#include "zerog/layer.h"
#include "zerog/palette.h"

namespace pal = zerog::pal;
namespace gn = zerog::gen;

static const char* kRoot = "ux0:data/zerog_texgen";
static const char* kRanges = "ux0:data/zerog_texgen/ranges.txt";
static const char* kKeeps = "ux0:data/zerog_texgen/kept";
static const char* kLast = "ux0:data/zerog_texgen/last_vault.txt";
static const char* kSeed = "ux0:data/zerog_texgen/seed.jpg";   // optional: a picture that leans the first candidates
static vita2d_pgf* gFont = nullptr;
static uint64_t nowUs() { return sceKernelGetProcessTimeWide(); }
static void text(float x, float y, uint32_t c, float s, const char* t) { vita2d_pgf_draw_text(gFont, x, y, c, s, t); }

// ---- shared with the audio thread ----------------------------------------------------------------------------------------------------
struct Shared {
  gn::ParamSet sets[gn::kMaxTracks]; float gain[gn::kMaxTracks]; bool mute[gn::kMaxTracks], solo[gn::kMaxTracks], dropped[gn::kMaxTracks]; int active;
  volatile uint32_t version;
};
static Shared gShared;
static volatile int gRun = 0, gErr = 0, gShed = 0, gPlaying = 1; static volatile int gSusp[gn::kMaxTracks] = {0, 0, 0, 0}; /* gSusp: set by the audio thread when the CPU ran short */ static volatile float gLoad = 0.f, gWorst = 0.f;
static SceUID gThread = -1;

static int audioThread(SceSize, void*) {
  const int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, 256, 48000, SCE_AUDIO_OUT_MODE_STEREO);
  if (port < 0) { gErr = port; gRun = 0; return 0; }
  static gn::Mixer mixer; mixer.prepare(48000.0, 20261205u);
  static float l[256], r[256]; static int16_t out[512]; uint32_t seen = 0xFFFFFFFFu; int over = 0; int active = 1; float cost[gn::kMaxTracks] = {0, 0, 0, 0}, sets_gain[gn::kMaxTracks] = {0.8f, 0.8f, 0.8f, 0.8f}; bool sMute[gn::kMaxTracks] = {}, sSolo[gn::kMaxTracks] = {}, sDrop[gn::kMaxTracks] = {}, audible[gn::kMaxTracks] = {true, false, false, false}, dirty = true;
  const float deadlineUs = 256.f / 48000.f * 1e6f;
  while (gRun) {
    if (seen != gShared.version) {   // take a consistent copy of what the screen wrote
      Shared c; for (int tries = 0; tries < 4; ++tries) { const uint32_t v = gShared.version; c = gShared; if (v == gShared.version) { seen = v; break; } }
      for (int t = 0; t < gn::kMaxTracks; ++t) mixer.setTrack(t, c.sets[t]);
      for (int t = 0; t < gn::kMaxTracks; ++t) { cost[t] = gn::trackCostPct444(c.sets[t]); gSusp[t] = 0; }   // a change from the screen lifts the automatic suspension; if still too slow it comes back within 3 blocks
      for (int t = 0; t < gn::kMaxTracks; ++t) { sets_gain[t] = c.gain[t]; sMute[t] = c.mute[t]; sSolo[t] = c.solo[t]; sDrop[t] = c.dropped[t]; }
      active = std::max(1, std::min(gn::kMaxTracks, c.active)); over = 0; gShed = 0; dirty = true;
    }
    if (dirty) { bool anySolo = false; for (int t = 0; t < gn::kMaxTracks; ++t) anySolo = anySolo || (sSolo[t] && !sDrop[t]);
      for (int t = 0; t < gn::kMaxTracks; ++t) { const bool aud = gn::trackAudible(sMute[t], sSolo[t], sDrop[t], gSusp[t] != 0, anySolo); audible[t] = aud && t < active; mixer.setMix(t, sets_gain[t], 0.5f, !aud); }
      dirty = false; }
    mixer.setActive(active); gPlaying = 0; for (int t = 0; t < active; ++t) if (audible[t]) ++gPlaying;
    const uint64_t t0 = nowUs(); mixer.process(l, r, 256);
    for (int i = 0; i < 256; ++i) { const float a = tanhf(0.6f * l[i]) * 0.35f, b = tanhf(0.6f * r[i]) * 0.35f; out[2 * i] = int16_t(lrintf(a * 32767.f)); out[2 * i + 1] = int16_t(lrintf(b * 32767.f)); }
    const float used = float(nowUs() - t0) / deadlineUs; gLoad += (used - gLoad) * 0.05f; gWorst = std::max(gWorst * 0.999f, used);
    if (used > 0.85f) { if (++over >= 3) { const int v = gn::pickSuspend(audible, cost, gn::kMaxTracks); if (v >= 0) { gSusp[v] = 1; gShed = 1; dirty = true; } over = 0; } } else over = 0;   // too slow three blocks in a row: suspend the most expensive audible track for now and warn; the owner decides what to drop
    sceAudioOutOutput(port, out);
  }
  memset(out, 0, sizeof out); for (int i = 0; i < 4; ++i) sceAudioOutOutput(port, out);
  sceAudioOutReleasePort(port); return 0;
}

// ---- state ---------------------------------------------------------------------------------------------------------------------------
struct TrackState { gn::ParamSet cur, prev; std::string name = "empty"; bool mute = false, solo = false, dropped = false; float gain = 0.8f; };
static TrackState gTrack[gn::kMaxTracks];
static gn::Vault gVault; static gn::Ranges gRanges, gLearned;   // gLearned is what is saved; gRanges is gLearned leaned toward the photo, so the lean never piles up between runs
static gn::Cascade gCascade; static gn::NameBook gNames;
static zerog::World gWorld; static gn::PlanetTracks gPT; static bool gHavePhoto = false;
static gn::Stream gStream; static std::string gNote;

static void push() {
  for (int t = 0; t < gn::kMaxTracks; ++t) { gShared.sets[t] = gTrack[t].cur; gShared.gain[t] = gTrack[t].gain; gShared.mute[t] = gTrack[t].mute; gShared.solo[t] = gTrack[t].solo; gShared.dropped[t] = gTrack[t].dropped; }
  gn::ParamSet s[gn::kMaxTracks]; int n = 0; for (int t = 0; t < gn::kMaxTracks; ++t) { s[t] = gTrack[t].cur; if (gTrack[t].name != "empty") n = t + 1; }
  gShared.active = std::max(1, n);   // every track that has a sound plays; the audio thread's own timing check drops one only if blocks really run late (the cost estimate is not used to decide: it is unmeasured and was silencing tracks 2-4)
  __sync_synchronize(); gShared.version = gShared.version + 1;
}
// the next random sound from the vault (or the one after it if you stepped back); it is put on the selected track straight away
static void audition(int trk, const gn::Candidate& c) { gTrack[trk].prev = gTrack[trk].cur; gTrack[trk].cur = c.p; gTrack[trk].name = c.name; gTrack[trk].mute = false; push(); gNote = std::string(gn::styleName(gStream.style())) + ": " + c.name; }
static void restartStream() { gStream.reset(); gNames.reset(); }
static std::string safeName(const std::string& s) { std::string o; for (char c : s) o += (isalnum((unsigned char)c) || c == ' ') ? c : '_'; return o; }
static void saveRanges() { zgfs::mkdirs(kRoot); zgfs::writeText(kRanges, gLearned.serialize()); zgfs::writeText(kLast, gVault.code() + "\n"); }


// Reads seed.jpg (if present and sane), makes a world from it, leans the ranges and sets the vault from the picture's loose hash.
static bool loadSeedPhoto() {
  std::string head; if (!zgfs::readAll(kSeed, head, 262144)) return false; int w = 0, h = 0;
  if (!zerog::cover::jpegSize(reinterpret_cast<const uint8_t*>(head.data()), head.size(), w, h) || !zerog::cover::sizeOk(w, h)) { gNote = "seed.jpg is unreadable or too large (max 2048 px side)"; return false; }
  vita2d_texture* tex = vita2d_load_JPEG_file(kSeed); if (!tex) { gNote = "seed.jpg could not be decoded"; return false; }
  const int tw = vita2d_texture_get_width(tex), th = vita2d_texture_get_height(tex), stride = vita2d_texture_get_stride(tex); const uint8_t* d = (const uint8_t*)vita2d_texture_get_datap(tex);
  zerog::Image im(128, 128); for (int y = 0; y < 128; ++y) for (int x = 0; x < 128; ++x) { const uint8_t* q = d + size_t(y * th / 128) * size_t(stride) + size_t(x * tw / 128) * 4; uint8_t* o = im.px(x, y); o[0] = q[0]; o[1] = q[1]; o[2] = q[2]; }   // texture bytes are R,G,B,A
  vita2d_wait_rendering_done(); vita2d_free_texture(tex);
  const zerog::Features f = zerog::extractFeatures(im); zerog::StyleControls sc; gWorld = zerog::generateWorld(f, sc, 0.f, 0); gPT = gn::assignTracks(gWorld, gn::kMaxTracks);
  gn::leanRanges(gRanges, zerog::pictureMacros(f), 0.4f); gVault = gn::Vault::fromEntropy(gn::looseHash(f)); gHavePhoto = true; gNote = "seeded from seed.jpg: vault " + gVault.code(); return true;
}

static float estimateCost() {
  gn::ParamSet s[gn::kMaxTracks]; int n = 0; for (int t = 0; t < gn::kMaxTracks; ++t) { s[t] = gTrack[t].cur; if (gTrack[t].name != "empty") n = t + 1; }
  gn::Mixer m; m.setActive(std::max(1, n)); return m.costPct444(s, std::max(1, n));
}

static void drawScreen(int trk, int dial, float quitHold) {
  text(30, 52, pal::rubellite, 1.15f, "ZERO-G TEXGEN");
  char b[200];
  snprintf(b, sizeof b, "Vault %s   dial %d of 3 (Select + left/right picks)   learned: %d kept, %d discarded", gVault.code().c_str(), dial + 1, gRanges.keeps, gRanges.discards);
  text(30, 84, pal::text, 0.75f, b);
  // tracks
  for (int t = 0; t < gn::kMaxTracks; ++t) {
    const float y = 130.f + t * 56.f; const bool sel = t == trk; if (sel) vita2d_draw_rectangle(24, y - 28, 430, 50, pal::panel);
    const char* tag = gTrack[t].dropped ? "   DROPPED" : (gSusp[t] ? "   SUSPENDED (CPU)" : (gTrack[t].solo ? "   SOLO" : (gTrack[t].mute ? "   (muted)" : "")));
    snprintf(b, sizeof b, "%d  %s%s", t + 1, gTrack[t].name.c_str(), tag); text(34, y - 4, gSusp[t] ? pal::ruby : (gTrack[t].solo ? pal::citrine : (sel ? pal::text : pal::dim)), 0.85f, b);
    const gn::ParamSet& p = gTrack[t].cur; vita2d_draw_rectangle(34, y + 6, 300, 6, pal::recess);
    if (gTrack[t].name != "empty") { vita2d_draw_rectangle(34, y + 6, 300.f * p.v[gn::kLevel], 6, pal::sapphire); vita2d_draw_rectangle(34, y + 14, 300.f * p.v[gn::layerBase(1) + gn::kLevel], 4, pal::amethyst); }
  }
  // planet map: the four heaviest planets of the photo's world, seen from the side (x across, y up); the selected track is circled
  if (gHavePhoto) for (int i = 0; i < gPT.n; ++i) { const zerog::Planet& pl = gWorld.planets[size_t(gPT.idx[i])]; const float x = 380.f + pl.pos.x * 44.f, y = 360.f - pl.pos.y * 18.f, r = 4.f + 8.f * pl.mass;
    vita2d_draw_fill_circle(x, y, r, i == trk ? pal::rubellite : pal::silverDark); if (i == trk) vita2d_draw_fill_circle(x, y, r * 0.5f, pal::moonstone); }
  // the sound under audition and the style
  text(480, 100, pal::citrine, 0.85f, "Sound");
  { const gn::Candidate* cur = gStream.current();
    if (cur) { snprintf(b, sizeof b, "%s", cur->name.c_str()); text(486, 146, pal::text, 1.3f, b); snprintf(b, sizeof b, "%d of %d heard", gStream.position() + 1, int(gStream.size())); text(486, 176, pal::dim, 0.75f, b); }
    else text(486, 146, pal::dim, 0.9f, "press Cross for the first sound");
    snprintf(b, sizeof b, "Style: %s", gn::styleName(gStream.style())); text(486, 224, pal::text, 0.85f, b);
    if (gStream.style() == gn::Style::kNear) { vita2d_draw_rectangle(486, 236, 300, 8, pal::recess); vita2d_draw_rectangle(486, 236, 300.f * (gStream.nearHalf() - gn::Stream::kNearMin) / (gn::Stream::kNearMax - gn::Stream::kNearMin), 8, pal::sapphire); text(486, 266, pal::dim, 0.65f, "up/down: tighter / looser around the sound you locked on"); }
    else if (gStream.style() == gn::Style::kLearned) text(486, 258, pal::dim, 0.65f, "draws inside the ranges learned from what you keep and discard");
    else text(486, 258, pal::dim, 0.65f, "draws from the whole of every dial"); }
  // load
  const float cost = estimateCost(); const float load = gLoad;
  int have = 0; for (int t = 0; t < gn::kMaxTracks; ++t) if (gTrack[t].name != "empty") have = t + 1;
  snprintf(b, sizeof b, "Playing %d of %d tracks   audio load %.0f%% of a block (worst %.0f%%)   estimate %.0f%% of a core at 444 MHz%s", std::min((int)gPlaying, std::max(1, have)), std::max(1, have), load * 100.f, gWorst * 100.f, cost, gShed ? "   TRACK DROPPED (too slow)" : "");
  text(30, 400, gShed || load > 0.8f ? pal::ruby : pal::dim, 0.7f, b);
  { int sus = -1; for (int t = 0; t < gn::kMaxTracks; ++t) if (gSusp[t]) sus = t;
    if (sus >= 0) { snprintf(b, sizeof b, "WARNING: the CPU can't keep up, so track %d (%s) is suspended for now.", sus + 1, gTrack[sus].name.c_str()); text(30, 424, pal::ruby, 0.75f, b);
      text(30, 444, pal::citrine, 0.65f, "Select+Circle solos a track so you can hear each alone. Select+Cross drops the one YOU choose (again to bring it back)."); } }
  if (gErr) { snprintf(b, sizeof b, "Audio output error 0x%08X", (unsigned)gErr); text(30, 430, pal::ruby, 0.8f, b); }
  text(30, 462, pal::citrine, 0.75f, gNote.c_str());
  text(16, 500, pal::dim, 0.62f, "L/R track   Cross next sound   Square previous   Triangle keep   Start dislike   Circle mute   up/down style width");
  text(16, 520, pal::dim, 0.62f, "Select+: Circle solo   Cross drop track   Triangle style   Square restore track   left/right vault dial   Select+Start 1 s quit");
  if (quitHold > 0.f) vita2d_draw_rectangle(0, 538, 960.f * quitHold, 6, pal::rubellite);
}

int main(int, char**) {
  zgfs::mkdirs(kRoot); zgfs::mkdirs(kKeeps);
  vita2d_init(); vita2d_set_clear_color(pal::graphite); gFont = vita2d_load_default_pgf(); sceCtrlSetSamplingMode(SCE_CTRL_MODE_DIGITAL);
  { std::string s; if (zgfs::readAll(kRanges, s, 16 * 1024)) { if (gLearned.parse(s)) gNote = "loaded what the generator learned so far"; else gNote = "ranges.txt was damaged: starting fresh"; }
    if (zgfs::readAll(kLast, s, 64)) gn::Vault::parse(s.c_str(), gVault); }
  gShared.active = 1; gShared.version = 0; for (int t = 0; t < gn::kMaxTracks; ++t) { gShared.gain[t] = 0.8f; gShared.mute[t] = false; gShared.solo[t] = false; gShared.dropped[t] = false; }
  gRanges = gLearned;
  { std::string probe; if (zgfs::readAll(kSeed, probe, 16)) loadSeedPhoto(); }
  restartStream(); gRun = 1; gThread = sceKernelCreateThread("zg_texgen_audio", audioThread, 0x10000100, 0x10000, 0, 0, NULL);
  if (gThread >= 0) sceKernelStartThread(gThread, 0, NULL); else { gRun = 0; gErr = gThread; }
  push();
  int trk = 0, dial = 0; unsigned prev = 0; float quitHold = 0.f; uint64_t last = nowUs(); bool quit = false;
  while (!quit) {
    const uint64_t t = nowUs(); const float dt = std::min(0.1f, float(t - last) / 1e6f); last = t;
    SceCtrlData pad; memset(&pad, 0, sizeof pad); sceCtrlPeekBufferPositive(0, &pad, 1); const unsigned down = pad.buttons & ~prev; prev = pad.buttons;
    const bool sel = (pad.buttons & SCE_CTRL_SELECT) != 0;
    if (sel && (pad.buttons & SCE_CTRL_START)) { quitHold += dt; if (quitHold >= 1.f) quit = true; } else quitHold = 0.f;
    if (!(sel && (pad.buttons & SCE_CTRL_START))) {
      if (down & SCE_CTRL_LTRIGGER) trk = (trk + gn::kMaxTracks - 1) % gn::kMaxTracks;
      if (down & SCE_CTRL_RTRIGGER) trk = (trk + 1) % gn::kMaxTracks;
      if (down & SCE_CTRL_UP) gStream.widen(-1);
      if (down & SCE_CTRL_DOWN) gStream.widen(1);
      if (down & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT)) {
        const int dir = (down & SCE_CTRL_RIGHT) ? 1 : -1;
        if (sel) dial = (dial + dir + gn::Vault::kDials) % gn::Vault::kDials;
        else { gVault.turn(dial, dir); restartStream(); gNote = "vault turned: " + gVault.code() + "   Cross for the first sound"; saveRanges(); }
      }
      if (down & SCE_CTRL_CIRCLE) { if (sel) gTrack[trk].solo = !gTrack[trk].solo; else gTrack[trk].mute = !gTrack[trk].mute; push(); if (sel) gNote = gTrack[trk].solo ? "solo on track " + std::to_string(trk + 1) : "solo off on track " + std::to_string(trk + 1); }
      if (sel && (down & SCE_CTRL_TRIANGLE)) { gStream.cycleStyle(); if (gStream.style() == gn::Style::kNear) { if (gTrack[trk].name != "empty") gStream.setAnchor(gTrack[trk].cur); else if (gStream.current()) gStream.setAnchor(gStream.current()->p); }
        gNote = std::string("style: ") + gn::styleName(gStream.style()) + ((gStream.style() == gn::Style::kNear && !gStream.hasAnchor()) ? " (play a sound first so there is something to stay near)" : ""); }
      else if (sel && (down & SCE_CTRL_CROSS)) { gTrack[trk].dropped = !gTrack[trk].dropped; push(); gNote = gTrack[trk].dropped ? "dropped track " + std::to_string(trk + 1) + " (Select+Cross brings it back)" : "track " + std::to_string(trk + 1) + " is back"; }
      else if (down & SCE_CTRL_CROSS) { const gn::Candidate& c = gStream.next(gVault, gRanges, gCascade, gNames); audition(trk, c); }
      else if (sel && (down & SCE_CTRL_SQUARE)) { gTrack[trk].cur = gTrack[trk].prev; gNote = "restored the previous sound on track " + std::to_string(trk + 1); push(); }
      else if (down & SCE_CTRL_SQUARE) { const gn::Candidate* c = gStream.back(); if (c) audition(trk, *c); else gNote = "this is the first sound you heard"; }
      else if ((down & SCE_CTRL_TRIANGLE) && gStream.current()) { const gn::Candidate& c = *gStream.current(); gLearned.keep(c.p); gRanges.keep(c.p); gStream.setAnchor(c.p); saveRanges(); const std::string path = std::string(kKeeps) + "/" + safeName(c.name) + ".txt";
        gNote = zgfs::writeText(path.c_str(), gn::serialize(c)) ? "kept " + c.name + " (style now near it if you choose Near)" : "kept in memory only (could not write the file)"; }
      else if ((down & SCE_CTRL_START) && gStream.current()) { const gn::Candidate c = *gStream.current(); gLearned.discard(c.p); gRanges.discard(c.p); saveRanges(); gStream.dropCurrent();
        const gn::Candidate& n = gStream.next(gVault, gRanges, gCascade, gNames); audition(trk, n); gNote = "disliked " + c.name + "; next: " + n.name; }
    }
    vita2d_start_drawing(); vita2d_clear_screen(); drawScreen(trk, dial, quitHold); vita2d_end_drawing(); vita2d_swap_buffers();
  }
  gRun = 0; if (gThread >= 0) { sceKernelWaitThreadEnd(gThread, NULL, NULL); sceKernelDeleteThread(gThread); }
  vita2d_free_pgf(gFont); vita2d_fini(); sceKernelExitProcess(0); return 0;
}
