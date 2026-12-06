// Saved settings file, shared by the settings app and the boot/quick-menu plugin (Vita only).
#pragma once
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <string.h>
#include "zerog/fxchain.h"

#define ZGFX_DIR  "ux0:data/zerog_fx"
#define ZGFX_FILE "ux0:data/zerog_fx/params.bin"

namespace zgfx {
// Returns true and fills p if a valid file exists; otherwise p = defaults and false.
inline bool loadParams(zerog::fx::Params& p) {
  p = zerog::fx::defaults();
  SceUID f = sceIoOpen(ZGFX_FILE, SCE_O_RDONLY, 0);
  if (f < 0) return false;
  zerog::fx::Params t;
  int n = sceIoRead(f, &t, sizeof t);
  sceIoClose(f);
  if (n != (int)sizeof t || !zerog::fx::sanitize(t)) return false;
  p = t;
  return true;
}
inline bool saveParams(const zerog::fx::Params& p) {
  sceIoMkdir("ux0:data", 0777);
  sceIoMkdir(ZGFX_DIR, 0777);
  SceUID f = sceIoOpen(ZGFX_FILE, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
  if (f < 0) return false;
  int n = sceIoWrite(f, &p, sizeof p);
  sceIoClose(f);
  return n == (int)sizeof p;
}
}  // namespace zgfx
