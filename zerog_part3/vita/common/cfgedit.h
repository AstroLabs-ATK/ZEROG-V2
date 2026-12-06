// Safe edits of the taiHEN config for the apps that change it (Boot Doctor, ZERO-G PLUGINS). The old file is saved first, the new one is
// written beside it and swapped in, and every step that fails leaves the original in place. App code only; not for plugins.
#pragma once
#include <algorithm>
#include <string>
#include <vector>
#include "vitafs.h"

namespace zgcfg {

// Saves `oldBytes` as a backup in backupDir (with a .src file naming the target), then writes `newBytes` over `target`. Returns "" or an error text.
inline std::string writeWithBackup(const char* backupDir, const std::string& target, const std::string& oldBytes, const std::string& newBytes) {
  zgfs::mkdirs(backupDir);
  const std::string b = std::string(backupDir) + "/config_" + zgfs::stamp() + ".txt";
  if (!zgfs::writeText(b.c_str(), oldBytes) || !zgfs::writeText((b + ".src").c_str(), target)) return "Could not save the backup; nothing was changed.";
  const std::string tmp = target + ".zgnew";
  if (!zgfs::writeText(tmp.c_str(), newBytes)) { sceIoRemove(tmp.c_str()); return "Could not write the new file; nothing was changed."; }
  const std::string old = target + ".zgold";
  sceIoRemove(old.c_str());
  if (sceIoRename(target.c_str(), old.c_str()) < 0) { sceIoRemove(tmp.c_str()); return "Could not replace the file; nothing was changed."; }
  if (sceIoRename(tmp.c_str(), target.c_str()) < 0) {
    if (sceIoRename(old.c_str(), target.c_str()) >= 0) { sceIoRemove(tmp.c_str()); return "Could not replace the file; the original was put back."; }
    return "Could not replace the file. Your original is in " + b + " - copy it back with VitaShell before rebooting.";
  }
  sceIoRemove(old.c_str());
  return "";
}

// Puts the newest unused backup back. `allowedA/B` are the only files a backup may name. Sets *restored when it worked.
inline std::string undoLast(const char* backupDir, const char* allowedA, const char* allowedB, bool* restored) {
  *restored = false;
  std::vector<zgfs::DirEntry> v; std::vector<std::string> names;
  if (zgfs::listDir(backupDir, v)) for (const auto& e : v) if (!e.dir && e.name.size() > 4 && e.name.compare(e.name.size() - 4, 4, ".txt") == 0 && e.name.compare(0, 7, "config_") == 0) names.push_back(e.name);
  if (names.empty()) return "No backup to restore.";
  std::sort(names.begin(), names.end());   // names carry the time stamp, so the last is the newest
  const std::string b = std::string(backupDir) + "/" + names.back(); std::string bytes, src;
  if (!zgfs::readAll(b.c_str(), bytes, 256 * 1024) || !zgfs::readAll((b + ".src").c_str(), src, 256)) return "Backup could not be read.";
  if (src != allowedA && src != allowedB) return "Backup names an unexpected file; not restored.";
  const std::string tmp = src + ".zgnew", old = src + ".zgold";
  if (!zgfs::writeText(tmp.c_str(), bytes)) { sceIoRemove(tmp.c_str()); return "Could not write; nothing was changed."; }
  sceIoRemove(old.c_str());
  const bool hadFile = zgfs::exists(src.c_str());
  if (hadFile && sceIoRename(src.c_str(), old.c_str()) < 0) { sceIoRemove(tmp.c_str()); return "Could not restore; nothing was changed."; }
  if (sceIoRename(tmp.c_str(), src.c_str()) < 0) { if (hadFile) sceIoRename(old.c_str(), src.c_str()); sceIoRemove(tmp.c_str()); return "Could not restore; the file was left as it was."; }
  sceIoRemove(old.c_str());
  sceIoRename(b.c_str(), (b + ".used").c_str()); sceIoRename((b + ".src").c_str(), (b + ".used.src").c_str());   // the next undo goes one step further back
  *restored = true;
  return "Restored the backup from " + names.back().substr(7, 15) + ". Reboot to use it.";
}

}  // namespace zgcfg
