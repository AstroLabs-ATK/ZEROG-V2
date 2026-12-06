#!/bin/sh
# Builds every ZERO-G Vita app and plugin, then assembles dist/ and dist/zerog_pack/.
# Needs VitaSDK (VITASDK set). No VitaSDK? use build_docker.sh (Linux/macOS) or build_docker.bat (Windows): same thing inside Docker.
#   sh build_all.sh            build everything (USB bridge included if it builds)
#   sh build_all.sh nousb      skip the USB bridge
# One app failing does not stop the others; the summary at the end lists what built and what did not.
set -u
ROOT=$(cd "$(dirname "$0")" && pwd)
cd "$ROOT"
[ -n "${VITASDK:-}" ] || { echo "VITASDK is not set. Use build_docker.sh or build_docker.bat instead."; exit 2; }
DIST="$ROOT/dist"; rm -rf "$DIST"; mkdir -p "$DIST/vpk" "$DIST/plugins"
OK=""; BAD=""
note() { if [ "$2" = 0 ]; then OK="$OK $1"; else BAD="$BAD $1"; fi; }

echo "== PC tests (the shared DSP/logic code)"
if command -v g++ >/dev/null 2>&1; then make test 2>&1 | tail -2; else echo "g++ not found, skipping"; fi

USBARG=""
if [ "${1:-}" != "nousb" ]; then
  echo "== USB bridge (upstream psvita-usb-audio-midi, MIT)"
  if sh vita/usb/build_upstream.sh "$ROOT/build/usb"; then
    U="$ROOT/build/usb/b"; note usb 0
    cp "$U"/psvita_usb_audio_midi.skprx "$U"/psvita_usb_audio_midi_client.suprx "$DIST/plugins/"
    USBARG="-DZGUSB_UPSTREAM_DIR=$ROOT/vita/usb/upstream -DZGUSB_UPSTREAM_BUILD=$U"
  else note usb 1; echo "USB bridge build failed: continuing without it"; fi
fi

build() {   # build <name> <dir> [cmake args...]
  N=$1; D=$2; shift 2
  echo "== $N"
  ( cd "$D" && cmake -S . -B build "$@" && cmake --build build --parallel ) && R=0 || R=1
  note "$N" $R
  [ $R = 0 ] && { cp "$D"/build/*.vpk "$DIST/vpk/" 2>/dev/null; cp "$D"/build/*.skprx "$D"/build/*.suprx "$DIST/plugins/" 2>/dev/null; }
  return 0
}
build setup  vita/setup
# shellcheck disable=SC2086
build fx     vita/fx $USBARG
build hud    vita/hud
build suite  vita/suite
build space  vita/space
build player vita/player
build perf   vita/perf

echo; echo "================ SUMMARY ================"
echo "built:  ${OK:- none}"
echo "failed: ${BAD:- none}"
echo "VPKs:"; ls "$DIST/vpk" 2>/dev/null | sed 's/^/  /'
echo "Plugins:"; ls "$DIST/plugins" 2>/dev/null | sed 's/^/  /'
sh make_pack.sh "$DIST"
[ -z "$BAD" ]
