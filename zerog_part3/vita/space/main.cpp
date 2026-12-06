// ZERO-G SPACE: a launcher that lists the installed apps as planet-sized bubbles in a 3D universe.
// A normal app, opened from LiveArea; it does not replace the system shell. Apps are found in ux0:app/<TITLEID>/sce_sys/param.sfo
// and launched with sceAppMgrLaunchAppByUri("psgm:play?titleid=..."). Design: docs/superpowers/specs/2026-12-05-space-universe-design.md
//
// Controls: left stick = x/y, right stick up/down = forward/back (analog) and left/right = shrink/grow, hold R = forward (z), hold L = back, Square = shrink, Triangle = grow (auto-size otherwise),
// Cross = launch the planet in the reticle (must be big enough on screen), Select = warp strip (left/right, Cross to fly, Circle to close),
// Start = fly home, hold Circle for 1 s = quit, front touch: drag = pan, two fingers = pinch to change size.
#include <psp2/appmgr.h>
#include <psp2/ctrl.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/touch.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <string>
#include <vector>
#include <vita2d.h>
#include "zerog/artcache.h"
#include "zerog/sfo.h"
#include "zerog/universe.h"

using namespace zerog::universe;
namespace art = zerog::art;

struct App {
  std::string id, title; uint32_t seed = 0; char letter = '#'; bool recent = false;
  vita2d_texture *far = nullptr, *icon = nullptr, *large = nullptr;
};

static const char* kDataDir = "ux0:data/zerog_space";
static const int kMaxRecent = 12;

