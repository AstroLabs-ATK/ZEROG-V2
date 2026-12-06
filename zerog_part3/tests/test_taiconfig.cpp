// Tests for include/zerog/taiconfig.h (text edits only; says nothing about whether taiHEN loads the result on a Vita).
#include "harness.h"
#include "zerog/taiconfig.h"
using namespace zerog;

static int countOf(const std::string& t, const std::string& needle) { int n = 0; for (size_t p = t.find(needle); p != std::string::npos; p = t.find(needle, p + 1)) ++n; return n; }
static const std::vector<tai::Entry> kEntries = {
  {"KERNEL", "ur0:tai/zgfx_kernel.skprx"}, {"ALL", "ur0:tai/zgfx_audio.suprx"}, {"main", "ur0:tai/zgfx_boot.suprx"}};

void run_taiconfig() {
  const std::string stock = "# stock\n*KERNEL\nur0:tai/henkaku.skprx\n*main\nur0:tai/henkaku.suprx\n*NPXS10015\nur0:tai/henkaku.suprx\n";
  { auto r = tai::install(stock, kEntries);
    TRUE_("TC1a", "taiconfig", "install adds all three plugins", r.added == 3 && r.already == 0);
    TRUE_("TC1b", "taiconfig", "kernel plugin lands under *KERNEL, user plugins under *ALL and *main", r.text.find("*KERNEL\nur0:tai/zgfx_kernel.skprx\nur0:tai/henkaku.skprx") != std::string::npos && r.text.find("*ALL\nur0:tai/zgfx_audio.suprx") != std::string::npos && r.text.find("*main\nur0:tai/zgfx_boot.suprx\nur0:tai/henkaku.suprx") != std::string::npos);
    TRUE_("TC1c", "taiconfig", "the user's existing lines and comment survive", r.text.find("# stock") == 0 && r.text.find("*NPXS10015\nur0:tai/henkaku.suprx") != std::string::npos);
    auto r2 = tai::install(r.text, kEntries);
    TRUE_("TC2a", "taiconfig", "installing twice changes nothing (idempotent)", r2.text == r.text && r2.added == 0 && r2.already == 3); }
  { // the mistake from the bug report: a user plugin listed under *KERNEL
    const std::string bad = "*KERNEL\nur0:tai/zgfx_kernel.skprx\nur0:tai/zgfx_audio.suprx\n";
    auto p = tai::problems(bad); TRUE_("TC3a", "taiconfig", "a .suprx under *KERNEL is reported as a problem", p.size() == 1 && p[0].find("zgfx_audio.suprx") != std::string::npos);
    auto r = tai::install(bad, kEntries);
    TRUE_("TC3b", "taiconfig", "...and install moves it to *ALL", r.moved == 1 && countOf(r.text, "zgfx_audio.suprx") == 1 && r.text.find("*ALL\nur0:tai/zgfx_audio.suprx") != std::string::npos);
    TRUE_("TC3c", "taiconfig", "...leaving no problems behind", tai::problems(r.text).empty());
    const std::string bad2 = "*ALL\nur0:tai/zgfx_kernel.skprx\n"; auto r2 = tai::install(bad2, {kEntries[0]});
    TRUE_("TC3d", "taiconfig", "a .skprx under *ALL is moved to *KERNEL", r2.moved == 1 && r2.text.find("*KERNEL\nur0:tai/zgfx_kernel.skprx") != std::string::npos && r2.text.find("*ALL\nur0:tai/zgfx_kernel.skprx") == std::string::npos); }
  { auto r = tai::install("", kEntries); TRUE_("TC4a", "taiconfig", "an empty file gets all three sections", r.added == 3 && r.text == "*KERNEL\nur0:tai/zgfx_kernel.skprx\n\n*ALL\nur0:tai/zgfx_audio.suprx\n\n*main\nur0:tai/zgfx_boot.suprx\n"); }
  { const std::string crlf = "*KERNEL\r\nur0:tai/henkaku.skprx\r\n"; auto r = tai::install(crlf, {kEntries[0]});
    TRUE_("TC5a", "taiconfig", "CRLF files stay CRLF", r.text == "*KERNEL\r\nur0:tai/zgfx_kernel.skprx\r\nur0:tai/henkaku.skprx\r\n"); }
  { const std::string noEol = "*KERNEL\nur0:tai/henkaku.skprx"; auto r = tai::install(noEol, kEntries); TRUE_("TC6a", "taiconfig", "a file without a final newline is handled", r.added == 3 && r.text.back() == '\n' && r.text.find("*ALL\n") != std::string::npos); }
  { auto in = tai::install(stock, kEntries); auto out = tai::uninstall(in.text, kEntries);
    TRUE_("TC7a", "taiconfig", "uninstall removes exactly our three lines", out.removed == 3 && out.text.find("zgfx_") == std::string::npos && out.text.find("ur0:tai/henkaku.skprx") != std::string::npos);
    auto again = tai::uninstall(out.text, kEntries); TRUE_("TC7b", "taiconfig", "uninstall twice is harmless", again.removed == 0 && again.text == out.text); }
  { const std::string other = "*ALL\nur0:tai/other.suprx\n"; auto r = tai::install(other, {kEntries[1]}); TRUE_("TC8a", "taiconfig", "an unrelated plugin in the same section is kept and ours is added", r.text == "*ALL\nur0:tai/zgfx_audio.suprx\nur0:tai/other.suprx\n"); }
  { const std::string at = "*ALL\nux0:tai/zgfx_audio.suprx\n"; auto r = tai::install(at, {kEntries[1]}); TRUE_("TC9a", "taiconfig", "the same file listed from a different drive is not duplicated", r.added == 0 && r.already == 1 && countOf(r.text, "zgfx_audio.suprx") == 1); }
}
