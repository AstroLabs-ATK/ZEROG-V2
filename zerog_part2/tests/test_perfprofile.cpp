// Tests for include/zerog/perfprofile.h
#include <string>
#include <vector>
#include "harness.h"
#include "zerog/perfprofile.h"
using namespace zerog::perf;

// A profile exactly as PSVshell's source would write it with 4-byte enums (40 bytes) or 1-byte enums (28 bytes).
static std::vector<uint8_t> fake(bool wide, const bool m[4], const int f[4]) {
  std::vector<uint8_t> b(wide ? 40 : 28, 0); std::memcpy(b.data(), "PSVS0100", 8);
  for (int i = 0; i < 4; ++i) { if (wide) wrLe(&b[8 + 4 * i], m[i]); else b[8 + i] = m[i]; wrLe(&b[(wide ? 24 : 12) + 4 * i], uint32_t(f[i])); }
  return b;
}

void run_perfprofile() {
  const bool m[4] = {true, false, true, false}; const int f[4] = {444, 111, 222, 111};
  for (int wide = 0; wide < 2; ++wide) {
    const auto b = fake(wide, m, f); Profile p; Template t;
    TRUE_(wide ? "PP1a" : "PP1b", "perfprofile", wide ? "decode a 40-byte profile (4-byte enums)" : "decode a 28-byte profile (1-byte enums)",
          decode(b.data(), b.size(), p, t) && t.layout == (wide ? LayoutInt32 : LayoutByte) && p.manual[0] && p.mhz[0] == 444 && !p.manual[1] && p.manual[2] && std::memcmp(t.ver, "PSVS0100", 8) == 0);
    uint8_t out[64]; const size_t n = encode(p, t, out, sizeof out);
    TRUE_(wide ? "PP2a" : "PP2b", "perfprofile", "encode gives the same bytes back in the same layout", n == b.size() && std::memcmp(out, b.data(), n) == 0);
  }
  { Profile p; Template t; const auto good = fake(true, m, f); std::vector<uint8_t> shortb(good.begin(), good.begin() + 39), badTag = good, badMode = good, badStep = good, big = good; big.push_back(0);
    badTag[0] = 'X'; wrLe(&badMode[8], 2); wrLe(&badStep[24], 450);
    TRUE_("PP3", "perfprofile", "wrong size, tag, mode or an off-step manual clock are all refused", !decode(shortb.data(), shortb.size(), p, t) && !decode(big.data(), big.size(), p, t) && !decode(badTag.data(), badTag.size(), p, t) && !decode(badMode.data(), badMode.size(), p, t) && !decode(badStep.data(), badStep.size(), p, t) && !decode(nullptr, 40, p, t)); }
  { Template none; uint8_t out[64]; Profile p = preset(PresetMax);
    TRUE_("PP4", "perfprofile", "nothing is written without a layout learned from a real profile; an invalid clock is refused", encode(p, none, out, sizeof out) == 0);
    Template t; t.layout = LayoutInt32; std::memcpy(t.ver, "PSVS0100", 8); Profile bad = p; bad.mhz[Cpu] = 501; uint8_t small[8];
    TRUE_("PP4b", "perfprofile", "501 MHz and a too-small buffer are both refused", encode(bad, t, out, sizeof out) == 0 && encode(p, t, small, sizeof small) == 0); }
  { bool ok = true; for (int i = 0; i < PresetCount; ++i) { const Profile p = preset(i); for (int d = 0; d < DevCount; ++d) if (p.manual[d] && !validStep(d, p.mhz[d])) ok = false; }
    TRUE_("PP5", "perfprofile", "every preset uses only clocks PSVshell offers", ok);
    TRUE_("PP5b", "perfprofile", "only Max goes beyond the official 444 MHz, stock changes nothing", beyondOfficial(preset(PresetMax)) && !beyondOfficial(preset(PresetBalanced)) && !beyondOfficial(preset(PresetStock)) && !preset(PresetStock).manual[Cpu]); }
  TRUE_("PP6", "perfprofile", "stepMhz walks the list, clamps at both ends and snaps off-step values",
        stepMhz(Cpu, 444, 1) == 500 && stepMhz(Cpu, 500, 1) == 500 && stepMhz(Cpu, 41, -1) == 41 && stepMhz(Cpu, 333, -1) == 222 && stepMhz(Gpu, 100, 1) == 166 && stepMhz(Xbar, 111, 1) == 166 && stepMhz(9, 5, 1) == 5);
  TRUE_("PP7", "perfprofile", "judge: a real 333->500 gain, a clock that did nothing, a slowdown, a partial gain",
        judge(100, 148, 333, 500) == VerdictAsExpected && judge(100, 101, 333, 500) == VerdictNotApplied && judge(100, 80, 333, 500) == VerdictSlower && judge(100, 130, 333, 500) == VerdictPartial && judge(0, 5, 333, 500) == VerdictNoBaseline && judge(100, 100, 333, 333) == VerdictAsExpected && judge(100, 75, 333, 222) == VerdictAsExpected);
  TRUE_("PP7b", "perfprofile", "temperature limits: 49.9 ok, 50 warns, 55 stops", !tempWarn(4999) && tempWarn(5000) && !tempStop(5499) && tempStop(5500));
  { Trial t; t.phase = Trial::Running; t.base = 1234.5; t.score = 0; t.baseMhz = 333; t.trialMhz = 500; t.asked = preset(PresetMax); Trial u; const std::string s = serialize(t);
    TRUE_("PP8", "perfprofile", "trial state survives a write and read", parse(s, u) && u.phase == Trial::Running && u.baseMhz == 333 && u.asked.mhz[Cpu] == 500 && u.asked.manual[Gpu]);
    { Trial a; a.phase = Trial::Armed; Trial b2; TRUE_("PP8c", "perfprofile", "the Armed phase round-trips and is not the same as Running", parse(serialize(a), b2) && b2.phase == Trial::Armed && b2.phase != Trial::Running); }
    TRUE_("PP8b", "perfprofile", "garbage, a bad phase and an off-step clock are refused", !parse("", u) && !parse("ZGPERF1 9 0 0 0 0 0 0 0 0 0 0 0 0 0 0", u) && !parse("hello", u) && !parse("ZGPERF1 1 0 0 0 0 1 450 0 0 0 0 0 0 0 0", u)); }

  // VitaGrafix block
  GameCfg g; g.ib = true; g.ibRes = scaleRes(3); g.fps = 30; std::string out;
  const std::string user = "[MAIN]\nOSD=1\n\n# my own game\n[PCSE00120]\nIB=1280x720\n";
  TRUE_("PP9", "perfprofile", "the block is appended with valid lines and the user's text is kept",
        mergeConfig(user, "PCSE00001", g, out) && out.compare(0, user.size(), user) == 0 && out.find("# zerog-perf begin PCSE00001\n[PCSE00001]\nIB=1200x680\nFPS=30\n# zerog-perf end PCSE00001\n") != std::string::npos);
  { GameCfg g2 = g; g2.ibRes = scaleRes(4); g2.fb = true; g2.fbRes = scaleRes(2); std::string again;
    TRUE_("PP10", "perfprofile", "applying again replaces the block and does not duplicate it", mergeConfig(out, "PCSE00001", g2, again) && again.find("IB=1440x816") != std::string::npos && again.find("IB=1200x680") == std::string::npos && again.find("FB=960x544") != std::string::npos && again.find("zerog-perf begin") == again.rfind("zerog-perf begin"));
    std::string removed; GameCfg none;
    TRUE_("PP11", "perfprofile", "an empty config removes the block and leaves exactly the user's text", mergeConfig(again, "PCSE00001", none, removed) && removed == user);
    const GameCfg r = readConfig(again, "PCSE00001");
    TRUE_("PP12", "perfprofile", "readConfig returns what was written", r.ib && r.ibRes.w == 1440 && r.ibRes.h == 816 && r.fb && r.fbRes.w == 960 && r.fps == 30 && !readConfig(user, "PCSE00001").ib); }
  { GameCfg bad = g; std::string keepOut = "unchanged"; bad.ibRes = {1281, 720}; GameCfg bad2 = g; bad2.fps = 45; GameCfg bad3 = g; bad3.ibRes = {99999, 720};
    TRUE_("PP13", "perfprofile", "odd/oversized resolutions, a bad FPS and a bad title id are refused without touching the output",
          !mergeConfig(user, "PCSE00001", bad, keepOut) && !mergeConfig(user, "PCSE00001", bad2, keepOut) && !mergeConfig(user, "PCSE00001", bad3, keepOut) && !mergeConfig(user, "pcse00001", g, keepOut) && !mergeConfig(user, "PCSE0001", g, keepOut) && keepOut == "unchanged"); }
  { const std::string broken = "# zerog-perf begin PCSE00001\n[PCSE00001]\nIB=960x544\n"; std::string o = "unchanged";
    TRUE_("PP14", "perfprofile", "a begin marker with no end marker is refused rather than guessed at", !mergeConfig(broken, "PCSE00001", g, o) && o == "unchanged");
    std::string crlf; const std::string w = "# zerog-perf begin PCSE00001\r\n[PCSE00001]\r\nFPS=20\r\n# zerog-perf end PCSE00001\r\nrest\r\n";
    TRUE_("PP14b", "perfprofile", "a block with Windows line ends is still found and replaced", mergeConfig(w, "PCSE00001", g, crlf) && crlf.find("FPS=20") == std::string::npos && crlf.find("rest") != std::string::npos); }
  { const std::string dup = "# zerog-perf end PCSE00001\n# zerog-perf begin PCSE00001\n[PCSE00001]\nFPS=20\n# zerog-perf end PCSE00001\nkeep\n# zerog-perf begin PCSE00001\n[PCSE00001]\nFPS=60\n# zerog-perf end PCSE00001\n"; std::string o2, o3; GameCfg none;
    TRUE_("PP14c", "perfprofile", "a stray end marker is ignored and duplicate blocks are all replaced by one", mergeConfig(dup, "PCSE00001", g, o2) && o2.find("FPS=20") == std::string::npos && o2.find("FPS=60") == std::string::npos && o2.find("keep") != std::string::npos && o2.find("zerog-perf begin") == o2.rfind("zerog-perf begin") && readConfig(dup, "PCSE00001").fps == 20 && mergeConfig(dup, "PCSE00001", none, o3) && o3.find("begin") == std::string::npos && o3.find("keep") != std::string::npos && o3.find("FPS") == std::string::npos); }
  { const std::string list = "# Killzone\n[PCSF00007, eboot.bin, 0x17143672] # [EU]\n[PCSA00015, eboot.bin, 0xA6FBB425] # [US]\n@IB\n0:0x2941F8 012C r\n\n# Other\n[PCSE00120, eboot.bin, 0xB8EBED65]\n@FB\n@FPS\n1:0x10 fl32(ib_w)\n";
    TRUE_("PP15", "perfprofile", "patch features are read per title, and headers that share a body share its features",
          patchFeatures(list, "PCSF00007") == 2 && patchFeatures(list, "PCSA00015") == 2 && patchFeatures(list, "PCSE00120") == (1 | 4) && patchFeatures(list, "PCSB00001") == 0 && patchFeatures(list, "bad") == 0 && patchFeatures("", "PCSE00120") == 0); }
  { Res a = scaleRes(-5), b = scaleRes(99); TRUE_("PP16", "perfprofile", "the scale ladder is clamped and every step is a valid resolution", a.w == 480 && b.w == 1920 && validRes(scaleRes(0)) && validRes(scaleRes(5)) && scaleRes(2).w == 960 && scaleRes(2).h == 544); }
}
