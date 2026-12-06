// Plugin inventory and profiles for ZERO-G PLUGINS. Works on the parsed taiHEN config (taicfg.h). Platform-free, tested on the PC.
// Safety rules: kernel plugins (*KERNEL section or .skprx) and anything named henkaku* are LOCKED and never switched; only .suprx lines
// in other sections can be turned off. "Off" means the line is kept and prefixed with a marker comment, so it can be turned back on exactly.
#pragma once
#include <algorithm>
#include <string>
#include <vector>
#include "taicfg.h"

namespace zerog {
namespace plugins {

constexpr const char* kOffTag = "# zerog-off: ";

struct Known { const char* file; const char* name; const char* what; };
// Recognised by FILE NAME only: a plugin with the same name from somewhere else would be described the same way.
inline const Known* known(const std::string& baseLower) {
  static const Known k[] = {
    {"henkaku.skprx", "HENkaku", "the exploit loader. Never touched"}, {"henkaku.suprx", "HENkaku", "the exploit loader. Never touched"},
    {"gamesd.skprx", "SD2Vita (gamesd)", "maps the SD card in the game-card slot as ux0:"}, {"storagemgr.skprx", "StorageMgr", "maps external storage (SD2Vita and memory cards)"},
    {"psvshell.skprx", "PSVshell", "overlay with FPS, clocks and profiles (SELECT + UP). ZERO-G PERF writes its profiles"},
    {"vitagrafix.suprx", "VitaGrafix", "per-game resolution and frame-rate patches. ZERO-G PERF writes its config"},
    {"ioplus.skprx", "ioPlus", "lets apps access more of the file system"}, {"kubridge.skprx", "kubridge", "kernel helper used by ported games and emulators"},
    {"nonpdrm.skprx", "NoNpDrm", "plays installed PSN content without its licence"}, {"quickmenureborn.suprx", "QuickMenuReborn", "adds widgets to the Quick Menu"},
    {"ds34vita.skprx", "DS3/DS4 support", "use PS3 and PS4 controllers"},
    {"zgfx_kernel.skprx", "ZERO-G FX (kernel)", "mailbox for the FX settings"}, {"zgfx_audio.suprx", "ZERO-G FX (audio)", "the in-game effects"},
    {"zgfx_boot.suprx", "ZERO-G FX (boot)", "restores FX settings after a restart"}, {"zgfx_qmr.suprx", "ZERO-G FX (quick menu)", "FX widgets in the Quick Menu"},
    {"zghud.suprx", "ZERO-G HUD", "FPS, 1% low, graph, resolution page"}, {"zgprobe.suprx", "ZERO-G combos probe", "records what a button combo can do"},
  };
  for (const Known& e : k) if (baseLower == e.file) return &e;
  return nullptr;
}

struct Item {
  int line = -1;                 // index into Config::lines
  std::string section, path, base;   // base = lower-case file name
  bool on = true;
  bool locked = false;           // never switched by this app
  std::string lockWhy;           // shown when the person tries to switch a locked line
  bool offByUs = false;          // off with our marker, so it can be turned back on
  const Known* info = nullptr;
};

inline bool looksLikePlugin(const std::string& t) { const std::string l = taicfg::lower(t); return t.find(':') != std::string::npos && (taicfg::endsWith(l, ".suprx") || taicfg::endsWith(l, ".skprx")); }

// Every plugin line in file order: active ones, our own "off" lines, and (locked, for information) lines other tools or you commented out.
inline std::vector<Item> inventory(const taicfg::Config& c) {
  std::vector<Item> out; std::string sec;
  const std::string tag(kOffTag);
  for (size_t i = 0; i < c.lines.size(); ++i) {
    const std::string raw = c.lines[i].text, t = taicfg::trim(raw);
    if (t.empty()) continue;
    if (t[0] == '*') { sec = taicfg::trim(t.substr(1)); continue; }
    Item it; it.line = int(i); it.section = sec;
    if (t[0] == '#') {
      const size_t at = raw.find(tag);
      if (at != std::string::npos && taicfg::trim(raw.substr(0, at)).empty()) { it.path = taicfg::trim(raw.substr(at + tag.size())); it.on = false; it.offByUs = true; }
      else {
        std::string rest = taicfg::trim(t.substr(1));
        if (rest.compare(0, 16, "zerog-doctor: ") == 0 || rest.compare(0, 15, "zerog-doctor:") == 0) rest = taicfg::trim(rest.substr(rest.find(':') + 1));
        if (!looksLikePlugin(rest)) continue;   // an ordinary comment
        it.path = rest; it.on = false; it.locked = true; it.lockWhy = "Commented out by you or another tool. Edit it in a text editor.";
      }
    } else it.path = t;
    it.base = taicfg::lower(taicfg::baseName(it.path)); it.info = known(it.base);
    if (!it.locked) {
      const bool kernel = taicfg::isKernelSection(sec) || taicfg::endsWith(it.base, ".skprx");
      if (taicfg::isHenkaku(it.path)) { it.locked = true; it.lockWhy = "HENkaku is never switched off."; }
      else if (kernel) { it.locked = true; it.lockWhy = "Kernel plugins stay as they are: turning one off can hide your SD card or stop the system from booting."; }
      else if (sec.empty()) { it.locked = true; it.lockWhy = "This line is before any section; leave it."; }
    }
    out.push_back(it);
  }
  return out;
}

// Turns one plugin line on or off. Returns false (and changes nothing) for a locked line or one that is not in the right state.
inline bool setOn(taicfg::Config& c, const Item& it, bool on) {
  if (it.locked || it.line < 0 || size_t(it.line) >= c.lines.size()) return false;
  std::string& text = c.lines[size_t(it.line)].text; const std::string tag(kOffTag);
  const size_t at = text.find(tag);
  if (on) { if (it.on || at == std::string::npos || !taicfg::trim(text.substr(0, at)).empty()) return false; text = text.substr(at + tag.size()); return true; }
  if (!it.on || taicfg::trim(text) != it.path) return false;
  text = tag + taicfg::trim(text); return true;
}

// ---- profiles: a name and the plugin file names that are ON (only switchable ones are listed) ----
struct Profile { std::string name; std::vector<std::string> on; };
constexpr int kMaxProfiles = 8, kMaxName = 24, kMaxOn = 64;

inline std::vector<std::string> onSet(const std::vector<Item>& items) {
  std::vector<std::string> v; for (const Item& it : items) if (!it.locked && it.on && std::find(v.begin(), v.end(), it.base) == v.end()) v.push_back(it.base);
  return v;
}
// Applies a profile to the config. Locked lines are never touched. Returns the number of lines switched.
inline int apply(taicfg::Config& c, const Profile& p) {
  int changed = 0;
  for (const Item& it : inventory(c)) {
    if (it.locked) continue;
    const bool want = std::find(p.on.begin(), p.on.end(), it.base) != p.on.end();
    if (want != it.on && setOn(c, it, want)) ++changed;
  }
  return changed;
}

inline std::string serializeProfiles(const std::vector<Profile>& ps) {
  std::string s;
  for (const Profile& p : ps) { s += "[" + p.name + "]\n"; for (const std::string& b : p.on) s += b + "\n"; }
  return s;
}
inline std::vector<Profile> parseProfiles(const std::string& text) {
  std::vector<Profile> ps; size_t i = 0;
  while (i < text.size()) {
    size_t e = text.find('\n', i); if (e == std::string::npos) e = text.size();
    std::string l = taicfg::trim(text.substr(i, e - i)); i = e + 1;
    if (l.empty()) continue;
    if (l[0] == '[') {
      const size_t r = l.find(']'); if (r == std::string::npos || ps.size() >= size_t(kMaxProfiles)) { if (ps.size() >= size_t(kMaxProfiles)) break; continue; }
      Profile p; p.name = taicfg::trim(l.substr(1, r - 1)); if (p.name.size() > size_t(kMaxName)) p.name.resize(size_t(kMaxName));
      if (p.name.empty()) continue;
      ps.push_back(p);
    } else if (!ps.empty() && ps.back().on.size() < size_t(kMaxOn) && l.size() < 80 && l.find_first_of("/\\:*") == std::string::npos) ps.back().on.push_back(taicfg::lower(l));
  }
  return ps;
}

}  // namespace plugins
}  // namespace zerog
