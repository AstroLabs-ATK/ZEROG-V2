// Tests for include/zerog/taicfg.h (Boot Doctor's config model)
#include <set>
#include <string>
#include "harness.h"
#include "zerog/taicfg.h"
using namespace zerog::taicfg;

static const char* kCfg =
    "# taiHEN config\r\n"
    "*KERNEL\r\n"
    "ur0:tai/henkaku.skprx\r\n"
    "ur0:tai/gone.skprx\r\n"
    "*main\r\n"
    "ur0:tai/henkaku.suprx\r\n"
    "\tux0:tai/qmr.suprx  \r\n"
    "ur0:tai/missing.suprx\r\n"
    "ur0:tai/dup.suprx\r\n"
    "UR0:tai/DUP.suprx\r\n"
    "ur0:tai/wrong.skprx\r\n"
    "*ALL\r\n"
    "ur0:tai/zghud.suprx\r\n"
    "*NPXS10015\r\n"
    "ur0:tai/henkaku.suprx";   // no final newline

static bool fakeExists(const std::string& p) {
  static const std::set<std::string> have = {"ur0:tai/henkaku.skprx", "ur0:tai/henkaku.suprx", "ux0:tai/qmr.suprx", "ur0:tai/dup.suprx",
                                             "UR0:tai/DUP.suprx", "ur0:tai/wrong.skprx", "ur0:tai/zghud.suprx"};
  return have.count(p) != 0;
}
static const Finding* find(const std::vector<Finding>& v, Kind k, const char* path) {
  for (const Finding& f : v) if (f.kind == k && f.path == path) return &f;
  return nullptr;
}

