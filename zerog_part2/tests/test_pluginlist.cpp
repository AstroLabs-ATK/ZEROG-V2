// Tests for include/zerog/pluginlist.h
#include "harness.h"
#include "zerog/pluginlist.h"
using namespace zerog::plugins; namespace tc = zerog::taicfg;
static const char* kCfg = "# my config\r\n*KERNEL\r\nur0:tai/henkaku.skprx\r\nur0:tai/storagemgr.skprx\r\nur0:tai/psvshell.skprx\r\n*ALL\r\nur0:tai/zghud.suprx\r\nur0:tai/VitaGrafix.suprx\r\n# ur0:tai/old.suprx\r\n*main\r\nur0:tai/zgfx_boot.suprx\r\nur0:tai/henkaku.suprx\r\n*NPXS10015\r\nur0:tai/unknown_thing.suprx\r\n";
void run_pluginlist() {
  tc::Config c = tc::parse(kCfg); auto inv = inventory(c);
  auto find = [&](const std::string& b) -> const Item* { for (const Item& it : inv) if (it.base == b) return &it; return nullptr; };
  TRUE_("PL1", "plugins", "inventory lists every plugin line with its section, in file order", inv.size() == 9 && inv[0].section == "KERNEL" && find("zghud.suprx") && find("zghud.suprx")->section == "ALL" && find("unknown_thing.suprx")->section == "NPXS10015");
  TRUE_("PL2", "plugins", "kernel and henkaku lines are locked, user plugins are not", find("storagemgr.skprx")->locked && find("psvshell.skprx")->locked && find("henkaku.suprx")->locked && find("henkaku.skprx")->locked && !find("zghud.suprx")->locked && !find("vitagrafix.suprx")->locked);
  TRUE_("PL3", "plugins", "known plugins are recognised by file name in any letter case; unknown ones have no description", find("vitagrafix.suprx")->info && std::string(find("vitagrafix.suprx")->info->name) == "VitaGrafix" && find("unknown_thing.suprx")->info == nullptr);
  TRUE_("PL4", "plugins", "a plugin the user commented out is shown as off and locked; an ordinary comment is not a plugin", find("old.suprx") && !find("old.suprx")->on && find("old.suprx")->locked);
  { tc::Config d = c; auto it = *find("zghud.suprx"); const bool off = setOn(d, it, false); auto inv2 = inventory(d);
    const Item* n = nullptr; for (const Item& x : inv2) if (x.base == "zghud.suprx") n = &x;
    TRUE_("PL5", "plugins", "switching a plugin off keeps the line, marks it, and the inventory shows it off", off && n && !n->on && n->offByUs && !n->locked && d.lines[size_t(it.line)].text == std::string(kOffTag) + "ur0:tai/zghud.suprx");
    const bool on = setOn(d, *n, true);
    TRUE_("PL6", "plugins", "switching it back on restores the file byte for byte, including CRLF line ends", on && tc::serialize(d) == std::string(kCfg)); }
  { tc::Config d = c; bool any = false; for (const char* b : {"storagemgr.skprx", "psvshell.skprx", "henkaku.suprx", "old.suprx"}) any = any || setOn(d, *find(b), false) || setOn(d, *find(b), true);
    TRUE_("PL7", "plugins", "locked lines can never be switched, either way", !any && tc::serialize(d) == std::string(kCfg)); }
  { tc::Config d = c; const Item it = *find("zghud.suprx"); TRUE_("PL8", "plugins", "turning on a line that is already on, or off one already off, changes nothing", !setOn(d, it, true) && tc::serialize(d) == std::string(kCfg) && setOn(d, it, false) && !setOn(d, [&] { Item o = it; o.on = false; return o; }(), false)); }
  { Profile clean{"Clean", {}}; tc::Config d = c; const int n = apply(d, clean); auto inv2 = inventory(d); int stillOn = 0, lockedOn = 0; for (const Item& x : inv2) { if (!x.locked && x.on) ++stillOn; if (x.locked && x.base != "old.suprx") ++lockedOn; }
    TRUE_("PL9", "plugins", "an empty profile switches every switchable plugin off (4) and leaves the locked ones alone", n == 4 && stillOn == 0 && lockedOn == 4); }
  { Profile gaming{"Gaming", {"zghud.suprx", "vitagrafix.suprx"}}; tc::Config d = c; apply(d, Profile{"Clean", {}}); const int n = apply(d, gaming); auto inv2 = inventory(d); std::vector<std::string> on = onSet(inv2); std::sort(on.begin(), on.end());
    TRUE_("PL10", "plugins", "applying a profile after Clean turns exactly its plugins on", n == 2 && on.size() == 2 && on[0] == "vitagrafix.suprx" && on[1] == "zghud.suprx"); }
  { tc::Config d = c; Profile p{"All", onSet(inv)}; const int n = apply(d, p);
    TRUE_("PL11", "plugins", "applying the current set to the current config changes nothing", n == 0 && tc::serialize(d) == std::string(kCfg)); }
  { std::vector<Profile> ps = {{"Clean", {}}, {"Gaming", {"zghud.suprx", "vitagrafix.suprx"}}}; const std::string s = serializeProfiles(ps); auto back = parseProfiles(s);
    TRUE_("PL12", "plugins", "profiles survive a save and load", back.size() == 2 && back[0].name == "Clean" && back[0].on.empty() && back[1].on.size() == 2 && back[1].on[1] == "vitagrafix.suprx"); }
  { std::string junk = "[ok]\nzghud.suprx\n../../etc/x\nur0:tai/a.suprx\n[]\n[" + std::string(80, 'N') + "]\nb.suprx\n"; for (int i = 0; i < 20; ++i) junk += "[p" + std::to_string(i) + "]\n";
    auto ps = parseProfiles(junk);
    TRUE_("PL13", "plugins", "bad lines (paths, empty names) are dropped, long names cut to 24, at most 8 profiles", ps.size() == 8 && ps[0].on.size() == 1 && ps[1].name.size() == 24 && ps[1].on.size() == 1); }
  { tc::Config e = tc::parse(""); TRUE_("PL14", "plugins", "an empty config gives an empty inventory and applying a profile does nothing", inventory(e).empty() && apply(e, Profile{"x", {"a.suprx"}}) == 0); }
  { bool ok = true; unsigned s = 5; for (int k = 0; k < 300; ++k) { tc::Config d = c; Profile p; s = s * 1664525u + 1013904223u; if (s & 1) p.on.push_back("zghud.suprx"); if (s & 2) p.on.push_back("vitagrafix.suprx"); if (s & 4) p.on.push_back("zgfx_boot.suprx"); if (s & 8) p.on.push_back("unknown_thing.suprx");
      apply(d, p); apply(d, p); auto inv2 = inventory(d); for (const Item& x : inv2) if (x.locked) { const Item* o = nullptr; for (const Item& y : inv) if (y.line == x.line) o = &y; ok = ok && o && d.lines[size_t(x.line)].text == c.lines[size_t(x.line)].text; }
      ok = ok && inv2.size() == inv.size(); }
    TRUE_("PL15", "plugins", "300 random profiles applied twice never alter a locked line or lose a line", ok); }
}
