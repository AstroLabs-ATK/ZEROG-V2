// Small file helpers shared by the ZERO-G apps (not plugins: these use std::string and the app's normal heap).
#pragma once
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/rtc.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

namespace zgfs {

inline bool readAll(const char* path, std::string& out, size_t maxBytes) {
  SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0); if (fd < 0) return false;
  out.clear(); char buf[4096]; int n;
  while ((n = sceIoRead(fd, buf, sizeof buf)) > 0) { out.append(buf, size_t(n)); if (out.size() > maxBytes) { sceIoClose(fd); return false; } }
  sceIoClose(fd); return n >= 0;
}
inline bool writeAll(const char* path, const void* d, size_t n) {
  SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777); if (fd < 0) return false;
  const int w = sceIoWrite(fd, d, n); sceIoClose(fd); return w == int(n);
}
inline bool writeText(const char* path, const std::string& s) { return writeAll(path, s.data(), s.size()); }
inline bool appendText(const char* path, const std::string& s) {
  SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0777); if (fd < 0) return false;
  const int w = sceIoWrite(fd, s.data(), s.size()); sceIoClose(fd); return w == int(s.size());
}
inline bool exists(const char* path) { SceIoStat st; return sceIoGetstat(path, &st) >= 0; }
inline bool isDir(const char* path) { SceIoStat st; return sceIoGetstat(path, &st) >= 0 && SCE_S_ISDIR(st.st_mode); }
inline bool dirExists(const char* path) { SceUID d = sceIoDopen(path); if (d < 0) return false; sceIoDclose(d); return true; }

// Creates every missing folder of "dev:a/b/c" (not the last element when it names a file: pass the folder).
inline void mkdirs(const std::string& dir) {
  const size_t colon = dir.find(':'); if (colon == std::string::npos) return;
  for (size_t i = colon + 2; i <= dir.size(); ++i) if (i == dir.size() || dir[i] == '/') sceIoMkdir(dir.substr(0, i).c_str(), 0777);
}

// Copies a file in 64 KiB blocks to a temporary name, then renames it into place. Returns false and leaves no partial file on failure.
inline bool copyFile(const char* src, const char* dst) {
  SceUID in = sceIoOpen(src, SCE_O_RDONLY, 0); if (in < 0) return false;
  const std::string tmp = std::string(dst) + ".zgtmp";
  SceUID out = sceIoOpen(tmp.c_str(), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777); if (out < 0) { sceIoClose(in); return false; }
  static char buf[64 * 1024]; int n; bool ok = true;
  while ((n = sceIoRead(in, buf, sizeof buf)) > 0) if (sceIoWrite(out, buf, size_t(n)) != n) { ok = false; break; }
  if (n < 0) ok = false;
  sceIoClose(in); sceIoClose(out);
  if (ok) { sceIoRemove(dst); ok = sceIoRename(tmp.c_str(), dst) >= 0; }
  if (!ok) sceIoRemove(tmp.c_str());
  return ok;
}

struct DirEntry { std::string name; bool dir; uint64_t bytes; };
inline bool listDir(const char* path, std::vector<DirEntry>& out, size_t maxEntries = 4000) {
  out.clear(); SceUID d = sceIoDopen(path); if (d < 0) return false;
  SceIoDirent e; memset(&e, 0, sizeof e);
  while (sceIoDread(d, &e) > 0 && out.size() < maxEntries) {
    if (strcmp(e.d_name, ".") && strcmp(e.d_name, "..")) out.push_back({e.d_name, SCE_S_ISDIR(e.d_stat.st_mode) != 0, uint64_t(e.d_stat.st_size)});
    memset(&e, 0, sizeof e);
  }
  sceIoDclose(d); return true;
}
inline std::string join(const std::string& dir, const std::string& name) {
  if (dir.empty()) return name;
  const char last = dir.back(); return (last == ':' || last == '/') ? dir + name : dir + "/" + name;
}
// Total size of a folder tree (depth-limited so a deep or looping tree cannot hang the app).
inline uint64_t treeBytes(const std::string& dir, int depth = 8) {
  if (depth <= 0) return 0;
  std::vector<DirEntry> v; if (!listDir(dir.c_str(), v)) return 0; uint64_t t = 0;
  for (const DirEntry& e : v) t += e.dir ? treeBytes(join(dir, e.name), depth - 1) : e.bytes;
  return t;
}

// Local time stamp "YYYYMMDD_HHMMSS".
inline std::string stamp() {
  SceDateTime t; memset(&t, 0, sizeof t); sceRtcGetCurrentClockLocalTime(&t); char b[32];
  snprintf(b, sizeof b, "%04u%02u%02u_%02u%02u%02u", unsigned(t.year), unsigned(t.month), unsigned(t.day), unsigned(t.hour), unsigned(t.minute), unsigned(t.second));
  return b;
}
inline std::string humanBytes(uint64_t b) {
  char s[32]; if (b >= (1ull << 30)) snprintf(s, sizeof s, "%.2f GB", double(b) / double(1ull << 30));
  else if (b >= (1ull << 20)) snprintf(s, sizeof s, "%.1f MB", double(b) / double(1ull << 20));
  else snprintf(s, sizeof s, "%llu KB", (unsigned long long)((b + 1023) / 1024));
  return s;
}

}  // namespace zgfs
