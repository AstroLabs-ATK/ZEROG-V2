// Tests for include/zerog/setuplogic.h against an in-memory file system (no Vita, no real drives).
#include <map>
#include <set>
#include "harness.h"
#include "zerog/setuplogic.h"
using namespace zerog;

struct FakeFs : setup::Fs {
  std::map<std::string, std::string> files; std::set<std::string> dirs; std::set<std::string> deniedPrefixes; int writes = 0;
  bool denied(const std::string& p) const { for (const auto& d : deniedPrefixes) if (p.compare(0, d.size(), d) == 0) return true; return false; }
  bool exists(const std::string& p) override { return files.count(p) || dirs.count(p); }
  bool read(const std::string& p, std::string& o) override { auto it = files.find(p); if (it == files.end()) return false; o = it->second; return true; }
  int write(const std::string& p, const std::string& d) override { if (denied(p)) return int(0x80010013); ++writes; files[p] = d; return 0; }
  int mkdir(const std::string& p) override { if (denied(p)) return int(0x80010013); dirs.insert(p); return 0; }
  int rename(const std::string& a, const std::string& b) override { auto it = files.find(a); if (it == files.end()) return -1; files[b] = it->second; files.erase(it); return 0; }
  int remove(const std::string& p) override { files.erase(p); return 0; }
};
static FakeFs fresh(bool ur0Tai, bool withConfig = true) {
  FakeFs f; f.dirs.insert("ux0:data/zerog_pack"); f.dirs.insert("ur0:");
  for (const char* n : {"zgfx_kernel.skprx", "zgfx_audio.suprx", "zgfx_boot.suprx", "zghud.suprx"}) f.files[std::string("ux0:data/zerog_pack/") + n] = std::string("BIN:") + n;
  if (ur0Tai) f.dirs.insert("ur0:tai");
  if (withConfig) { f.dirs.insert("ur0:tai"); f.files["ur0:tai/config.txt"] = "*KERNEL\nur0:tai/henkaku.skprx\n*main\nur0:tai/henkaku.suprx\n"; }
  return f;
}

