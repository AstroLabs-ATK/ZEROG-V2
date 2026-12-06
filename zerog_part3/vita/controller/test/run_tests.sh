#!/bin/sh
# Usage: VITACONTROL=/path/to/VitaControl@791a80b VITA_HEADERS=/path/to/vitasdk/include ./run_tests.sh
# Copies VitaControl, applies the Pro 3 patch, builds the decoder test on the host (g++, ASan+UBSan) and runs it.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
: "${VITACONTROL:?set VITACONTROL to a VitaControl checkout at 791a80b}" "${VITA_HEADERS:?set VITA_HEADERS to the vitasdk include dir}"
W=$(mktemp -d); cp -r "$VITACONTROL" "$W/vc"; cd "$W/vc"
git apply "$HERE/../pro3/vitacontrol_pro3.patch"
git apply "$HERE/../pro3/vitacontrol_bootguard.patch"
python3 -I "$HERE/gen_probe_header.py" "$HERE/pro3_probe.json" "$HERE/pro3_probe_run1.json" > "$W/probe_data.h"
mkdir -p "$W/shim/psp2kern/kernel"; : > "$W/shim/psp2kern/kernel/sysclib.h"  # host libc supplies memset/memcpy (the Vita header clashes on a 64-bit host)
g++ -std=c++11 -Wall -Wextra -Wno-unused-parameter -fsanitize=address,undefined -g -I"$W/shim" -I"$W" -Isrc -I"$VITA_HEADERS" \
    -o "$W/test_pro3" "$HERE/test_pro3.cpp" src/controllers/eightbitdo_pro3_controller.cpp src/controllers/switch_pro_controller.cpp src/controller.cpp \
    src/controllers/dualshock3_controller.cpp src/controllers/dualshock4_controller.cpp src/controllers/dualsense_controller.cpp \
    src/controllers/xbox_one_controller.cpp src/controllers/xbox_one_controller_2016.cpp
"$W/test_pro3"
g++ -std=c++11 -Wall -Wextra -fsanitize=address,undefined -g -Isrc -o "$W/test_guard" "$HERE/test_guard.cpp"
"$W/test_guard"
# main.cpp needs a 32-bit target; here it is only checked for syntax against the Vita headers
g++ -std=c++11 -fsyntax-only -fpermissive -w -I"$W/shim" -I"$VITA_HEADERS" ${TAIHEN_HEADERS:+-I"$TAIHEN_HEADERS"} -Isrc src/main.cpp && echo "main.cpp syntax ok"
