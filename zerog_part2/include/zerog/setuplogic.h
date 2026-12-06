// Install logic for the ZERO-G Setup app, written against a small file-system interface so it can be tested on a PC with an in-memory
// fake. The Vita app (vita/setup/main.cpp) supplies the real file calls. Nothing here is Vita specific.
// What it does: copy plugin files from a "pack" folder (default ux0:data/zerog_pack, which any file transfer can write) into ur0:tai/,
// then add their paths to config.txt in the right sections. Backs up config.txt first. Never creates a config.txt from nothing, because a
// new file would drop the HENkaku / Enso lines that are already there.
#pragma once
#include <cstdio>
#include <string>
#include <vector>
#include "zerog/taiconfig.h"

namespace zerog {
namespace setup {

struct Fs {
  virtual ~Fs() {}
  virtual bool exists(const std::string& p) = 0;
  virtual bool read(const std::string& p, std::string& out) = 0;
  virtual int write(const std::string& p, const std::string& data) = 0;   // 0 = ok, otherwise the platform error code
  virtual int mkdir(const std::string& p) = 0;                            // 0 = ok or already exists
  virtual int rename(const std::string& from, const std::string& to) = 0;
  virtual int remove(const std::string& p) = 0;
};

struct PackFile { const char* name; const char* section; const char* what; };
// Every file the ZERO-G builds can produce. Files missing from the pack are skipped (reported, not an error), except the kernel mailbox,
// which the FX plugins cannot run without.
static const PackFile kFiles[] = {
  {"zgfx_kernel.skprx", "KERNEL", "FX kernel mailbox"},
  {"zgfx_audio.suprx", "ALL", "FX audio hook (loads into every game)"},
  {"zgfx_boot.suprx", "main", "restores saved FX settings at boot (skip it if you use the Quick Menu widget)"},
  {"zghud.suprx", "ALL", "HUD overlay"},
  {"psvita_usb_audio_midi.skprx", "KERNEL", "USB audio/MIDI kernel module (upstream psvita-usb-audio-midi, MIT)"},
  {"psvita_usb_audio_midi_client.suprx", "", "USB client module: copied only, loaded by zgfx_audio itself, never listed in config.txt"},
};
static const size_t kFileCount = sizeof(kFiles) / sizeof(kFiles[0]);

struct Paths {
  std::string pack = "ux0:data/zerog_pack";
  std::string target = "ur0:tai";
  std::string cfgUr0 = "ur0:tai/config.txt", cfgUx0 = "ux0:tai/config.txt";
};

struct Report { std::vector<std::string> lines; bool ok = false; };

namespace detail {
inline std::string hex(int v) { char b[16]; std::snprintf(b, sizeof b, "0x%08X", unsigned(v)); return b; }
inline std::vector<std::string> activeConfigs(Fs& fs, const Paths& p) {
  std::vector<std::string> v; if (fs.exists(p.cfgUx0)) v.push_back(p.cfgUx0); if (fs.exists(p.cfgUr0)) v.push_back(p.cfgUr0); return v;
}
inline tai::Entry entryFor(const PackFile& f, const Paths& p) { return tai::Entry{f.section, p.target + "/" + f.name}; }
}  // namespace detail

// Look only. Reports what is present and what is wrong, changes nothing.
inline Report check(Fs& fs, const Paths& p = Paths()) {
  using namespace detail; Report r;
  const auto cfgs = activeConfigs(fs, p);
  if (cfgs.empty()) r.lines.push_back("No config.txt found at " + p.cfgUr0 + " or " + p.cfgUx0 + ". Setup will not create one (it would drop the HENkaku lines).");
  for (const auto& c : cfgs) {
    std::string t; if (!fs.read(c, t)) { r.lines.push_back("Could not read " + c); continue; }
    r.lines.push_back("Found " + c + (c == p.cfgUx0 ? "  (ux0:tai exists, so it may take priority over ur0:tai)" : ""));
    const auto pr = tai::problems(t); for (const auto& s : pr) r.lines.push_back("  PROBLEM: " + s);
    if (pr.empty()) r.lines.push_back("  no misplaced plugin lines");
  }
  r.lines.push_back(fs.exists(p.target) ? p.target + " exists" : p.target + " does not exist yet (Setup will create it)");
  int found = 0; for (size_t i = 0; i < kFileCount; ++i) { const bool in = fs.exists(p.pack + "/" + kFiles[i].name); if (in) ++found; r.lines.push_back(std::string(in ? "  in pack:  " : "  missing:  ") + kFiles[i].name + "  " + kFiles[i].what); }
  r.ok = !cfgs.empty() && fs.exists(p.pack + "/zgfx_kernel.skprx");
  if (!fs.exists(p.pack)) r.lines.push_back("The pack folder " + p.pack + " is missing: copy the 'zerog_pack' folder from the build into ux0:data/ first.");
  (void)found; return r;
}

// Copy the pack's plugins to ur0:tai/ and add them to config.txt (all configs that exist). Safe to run again.
inline Report install(Fs& fs, const Paths& p = Paths()) {
  using namespace detail; Report r;
  const auto cfgs = activeConfigs(fs, p);
  if (cfgs.empty()) { r.lines.push_back("Stopped: no config.txt found. Nothing changed."); return r; }
  if (!fs.exists(p.pack + "/zgfx_kernel.skprx")) { r.lines.push_back("Stopped: " + p.pack + "/zgfx_kernel.skprx is missing. Copy the zerog_pack folder to ux0:data/ and try again. Nothing changed."); return r; }
  if (!fs.exists(p.target)) { const int rc = fs.mkdir(p.target); if (rc < 0 || !fs.exists(p.target)) { r.lines.push_back("Stopped: could not create " + p.target + " (" + hex(rc) + "). Turn on 'Enable unsafe homebrew' in HENkaku Settings, restart, and run Setup again. Nothing changed."); return r; } r.lines.push_back("Created " + p.target); }
  std::vector<tai::Entry> entries; bool failed = false;
  for (size_t i = 0; i < kFileCount; ++i) {
    const std::string src = p.pack + "/" + kFiles[i].name, dst = p.target + "/" + kFiles[i].name;
    if (!fs.exists(src)) { r.lines.push_back(std::string("skipped ") + kFiles[i].name + " (not in the pack)"); continue; }
    std::string data; if (!fs.read(src, data) || data.empty()) { r.lines.push_back(std::string("FAILED reading ") + src); failed = true; continue; }
    const int rc = fs.write(dst, data); std::string back;
    if (rc < 0 || !fs.read(dst, back) || back != data) { r.lines.push_back(std::string("FAILED copying ") + kFiles[i].name + " to " + p.target + " (" + hex(rc) + ")"); failed = true; continue; }
    r.lines.push_back(std::string("copied ") + kFiles[i].name + " (" + std::to_string(data.size()) + " bytes, verified)");
    if (kFiles[i].section[0]) entries.push_back(entryFor(kFiles[i], p));
  }
  if (failed) { r.lines.push_back("Stopped before editing config.txt because a file did not copy. Nothing in config.txt changed."); return r; }
  for (const auto& c : cfgs) {
    std::string t; if (!fs.read(c, t)) { r.lines.push_back("FAILED reading " + c); return r; }
    const std::string bak = c + ".zerog-backup"; if (!fs.exists(bak)) { if (fs.write(bak, t) < 0) { r.lines.push_back("Stopped: could not write the backup " + bak); return r; } r.lines.push_back("backup saved: " + bak); }
    const tai::Result e = tai::install(t, entries); for (const auto& n : e.notes) r.lines.push_back("  " + c + ": " + n);
    if (e.text == t) { r.lines.push_back(c + ": already correct, no change"); continue; }
    if (fs.write(c + ".zerog-prev", t) < 0) { r.lines.push_back("Stopped: could not write " + c + ".zerog-prev"); return r; }
    const std::string tmp = c + ".zerog-new"; int rc = fs.write(tmp, e.text); std::string back;
    if (rc < 0 || !fs.read(tmp, back) || back != e.text) { r.lines.push_back("FAILED writing " + tmp + " (" + hex(rc) + "). config.txt untouched."); fs.remove(tmp); return r; }
    fs.remove(c); rc = fs.rename(tmp, c);
    if (rc < 0 || !fs.exists(c)) { fs.write(c, t); r.lines.push_back("FAILED replacing " + c + " (" + hex(rc) + "); the original was written back."); return r; }
    r.lines.push_back(c + ": updated");
  }
  r.lines.push_back("Done. Restart the Vita (hold power, choose Restart) for taiHEN to load the plugins. If it will not boot: hold R + power for Safe Mode, then run Setup > Undo from VitaShell's ur0:tai/config.txt.zerog-backup.");
  r.ok = true; return r;
}

// Remove our lines from config.txt (the plugin files stay on disk).
inline Report uninstall(Fs& fs, const Paths& p = Paths()) {
  using namespace detail; Report r; const auto cfgs = activeConfigs(fs, p);
  if (cfgs.empty()) { r.lines.push_back("No config.txt found. Nothing changed."); return r; }
  std::vector<tai::Entry> entries; for (size_t i = 0; i < kFileCount; ++i) if (kFiles[i].section[0]) entries.push_back(entryFor(kFiles[i], p));
  for (const auto& c : cfgs) {
    std::string t; if (!fs.read(c, t)) { r.lines.push_back("FAILED reading " + c); return r; }
    const tai::Result e = tai::uninstall(t, entries); if (e.removed == 0) { r.lines.push_back(c + ": none of our lines were there"); continue; }
    if (fs.write(c + ".zerog-prev", t) < 0 || fs.write(c, e.text) < 0) { r.lines.push_back("FAILED writing " + c); return r; }
    r.lines.push_back(c + ": removed " + std::to_string(e.removed) + " line(s)");
  }
  r.ok = true; return r;
}

// Put the first backup back (the config.txt as it was before Setup first touched it).
inline Report undo(Fs& fs, const Paths& p = Paths()) {
  Report r; for (const auto& c : detail::activeConfigs(fs, p)) {
    const std::string bak = c + ".zerog-backup"; std::string t;
    if (!fs.exists(bak) || !fs.read(bak, t)) { r.lines.push_back(c + ": no backup to restore"); continue; }
    if (fs.write(c, t) < 0) { r.lines.push_back("FAILED restoring " + c); return r; }
    r.lines.push_back(c + ": restored from " + bak); r.ok = true;
  }
  if (r.lines.empty()) r.lines.push_back("No config.txt found.");
  return r;
}

}  // namespace setup
}  // namespace zerog