void run_taicfg() {
  {
    const std::string lf = "*KERNEL\nur0:tai/a.skprx\n*main\nur0:tai/b.suprx\n", none = "*main\nux0:tai/x.suprx";
    TRUE_("TC1", "taicfg", "CRLF, LF and no final newline all round-trip byte-for-byte",
          serialize(parse(kCfg)) == kCfg && serialize(parse(lf)) == lf && serialize(parse(none)) == none && serialize(parse("")) == "");
  }
  const Config c = parse(kCfg);
  const auto f = analyze(c, fakeExists);
  {
    const Finding* miss = find(f, MissingFile, "ur0:tai/missing.suprx"); const Finding* kmiss = find(f, MissingFile, "ur0:tai/gone.skprx");
    TRUE_("TC2", "taicfg", "missing user plugin is fixable; missing kernel plugin is reported but never fixable",
          miss && miss->fixable && miss->section == "main" && kmiss && !kmiss->fixable);
  }
  {
    const Finding* d = find(f, Duplicate, "UR0:tai/DUP.suprx"); const Finding* ux = find(f, OnUx0, "ux0:tai/qmr.suprx");
    const Finding* all = find(f, UserPluginInAll, "ur0:tai/zghud.suprx"); const Finding* ws = find(f, WrongSection, "ur0:tai/wrong.skprx");
    TRUE_("TC3", "taicfg", "duplicate (case-insensitive), plugin on ux0 (path trimmed), *ALL plugin (report only) and wrong section are found",
          d && d->fixable && d->line == 9 && ux && ux->fixable && all && !all->fixable && ws && !ws->fixable);
    bool henk = false; for (const Finding& x : f) if (isHenkaku(x.path)) henk = true;
    bool ordered = true; for (size_t i = 1; i < f.size(); ++i) if (int(f[i - 1].kind) > int(f[i].kind)) ordered = false;
    TRUE_("TC4", "taicfg", "henkaku lines are never judged, and findings are sorted most important first",
          !henk && ordered && !find(f, HenkakuMissing, "") && f.front().kind == WrongSection);
  }
  {
    Config c2 = c; std::string np; const Finding* miss = find(f, MissingFile, "ur0:tai/missing.suprx");
    const bool ok = miss && applyFix(c2, *miss, np);
    bool onlyThat = c2.lines.size() == c.lines.size();
    for (size_t i = 0; onlyThat && i < c.lines.size(); ++i) if (int(i) != miss->line && (c2.lines[i].text != c.lines[i].text || c2.lines[i].eol != c.lines[i].eol)) onlyThat = false;
    TRUE_("TC5", "taicfg", "a fix comments out exactly one line and changes no other byte; the eol is kept",
          ok && onlyThat && c2.lines[size_t(miss->line)].text == "# zerog-doctor: ur0:tai/missing.suprx" && c2.lines[size_t(miss->line)].eol == "\r\n" && np.empty());
    Config c3 = c; const Finding* ux = find(f, OnUx0, "ux0:tai/qmr.suprx");
    const bool ok3 = ux && applyFix(c3, *ux, np);
    TRUE_("TC5b", "taicfg", "moving to ur0 rewrites only the path and keeps the indentation and trailing spaces",
          ok3 && np == "ur0:tai/qmr.suprx" && c3.lines[size_t(ux->line)].text == "\tur0:tai/qmr.suprx  ");
    Config c4 = c; const Finding* all = find(f, UserPluginInAll, "ur0:tai/zghud.suprx"); const Finding* km = find(f, MissingFile, "ur0:tai/gone.skprx");
    Finding stale = *miss; stale.path = "ur0:tai/other.suprx";
    TRUE_("TC5c", "taicfg", "report-only findings, kernel lines and a stale finding are refused and change nothing",
          !applyFix(c4, *all, np) && !applyFix(c4, *km, np) && !applyFix(c4, stale, np) && serialize(c4) == kCfg);
    Config c5 = c; Finding twice = *miss; applyFix(c5, twice, np);
    TRUE_("TC5d", "taicfg", "applying the same fix twice does nothing the second time", !applyFix(c5, twice, np));
  }
  {
    const auto h = analyze(parse("*main\nux0:tai/henkaku.suprx\nux0:tai/henkaku.suprx\n"), [](const std::string&) { return false; });
    TRUE_("TC4b", "taicfg", "henkaku lines are left alone even when missing, duplicated or on ux0", h.empty());
  }
  TRUE_("TC6", "taicfg", "ux0:tai/config.txt wins when present, then ur0, else none",
        liveConfig(true, true) == 1 && liveConfig(true, false) == 1 && liveConfig(false, true) == 2 && liveConfig(false, false) == 0);
  {
    std::vector<std::string> names; const auto n = sectionCounts(c, names);
    TRUE_("TC7", "taicfg", "plugin count per section", names.size() == 4 && names[0] == "KERNEL" && n[0] == 2 && n[1] == 6 && n[2] == 1 && n[3] == 1);
    const auto nh = analyze(parse("*main\nur0:tai/x.suprx\n"), [](const std::string&) { return true; });
    TRUE_("TC7b", "taicfg", "a config without any henkaku line is flagged (report only)", !nh.empty() && nh.back().kind == HenkakuMissing && !nh.back().fixable);
  }
  {
    TRUE_("TC8", "taicfg", "kernel plugin is found under *KERNEL, any folder, any case",
          kernelPluginListed(parse("*KERNEL\nur0:tai/henkaku.skprx\nur0:tai/ZGFX_kernel.skprx\n*ALL\n"), "zgfx_kernel.skprx"));
    TRUE_("TC8b", "taicfg", "not found when absent, commented out, or only listed under another section",
          !kernelPluginListed(parse("*KERNEL\nur0:tai/henkaku.skprx\n"), "zgfx_kernel.skprx") &&
          !kernelPluginListed(parse("*KERNEL\n# ur0:tai/zgfx_kernel.skprx\n"), "zgfx_kernel.skprx") &&
          !kernelPluginListed(parse("*main\nur0:tai/zgfx_kernel.skprx\n"), "zgfx_kernel.skprx") &&
          !kernelPluginListed(parse("ur0:tai/zgfx_kernel.skprx\n"), "zgfx_kernel.skprx") &&
          !kernelPluginListed(parse(""), "zgfx_kernel.skprx"));
  }
}