void run_setuplogic() {
  { FakeFs f = fresh(true); auto r = setup::install(f);
    TRUE_("SL1a", "setup", "install succeeds on a normal Enso layout (ur0:tai/config.txt, no ux0:tai)", r.ok);
    TRUE_("SL1b", "setup", "plugin files are copied into ur0:tai", f.files["ur0:tai/zgfx_audio.suprx"] == "BIN:zgfx_audio.suprx" && f.files["ur0:tai/zgfx_kernel.skprx"] == "BIN:zgfx_kernel.skprx");
    const std::string c = f.files["ur0:tai/config.txt"];
    TRUE_("SL1c", "setup", "config.txt: kernel plugin under *KERNEL, audio hook and HUD under *ALL, boot plugin under *main, HENkaku lines kept",
          c.find("*KERNEL\nur0:tai/zgfx_kernel.skprx\nur0:tai/henkaku.skprx") != std::string::npos && c.find("*ALL\n") != std::string::npos && c.find("ur0:tai/zgfx_audio.suprx") != std::string::npos && c.find("ur0:tai/zghud.suprx") != std::string::npos && c.find("*main\nur0:tai/zgfx_boot.suprx\nur0:tai/henkaku.suprx") != std::string::npos);
    TRUE_("SL1d", "setup", "a backup of the original config.txt is saved once", f.files["ur0:tai/config.txt.zerog-backup"] == "*KERNEL\nur0:tai/henkaku.skprx\n*main\nur0:tai/henkaku.suprx\n");
    TRUE_("SL1e", "setup", "no temp files are left behind", !f.exists("ur0:tai/config.txt.zerog-new"));
    auto r2 = setup::install(f); const std::string c2 = f.files["ur0:tai/config.txt"];
    TRUE_("SL2a", "setup", "running install again changes nothing", r2.ok && c2 == c && f.files["ur0:tai/config.txt.zerog-backup"] == "*KERNEL\nur0:tai/henkaku.skprx\n*main\nur0:tai/henkaku.suprx\n"); }
  { FakeFs f = fresh(false); f.dirs.erase("ur0:tai"); auto r = setup::install(f); TRUE_("SL3a", "setup", "a missing ur0:tai folder is created", r.ok && f.dirs.count("ur0:tai") == 1 && f.files.count("ur0:tai/zgfx_audio.suprx") == 1); }
  { FakeFs f = fresh(false, false); auto r = setup::install(f); TRUE_("SL4a", "setup", "no config.txt anywhere: stops and changes nothing (never invents one)", !r.ok && f.files.count("ur0:tai/config.txt") == 0 && f.files.count("ur0:tai/zgfx_kernel.skprx") == 0); }
  { FakeFs f = fresh(true); f.deniedPrefixes.insert("ur0:tai/zgfx_"); auto r = setup::install(f);
    TRUE_("SL5a", "setup", "ur0: write refused: stops with a message and leaves config.txt exactly as it was", !r.ok && f.files["ur0:tai/config.txt"] == "*KERNEL\nur0:tai/henkaku.skprx\n*main\nur0:tai/henkaku.suprx\n");
    bool hint = false; for (const auto& l : r.lines) if (l.find("FAILED copying") != std::string::npos) hint = true; TRUE_("SL5b", "setup", "...and says which file failed", hint); }
  { FakeFs f = fresh(false); f.dirs.erase("ur0:tai"); f.deniedPrefixes.insert("ur0:tai"); auto r = setup::install(f); bool unsafe = false; for (const auto& l : r.lines) if (l.find("unsafe homebrew") != std::string::npos) unsafe = true;
    TRUE_("SL6a", "setup", "cannot create ur0:tai: stops and points at the 'unsafe homebrew' setting", !r.ok && unsafe); }
  { FakeFs f = fresh(true); f.files["ux0:tai/config.txt"] = "*KERNEL\n"; f.dirs.insert("ux0:tai"); auto r = setup::install(f);
    TRUE_("SL7a", "setup", "when ux0:tai/config.txt also exists, both configs get the lines", r.ok && f.files["ux0:tai/config.txt"].find("zgfx_kernel.skprx") != std::string::npos && f.files["ur0:tai/config.txt"].find("zgfx_kernel.skprx") != std::string::npos); }
  { FakeFs f = fresh(true); f.files["ur0:tai/config.txt"] = "*KERNEL\nur0:tai/zgfx_kernel.skprx\nur0:tai/zgfx_audio.suprx\n"; auto chk = setup::check(f); bool prob = false; for (const auto& l : chk.lines) if (l.find("PROBLEM") != std::string::npos) prob = true;
    TRUE_("SL8a", "setup", "check reports the earlier mistake (a .suprx under *KERNEL)", prob);
    auto r = setup::install(f); TRUE_("SL8b", "setup", "install repairs it and the check is clean afterwards", r.ok && tai::problems(f.files["ur0:tai/config.txt"]).empty()); }
  { FakeFs f = fresh(true); for (auto it = f.files.begin(); it != f.files.end();) it = (it->first.find("zgfx_kernel") != std::string::npos) ? f.files.erase(it) : std::next(it);
    auto r = setup::install(f); TRUE_("SL9a", "setup", "pack without the kernel mailbox: stops, nothing copied", !r.ok && f.files.count("ur0:tai/zgfx_audio.suprx") == 0); }
  { FakeFs f = fresh(true); setup::install(f); auto u = setup::uninstall(f);
    TRUE_("SL10a", "setup", "uninstall removes our lines and keeps HENkaku's", u.ok && f.files["ur0:tai/config.txt"].find("zgfx_") == std::string::npos && f.files["ur0:tai/config.txt"].find("henkaku.skprx") != std::string::npos);
    setup::install(f); auto z = setup::undo(f); TRUE_("SL10b", "setup", "undo puts the original config.txt back", z.ok && f.files["ur0:tai/config.txt"] == "*KERNEL\nur0:tai/henkaku.skprx\n*main\nur0:tai/henkaku.suprx\n"); }
  { FakeFs f = fresh(true); f.files["ux0:data/zerog_pack/psvita_usb_audio_midi.skprx"] = "BIN:usbk"; f.files["ux0:data/zerog_pack/psvita_usb_audio_midi_client.suprx"] = "BIN:usbc";
    auto r = setup::install(f); const std::string c = f.files["ur0:tai/config.txt"];
    TRUE_("SL11a", "setup", "USB kernel module is copied and listed under *KERNEL", r.ok && f.files["ur0:tai/psvita_usb_audio_midi.skprx"] == "BIN:usbk" && c.find("*KERNEL\nur0:tai/psvita_usb_audio_midi.skprx") != std::string::npos);
    TRUE_("SL11b", "setup", "USB client module is copied to ur0:tai but never written into config.txt", f.files["ur0:tai/psvita_usb_audio_midi_client.suprx"] == "BIN:usbc" && c.find("midi_client") == std::string::npos);
    auto u = setup::uninstall(f);
    TRUE_("SL11c", "setup", "remove-lines takes the USB kernel line out and leaves the other lines", u.ok && f.files["ur0:tai/config.txt"].find("psvita_usb") == std::string::npos && f.files["ur0:tai/config.txt"].find("henkaku.skprx") != std::string::npos); }
}
