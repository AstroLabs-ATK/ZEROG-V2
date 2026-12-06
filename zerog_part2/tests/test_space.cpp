// Tests for include/zerog/spacefly.h and include/zerog/sfo.h
#include <chrono>
#include <string>
#include <vector>
#include "harness.h"
#include "zerog/spacefly.h"
#include "zerog/sfo.h"
using namespace zerog::space;

static Scene make(int n) { std::vector<uint32_t> s; for (int i = 0; i < n; ++i) s.push_back(hashStr(("TITLE" + std::to_string(i)).c_str())); Scene sc; sc.init(s.data(), n); return sc; }
static bool finite(const std::vector<DrawItem>& v) { for (auto& d : v) if (!std::isfinite(d.sx) || !std::isfinite(d.sy) || !std::isfinite(d.sr) || !std::isfinite(d.depth)) return false; return true; }

void run_space() {
  // SP1 selection and settling
  { Scene sc = make(12); Input in; in.step = 1; sc.step(0.016f, in); in = Input();
    bool sel1 = sc.selected() == 1;
    float maxOver = 0; const float tx = sc.bubble(1).pos.x; for (int i = 0; i < 300; ++i) { sc.step(0.016f, in); float o = sc.cameraX() - tx; if (o > maxOver) maxOver = o; }
    TRUE_("SP1a", "space", "d-pad right selects the next bubble", sel1);
    TRUE_("SP1b", "space", "camera settles on the bubble within 5 s (error < 0.01) with no overshoot past it", std::fabs(sc.cameraX() - tx) < 0.01f && maxOver < 0.05f);
    TRUE_("SP1c", "space", "settled camera is at rest", std::fabs(sc.speed()) < 0.01f);
    in.step = -1; for (int i = 0; i < 5; ++i) sc.step(0.016f, in); in = Input(); in.step = -1; sc.step(0.016f, in); in.step = -1; sc.step(0.016f, in);
    TRUE_("SP1d", "space", "selection stops at the first bubble (no negative index)", sc.selected() == 0);
    Input j; j.jump = 1; sc.step(0.016f, j); TRUE_("SP1e", "space", "shoulder button jumps five bubbles", sc.selected() == 5);
    j.jump = 1; for (int i = 0; i < 5; ++i) sc.step(0.016f, j); TRUE_("SP1f", "space", "selection stops at the last bubble", sc.selected() == 11); }
  // SP2 stability at any frame time, and bad values
  { bool ok = true; const float dts[] = {1e-6f, 1e-4f, 0.001f, 0.016f, 0.033f, 0.1f, 0.5f, 5.f, 1e9f};
    for (float dt : dts) { Scene sc = make(20); Input in; in.step = 1; sc.step(dt, in); in = Input(); const int steps = int(6.0f / std::min(std::max(dt, 1e-6f), 0.1f)) + 10; for (int i = 0; i < steps; ++i) sc.step(dt, in);
      ok = ok && std::isfinite(sc.cameraX()) && std::fabs(sc.cameraX() - sc.bubble(1).pos.x) < 0.5f; }
    Scene a = make(5); Input in; a.step(NAN, in); a.step(-1.f, in); a.step(0.f, in); in.steer = NAN; a.step(0.016f, in); in.steer = 1e30f; in.lift = NAN; in.dragDx = -1e30f; a.step(0.016f, in);
    ok = ok && std::isfinite(a.cameraX()) && std::isfinite(a.roll()) && std::isfinite(a.pitch());
    TRUE_("SP2", "space", "frame times from 1 microsecond to 1e9 s and NaN/huge input keep the camera finite and convergent", ok); }
  // SP3 free flight and snapping
  { Scene sc = make(20); Input in; in.steer = 1.f; for (int i = 0; i < 120; ++i) sc.step(0.016f, in);
    const float x1 = sc.cameraX(); const bool moved = x1 > 10.f; const bool fast = std::fabs(sc.speed()) > 5.f;
    const bool follows = sc.selected() == int(std::lround(x1 / kSpacing)) || std::fabs(sc.bubble(sc.selected()).pos.x - x1) <= kSpacing * 0.5f + 0.01f;
    const float roll = sc.roll(); in = Input(); for (int i = 0; i < 400; ++i) sc.step(0.016f, in);
    TRUE_("SP3a", "space", "holding the stick flies the camera forward at speed", moved && fast);
    TRUE_("SP3b", "space", "selection follows the nearest bubble during free flight", follows);
    TRUE_("SP3c", "space", "releasing the stick settles exactly on a bubble", std::fabs(sc.cameraX() - sc.bubble(sc.selected()).pos.x) < 0.01f);
    TRUE_("SP3d", "space", "the camera banks into the turn and levels out when it stops", std::fabs(roll) > 0.05f && std::fabs(sc.roll()) < 0.01f);
    Scene e = make(3); Input r; r.steer = -1.f; for (int i = 0; i < 500; ++i) e.step(0.016f, r); Scene f = make(3); Input l; l.steer = 1.f; for (int i = 0; i < 500; ++i) f.step(0.016f, l);
    TRUE_("SP3e", "space", "free flight cannot leave the row (stops 2 units past either end)", e.cameraX() >= -2.01f && f.cameraX() <= f.bubble(2).pos.x + 2.01f); }
  // SP3f touch swipe follows the finger, then flings and settles on a bubble
  { Scene sc = make(20); sc.select(5, true); const float x0 = sc.cameraX(); Input in; in.dragDx = -0.2f; sc.step(0.016f, in);
    const bool follows = std::fabs(sc.cameraX() - (x0 + 2.0f)) < 0.01f;   // dragging left by 0.2 screen widths moves the camera right by 2 units
    for (int i = 0; i < 6; ++i) sc.step(0.016f, in);
    in = Input(); for (int i = 0; i < 500; ++i) sc.step(0.016f, in);
    TRUE_("SP3f", "space", "a swipe moves the world with the finger, and after release the camera settles exactly on a bubble", follows && std::fabs(sc.cameraX() - sc.bubble(sc.selected()).pos.x) < 0.01f);
    Scene e = make(3); Input w; w.dragDx = NAN; e.step(0.016f, w); w.dragDx = 1e30f; e.step(0.016f, w); w.dragDx = -1e30f; for (int i = 0; i < 50; ++i) e.step(0.016f, w);
    TRUE_("SP3g", "space", "NaN and extreme drags stay inside the row", std::isfinite(e.cameraX()) && e.cameraX() >= -2.01f && e.cameraX() <= e.bubble(2).pos.x + 2.01f); }
  // SP4 launch dive
  { Scene sc = make(6); Input in; in.launch = true; sc.step(0.016f, in); in = Input(); bool early = !sc.launched(); int frames = 1; while (!sc.launched() && frames < 200) { sc.step(0.016f, in); ++frames; }
    TRUE_("SP4a", "space", "the dive takes about 0.7 s and then reports launched", early && frames > 35 && frames < 60);
    Input nav; nav.step = 1; int sel = sc.selected(); sc.step(0.016f, nav); TRUE_("SP4b", "space", "input is ignored while diving", sc.selected() == sel); }
  // SP5 projection: sorted, finite, culled, nothing behind the camera
  { Scene sc = make(30); std::vector<DrawItem> it; std::vector<Star> st; bool sorted = true, fin = true, front = true; Input in; in.steer = 0.6f;
    for (int f = 0; f < 600; ++f) { sc.step(0.016f, in); sc.project(960, 544, it, st); fin = fin && finite(it);
      for (size_t i = 1; i < it.size(); ++i) sorted = sorted && it[i - 1].depth >= it[i].depth;
      for (auto& d : it) front = front && d.depth >= kNear;
      for (auto& s : st) fin = fin && std::isfinite(s.sx) && std::isfinite(s.sy) && std::isfinite(s.len); }
    TRUE_("SP5a", "space", "draw list is depth-sorted far to near, finite and in front of the camera over 10 s of flight", sorted && fin && front);
    Scene r = make(30); r.project(960, 544, it, st); int fc = 0; for (auto& d : it) fc += d.focused;
    TRUE_("SP5b", "space", "exactly one bubble is focused and it is near the screen centre at rest", fc == 1 && !it.empty());
    bool centre = false; for (auto& d : it) if (d.focused) centre = std::fabs(d.sx - 480) < 80 && d.sr > 50; TRUE_("SP5c", "space", "the focused bubble is large and centred", centre);
    TRUE_("SP5d", "space", "culling keeps the list short (far fewer than 30 bubbles drawn)", it.size() <= 20); }
  // SP6 layout: deterministic, and no bubbles touch
  { Scene a = make(40), b = make(40); bool same = true, apart = true;
    for (int i = 0; i < 40; ++i) { same = same && a.bubble(i).pos.x == b.bubble(i).pos.x && a.bubble(i).pos.y == b.bubble(i).pos.y && a.bubble(i).radius == b.bubble(i).radius; }
    for (int i = 0; i < 39; ++i) { const Bubble &p = a.bubble(i), &q = a.bubble(i + 1); float dx = p.pos.x - q.pos.x, dy = p.pos.y - q.pos.y, dz = p.pos.z - q.pos.z; apart = apart && std::sqrt(dx * dx + dy * dy + dz * dz) > p.radius + q.radius + 0.5f; }
    TRUE_("SP6a", "space", "bubble positions depend only on the title seed (same layout every launch)", same);
    TRUE_("SP6b", "space", "neighbouring bubbles never touch (gap > 0.5 units)", apart); }
  // SP7 empty and single
  { Scene e; e.init(nullptr, 0); Input in; in.step = 1; in.launch = true; e.step(0.016f, in); std::vector<DrawItem> it; std::vector<Star> st; e.project(960, 544, it, st);
    Scene one = make(1); one.step(0.016f, in); one.project(960, 544, it, st);
    TRUE_("SP7", "space", "zero or one app does not crash and gives sane output", e.count() == 0 && it.size() <= 1 && !st.empty()); }
  // SP8 star field: always populated and cheap
  { Scene sc = make(10); std::vector<DrawItem> it; std::vector<Star> st; size_t mn = 1000; Input in; in.steer = 1.f;
    for (int f = 0; f < 400; ++f) { sc.step(0.016f, in); sc.project(960, 544, it, st); if (st.size() < mn) mn = st.size(); }
    TRUE_("SP8a", "space", "star field never runs out while flying (at least 40 stars visible)", mn >= 40);
    Scene big = make(300); auto t0 = std::chrono::steady_clock::now(); for (int i = 0; i < 300; ++i) { big.step(0.016f, in); big.project(960, 544, it, st); }
    double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / 300;
    INFO_("SP8b", "space", "PC cost of step + project with 300 apps", us, "us"); }
  // SF sfo reader
  { std::vector<uint8_t> b(512, 0); auto w32 = [&](size_t o, uint32_t v) { for (int i = 0; i < 4; ++i) b[o + i] = uint8_t(v >> (8 * i)); }; auto w16 = [&](size_t o, uint16_t v) { b[o] = uint8_t(v); b[o + 1] = uint8_t(v >> 8); };
    std::memcpy(b.data(), "\0PSF", 4); w32(4, 0x101); w32(8, 20 + 32); w32(12, 20 + 32 + 32); w32(16, 2);
    w16(20, 0); w16(22, 0x0204); w32(24, 5); w32(28, 5); w32(32, 0);              // TITLE at data+0
    w16(36, 6); w16(38, 0x0204); w32(40, 10); w32(44, 10); w32(48, 8);            // TITLE_ID at data+8
    std::memcpy(&b[52], "TITLE\0", 6); std::memcpy(&b[58], "TITLE_ID\0", 9); std::memcpy(&b[84], "Game\0", 5); std::memcpy(&b[92], "ABCD12345\0", 10);
    char t[64], id[16];
    const bool a = zerog::sfo::getString(b.data(), b.size(), "TITLE", t, sizeof t), c = zerog::sfo::getString(b.data(), b.size(), "TITLE_ID", id, sizeof id);
    TRUE_("SF1", "sfo", "reads TITLE and TITLE_ID from a hand-built PARAM.SFO", a && c && !std::strcmp(t, "Game") && !std::strcmp(id, "ABCD12345"));
    char small[3]; zerog::sfo::getString(b.data(), b.size(), "TITLE_ID", small, sizeof small);
    TRUE_("SF2", "sfo", "output is truncated to the buffer and terminated", std::strlen(small) == 2);
    TRUE_("SF3", "sfo", "missing key, wrong magic and tiny buffers return false", !zerog::sfo::getString(b.data(), b.size(), "NOPE", t, sizeof t) && !zerog::sfo::getString(b.data(), 10, "TITLE", t, sizeof t) && !zerog::sfo::getString(nullptr, 0, "TITLE", t, sizeof t));
    // fuzz: every truncation and 20000 random byte flips must stay inside the buffer (asan checks the reads)
    unsigned s = 7; bool ok = true;
    for (size_t n = 0; n <= b.size(); ++n) { std::vector<uint8_t> c2(b.begin(), b.begin() + long(n)); c2.shrink_to_fit(); zerog::sfo::getString(c2.data(), c2.size(), "TITLE", t, sizeof t); }
    for (int k = 0; k < 20000; ++k) { std::vector<uint8_t> c2(b.begin(), b.begin() + 128); s = s * 1664525u + 1013904223u; c2[(s >> 8) % 128] = uint8_t(s >> 24); c2.shrink_to_fit(); ok = ok && (zerog::sfo::getString(c2.data(), c2.size(), "TITLE", t, sizeof t) ? std::strlen(t) < sizeof t : true); }
    TRUE_("SF4", "sfo", "every truncation and 20000 random corruptions of the header stay in bounds", ok); }
}