static std::vector<std::string> readRecent() {
  std::vector<std::string> v; char buf[512] = {0};
  SceUID f = sceIoOpen("ux0:data/zerog_space/recent.txt", SCE_O_RDONLY, 0);
  if (f < 0) f = sceIoOpen("ux0:data/zerog_space/last.txt", SCE_O_RDONLY, 0);   // older versions kept only the last one
  if (f < 0) return v;
  sceIoRead(f, buf, sizeof buf - 1); sceIoClose(f);
  std::string cur;
  for (const char* p = buf; ; ++p) { if (*p == '\n' || *p == '\r' || *p == 0) { if (!cur.empty()) v.push_back(cur); cur.clear(); if (!*p) break; } else cur += *p; }
  if (int(v.size()) > kMaxRecent) v.resize(size_t(kMaxRecent));
  return v;
}
static void writeRecent(const std::string& launched, std::vector<std::string> v) {
  v.erase(std::remove(v.begin(), v.end(), launched), v.end()); v.insert(v.begin(), launched);
  if (int(v.size()) > kMaxRecent) v.resize(size_t(kMaxRecent));
  std::string out; for (auto& s : v) out += s + "\n";
  sceIoMkdir("ux0:data", 0777); sceIoMkdir(kDataDir, 0777);
  SceUID f = sceIoOpen("ux0:data/zerog_space/recent.txt", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
  if (f >= 0) { sceIoWrite(f, out.c_str(), out.size()); sceIoClose(f); }
}

static std::vector<App> listApps(const std::vector<std::string>& recent) {
  std::vector<App> v;
  SceUID d = sceIoDopen("ux0:app");
  if (d < 0) return v;
  SceIoDirent e;
  while (memset(&e, 0, sizeof e), sceIoDread(d, &e) > 0) {
    if (!SCE_S_ISDIR(e.d_stat.st_mode) || strlen(e.d_name) < 4 || strlen(e.d_name) > 16 || !strcmp(e.d_name, "ZEROGSPC1")) continue;
    char path[128]; snprintf(path, sizeof path, "ux0:app/%s/sce_sys/param.sfo", e.d_name);
    SceUID f = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (f < 0) continue;
    static uint8_t buf[16384];
    int n = sceIoRead(f, buf, sizeof buf); sceIoClose(f);
    char title[64];
    if (n <= 0 || !zerog::sfo::getString(buf, size_t(n), "TITLE", title, sizeof title)) snprintf(title, sizeof title, "%s", e.d_name);
    App a; a.id = e.d_name; a.title = title; a.seed = zerog::space::hashStr(e.d_name); a.letter = letterOf(title[0]);
    a.recent = std::find(recent.begin(), recent.end(), a.id) != recent.end();
    v.push_back(a);
  }
  sceIoDclose(d);
  std::sort(v.begin(), v.end(), [](const App& a, const App& b) { return strcasecmp(a.title.c_str(), b.title.c_str()) < 0; });
  return v;
}

static uint32_t hue(uint32_t seed, int alpha) {   // a soft colour per app, as ABGR
  const float h = zerog::space::unit(zerog::space::hash32(seed)) * 6.f; const int i = int(h); const float f = h - float(i);
  const float p = 0.35f, q = 0.35f + 0.65f * (1 - f), t = 0.35f + 0.65f * f; float r, g, b;
  switch (i % 6) { case 0: r = 1, g = t, b = p; break; case 1: r = q, g = 1, b = p; break; case 2: r = p, g = 1, b = t; break; case 3: r = p, g = q, b = 1; break; case 4: r = t, g = p, b = 1; break; default: r = 1, g = p, b = q; }
  return uint32_t(alpha) << 24 | uint32_t(b * 255) << 16 | uint32_t(g * 255) << 8 | uint32_t(r * 255);
}
static const uint32_t kMagenta = 0xFF7814C8u;   // ABGR: the same vintage magenta as the HUD

// ---- art loading -------------------------------------------------------------------------------------------------
// icon0 (128x128) is shrunk to a 48x48 "far" texture on the main thread; startup.png / bg0.png (large) decode on a worker thread.
static vita2d_texture* shrinkTo(vita2d_texture* src, int N) {
  vita2d_texture* dst = vita2d_create_empty_texture(unsigned(N), unsigned(N));
  if (!dst) return nullptr;
  const int w = vita2d_texture_get_width(src), h = vita2d_texture_get_height(src), sstr = vita2d_texture_get_stride(src) / 4, dstr = vita2d_texture_get_stride(dst) / 4;
  const uint8_t* sp = (const uint8_t*)vita2d_texture_get_datap(src); uint8_t* dp = (uint8_t*)vita2d_texture_get_datap(dst);
  for (int y = 0; y < N; ++y) for (int x = 0; x < N; ++x) {
    const int x0 = x * w / N, x1 = std::max(x0 + 1, (x + 1) * w / N), y0 = y * h / N, y1 = std::max(y0 + 1, (y + 1) * h / N);
    unsigned acc[4] = {0, 0, 0, 0}, cnt = 0;
    for (int yy = y0; yy < y1 && yy < h; ++yy) for (int xx = x0; xx < x1 && xx < w; ++xx) { const uint8_t* px = sp + (size_t(yy) * sstr + xx) * 4; for (int c = 0; c < 4; ++c) acc[c] += px[c]; ++cnt; }
    uint8_t* o = dp + (size_t(y) * dstr + x) * 4; for (int c = 0; c < 4; ++c) o[c] = uint8_t(cnt ? acc[c] / cnt : 0);
  }
  vita2d_texture_set_filters(dst, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
  return dst;
}

struct Job {                       // one slot: the worker decodes one large image at a time
  std::atomic<int> state{0};       // 0 idle, 1 queued, 2 working, 3 done
  int index = -1; char p1[112] = {0}, p2[112] = {0}; vita2d_texture* result = nullptr;
};
static Job g_job; static std::atomic<bool> g_run{true};
static int workerMain(SceSize, void*) {
  while (g_run.load()) {
    if (g_job.state.load() == 1) {
      g_job.state.store(2);
      vita2d_texture* t = vita2d_load_PNG_file(g_job.p1);
      if (!t && g_job.p2[0]) t = vita2d_load_PNG_file(g_job.p2);
      if (t) vita2d_texture_set_filters(t, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
      g_job.result = t; g_job.state.store(3);
    } else sceKernelDelayThread(3000);
  }
  return 0;
}

static void drawRing(float cx, float cy, float r, uint32_t col) {
  const int N = 28; float px = cx + r, py = cy;
  for (int i = 1; i <= N; ++i) { const float a = 6.2831853f * float(i) / float(N), x = cx + r * cosf(a), y = cy + r * sinf(a); vita2d_draw_line(px, py, x, y, col); px = x; py = y; }
}
// The art is drawn uncropped at its own aspect ratio, fitted inside the disc.
static void drawFitted(vita2d_texture* t, float cx, float cy, float r, int alpha) {
  const float w = float(vita2d_texture_get_width(t)), h = float(vita2d_texture_get_height(t)), s = (r * 2.f * 0.92f) / std::sqrt(w * w + h * h);
  vita2d_draw_texture_tint_scale(t, cx - w * s * 0.5f, cy - h * s * 0.5f, s, s, 0x00FFFFFFu | uint32_t(alpha) << 24);
}

int main() {
  vita2d_init(); vita2d_set_clear_color(0xFF080410);
  vita2d_pgf* font = vita2d_load_default_pgf();
  sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
  sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
  const std::vector<std::string> recentIds = readRecent();
  std::vector<App> apps = listApps(recentIds);
  std::vector<AppKey> keys; for (auto& a : apps) { AppKey k; k.seed = a.seed; k.letter = a.letter; k.recent = a.recent; keys.push_back(k); }
  Universe uni; uni.build(keys.empty() ? nullptr : keys.data(), int(keys.size()));
  Flight flight; flight.init(&uni);
  art::Cache cache; cache.init(int(apps.size()), 8u * 1024u * 1024u, 4);
  SceUID worker = sceKernelCreateThread("zerog_space_art", workerMain, 0x40, 0x10000, 0, 0, nullptr);
  if (worker >= 0) sceKernelStartThread(worker, 0, nullptr);

  std::vector<DrawPlanet> items; std::vector<zerog::space::Star> stars; std::vector<art::Request> loads, downs;
  uint32_t prev = 0; uint64_t t0 = sceKernelGetProcessTimeWide(), frame = 0;
  bool strip = false; int stripSel = 0; float quitHold = 0.f, dive = 0.f; int diveIndex = -1;
  int prevTouches = 0; float tx0 = 0, ty0 = 0, pinchD0 = 0;
  for (;;) {
    const uint64_t now = sceKernelGetProcessTimeWide(); float dt = float(now - t0) * 1e-6f; t0 = now; ++frame;
    SceCtrlData pad; memset(&pad, 0, sizeof pad); sceCtrlPeekBufferPositive(0, &pad, 1);
    const uint32_t pr = pad.buttons & ~prev; prev = pad.buttons;
    FlightInput in;
    auto stick = [](uint8_t v) { const float x = (float(v) - 128.f) / 128.f; return std::fabs(x) < 0.2f ? 0.f : (x > 0 ? (x - 0.2f) / 0.8f : (x + 0.2f) / 0.8f); };
    const auto& targets = uni.warpTargets();
    if (strip) {
      if (pr & (SCE_CTRL_RIGHT)) stripSel = std::min(stripSel + 1, int(targets.size()) - 1);
      if (pr & (SCE_CTRL_LEFT)) stripSel = std::max(stripSel - 1, 0);
      if (pr & (SCE_CTRL_SELECT | SCE_CTRL_CIRCLE)) strip = false;
      if ((pr & SCE_CTRL_CROSS) && !targets.empty()) { flight.warpTo(targets[size_t(stripSel)].planet); strip = false; }
    } else if (dive <= 0.f) {
      in.sx = stick(pad.lx); in.sy = -stick(pad.ly);
      // right stick: up/down = forward/back (analog throttle), left/right = shrink/grow; the buttons still work and add to it
      in.z = ((pad.buttons & SCE_CTRL_RTRIGGER) ? 1.f : 0.f) - ((pad.buttons & SCE_CTRL_LTRIGGER) ? 1.f : 0.f) - stick(pad.ry);
      in.shrink = ((pad.buttons & SCE_CTRL_SQUARE) ? 1.f : 0.f) - ((pad.buttons & SCE_CTRL_TRIANGLE) ? 1.f : 0.f) - stick(pad.rx);
      if (pr & SCE_CTRL_START) in.home = true;
      if ((pr & SCE_CTRL_SELECT) && !targets.empty()) strip = true;
      quitHold = (pad.buttons & SCE_CTRL_CIRCLE) ? quitHold + dt : 0.f;
      if (quitHold > 1.0f) break;
      SceTouchData td; memset(&td, 0, sizeof td); sceTouchPeek(SCE_TOUCH_PORT_FRONT, &td, 1);
      const int tc = td.reportNum;
      if (tc == 1 && prevTouches == 1) { in.dragX = (float(td.report[0].x) - tx0) / 1920.f; in.dragY = (float(td.report[0].y) - ty0) / 1088.f; }
      if (tc >= 2) { const float dx = float(td.report[0].x - td.report[1].x), dy = float(td.report[0].y - td.report[1].y), d = std::sqrt(dx * dx + dy * dy); if (prevTouches >= 2 && pinchD0 > 1.f && d > 1.f) in.pinch = -std::log(d / pinchD0); pinchD0 = d; }
      if (tc >= 1) { tx0 = float(td.report[0].x); ty0 = float(td.report[0].y); }
      prevTouches = tc;
    }
    if (dive > 0.f) { in.z = 1.f; dive += dt; }
    flight.step(dt, in);
    flight.project(960, 544, items, stars);

    if (!strip && dive <= 0.f && (pr & SCE_CTRL_CROSS)) for (const DrawPlanet& d : items) if (d.focused && d.reachable) { dive = 0.001f; diveIndex = d.index; }
    if (dive > 0.6f && diveIndex >= 0) {
      const App& a = apps[size_t(diveIndex)]; writeRecent(a.id, recentIds);
      char uri[64]; snprintf(uri, sizeof uri, "psgm:play?titleid=%s", a.id.c_str());
      sceAppMgrLaunchAppByUri(0xFFFFF, uri); sceKernelDelayThread(200000); break;
    }

    // ---- art levels ----
    cache.update(items.data(), int(items.size()), frame, loads, downs);
    bool needWait = !downs.empty() || g_job.state.load() == 3;
    if (needWait) vita2d_wait_rendering_done();
    for (const art::Request& r : downs) {
      App& a = apps[size_t(r.index)];
      if (r.level <= art::Icon && a.large) { vita2d_free_texture(a.large); a.large = nullptr; }
      if (r.level <= art::Far && a.icon) { vita2d_free_texture(a.icon); a.icon = nullptr; }
    }
    if (g_job.state.load() == 3) {   // a large image finished decoding
      const int i = g_job.index; vita2d_texture* t = g_job.result; g_job.result = nullptr;
      if (t && i >= 0) { if (apps[size_t(i)].large) vita2d_free_texture(apps[size_t(i)].large); apps[size_t(i)].large = t; cache.onLoaded(i, art::Large, size_t(vita2d_texture_get_width(t)) * size_t(vita2d_texture_get_height(t)) * 4u); }
      else cache.onFailed(i, art::Large);
      g_job.state.store(0);
    }
    const uint64_t budgetStart = sceKernelGetProcessTimeWide();
    for (const art::Request& r : loads) {
      if (sceKernelGetProcessTimeWide() - budgetStart > 4000) break;   // never spend more than ~4 ms per frame on decoding
      App& a = apps[size_t(r.index)]; char p[128];
      if (r.level == art::Far || r.level == art::Icon) {
        snprintf(p, sizeof p, "ux0:app/%s/sce_sys/icon0.png", a.id.c_str());
        vita2d_texture* t = vita2d_load_PNG_file(p);
        if (!t) { cache.onFailed(r.index, r.level); continue; }
        if (r.level == art::Far) { a.far = shrinkTo(t, 48); vita2d_free_texture(t); if (a.far) cache.onLoaded(r.index, art::Far, 48 * 48 * 4); else cache.onFailed(r.index, art::Far); }
        else { vita2d_texture_set_filters(t, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR); a.icon = t; cache.onLoaded(r.index, art::Icon, 128 * 128 * 4); }
      } else if (r.level == art::Large && g_job.state.load() == 0) {
        g_job.index = r.index;
        snprintf(g_job.p1, sizeof g_job.p1, "ux0:app/%s/sce_sys/livearea/contents/startup.png", a.id.c_str());
        snprintf(g_job.p2, sizeof g_job.p2, "ux0:app/%s/sce_sys/livearea/contents/bg0.png", a.id.c_str());
        g_job.state.store(1);
      }
    }

    // ---- draw ----
    vita2d_start_drawing(); vita2d_clear_screen();
    for (const auto& s : stars) { const int c = int(50 + 190 * s.bright); const uint32_t col = 0xFF000000u | uint32_t(c) << 16 | uint32_t(c) << 8 | uint32_t(c);
      if (s.len > 1.5f) vita2d_draw_line(s.sx, s.sy, s.sx - (s.sx - 480.f) * s.len * 0.04f, s.sy - (s.sy - 272.f) * s.len * 0.04f, col); else vita2d_draw_rectangle(s.sx, s.sy, s.bright > 0.7f ? 2.f : 1.f, s.bright > 0.7f ? 2.f : 1.f, col); }
    for (const DrawPlanet& d : items) {
      const App& a = apps[size_t(d.index)]; const int al = int(255 * d.alpha); const float r = d.sr;
      if (r < 1.6f) { vita2d_draw_rectangle(d.sx - 1, d.sy - 1, 2, 2, hue(a.seed, al)); continue; }
      if (r < 6.f) { vita2d_draw_fill_circle(d.sx, d.sy, r, hue(a.seed, int(al * 0.8f))); continue; }
      if (d.focused) vita2d_draw_fill_circle(d.sx, d.sy, r * 1.10f, (uint32_t(al * 0.55f) << 24) | (kMagenta & 0x00FFFFFFu));   // the planet in the reticle wakes up
      else vita2d_draw_fill_circle(d.sx, d.sy, r * 1.16f, hue(a.seed, int(al * 0.12f)));                                         // atmosphere
      vita2d_draw_fill_circle(d.sx, d.sy, r, hue(a.seed, int(al * 0.65f)));                                                       // glass rim
      vita2d_draw_fill_circle(d.sx, d.sy, r * 0.955f, (uint32_t(al) << 24) | 0x00140810u);                                       // body
      vita2d_texture* t = a.large ? a.large : (a.icon ? a.icon : a.far);
      if (t) drawFitted(t, d.sx, d.sy, r, al);
      else if (r > 16) { char ch[2] = {a.title.empty() ? '?' : a.title[0], 0}; vita2d_pgf_draw_text(font, int(d.sx - r * 0.15f), int(d.sy + r * 0.2f), 0xFFFFFFFF, std::max(1.f, r / 30.f), ch); }
      vita2d_draw_fill_circle(d.sx - r * 0.42f, d.sy - r * 0.46f, r * 0.10f, uint32_t(al * 0.33f) << 24 | 0x00FFFFFFu);          // sheen
      if (d.focused && dive <= 0.f && r > 14) vita2d_pgf_draw_text(font, int(d.sx - a.title.size() * 5.5f), int(std::min(d.sy + r * 1.2f + 24.f, 500.f)), 0xFFFFFFFF, 1.1f, a.title.c_str());
    }
    drawRing(480.f, 272.f, 14.f, 0x99FFFFFFu);
    if (apps.empty()) vita2d_pgf_draw_text(font, 330, 272, 0xFFFFFFFF, 1.2f, "No apps found in ux0:app");
    else {
      const Hud h = flight.hud(); char line[96]; snprintf(line, sizeof line, "size 1e%+.1f", h.scaleLog10);
      vita2d_pgf_draw_text(font, 830, 24, kMagenta, 0.9f, line);
      if (h.focus >= 0) { snprintf(line, sizeof line, "%.1f away", h.distance); vita2d_pgf_draw_text(font, 830, 46, 0x99FFFFFFu, 0.8f, line); }
      if (!strip) vita2d_pgf_draw_text(font, 16, 534, 0x99FFFFFFu, 0.7f, "left stick x/y   right stick fwd/back + size   R fwd  L back   square/triangle size   select warp   start home   cross launch   hold circle quit");
    }
    if (strip) {
      vita2d_draw_rectangle(0, 440, 960, 104, 0xCC140810u);
      for (size_t i = 0; i < targets.size(); ++i) {
        const float x = 40.f + 38.f * float(i); const bool sel = int(i) == stripSel;
        if (sel) vita2d_draw_rectangle(x - 6, 462, 30, 34, kMagenta);
        char ch[2] = {targets[i].label, 0}; vita2d_pgf_draw_text(font, int(x), 488, sel ? 0xFFFFFFFFu : 0xCCFFFFFFu, 1.2f, ch);
      }
      if (!targets.empty()) vita2d_pgf_draw_text(font, 40, 520, 0xCCFFFFFFu, 0.8f, targets[size_t(stripSel)].label == '*' ? "* = Recent    left/right choose    cross fly    circle close" : "left/right choose    cross fly    circle close");
    }
    if (dive > 0.f) vita2d_draw_rectangle(0, 0, 960, 544, uint32_t(255.f * std::min(1.f, dive / 0.6f)) << 24 | 0x00FFFFFFu);   // flash to white as the dive ends
    vita2d_end_drawing(); vita2d_swap_buffers();
  }
  g_run.store(false); if (worker >= 0) { sceKernelWaitThreadEnd(worker, nullptr, nullptr); sceKernelDeleteThread(worker); }
  vita2d_fini();
  sceKernelExitProcess(0);
  return 0;
}
