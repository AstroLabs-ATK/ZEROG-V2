#!/bin/sh
# Builds the vendored psvita-usb-audio-midi (MIT) for the Vita: kernel module, client module and the stub libraries zgfx_audio links.
# Usage: sh vita/usb/build_upstream.sh [outdir]      (needs VITASDK; run inside the vitasdk Docker image or a local VitaSDK)
# The upstream folder is not modified: it is copied to <outdir>/src first. Upstream also builds an SDL2 "scope" test app; if SDL2 is not
# installed in your VitaSDK (vdpm sdl2), that block is cut from the COPY of CMakeLists.txt so the rest still builds.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${1:-$HERE/../../build/usb}
[ -n "$VITASDK" ] || { echo "VITASDK is not set. Use build_docker.sh / build_docker.bat, or install VitaSDK."; exit 2; }
rm -rf "$OUT/src"; mkdir -p "$OUT"
cp -R "$HERE/upstream" "$OUT/src"
if ! ls "$VITASDK"/arm-vita-eabi/lib/cmake/SDL2* "$VITASDK"/arm-vita-eabi/lib/libSDL2.a >/dev/null 2>&1; then
  echo "SDL2 not found in VitaSDK: building without upstream's scope demo app (not needed by ZERO-G)."
  python3 - "$OUT/src/CMakeLists.txt" <<'PY'
import re, sys
p = sys.argv[1]; s = open(p).read()
a = s.index("\tfind_package(SDL2 REQUIRED)")
b = s.index("\t# Vita module names are limited")
open(p, "w").write(s[:a] + s[b:])
PY
fi
cmake -S "$OUT/src" -B "$OUT/b" -DPSVITA_USB_AUDIO_MIDI_VITA=ON -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" -DCMAKE_BUILD_TYPE=Release
cmake --build "$OUT/b" --parallel
echo "---- upstream USB build outputs ----"
ls -l "$OUT/b"/*.skprx "$OUT/b"/*.suprx "$OUT/b"/libpsvita_usb_audio_midi_client_stub_weak.a
echo "$OUT/b" > "$OUT/BUILD_DIR.txt"
