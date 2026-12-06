#!/bin/sh
# Host check of the suite's merge: builds every source with the same rename headers and flags as the Vita build, links one binary and
# runs a short smoke test (M1 for 3 s, then the combined report). Says nothing about the Vita calls. Run from the repo root: sh vita/suite/pc_check.sh
set -e
R=$(cd "$(dirname "$0")/../.." && pwd); S=$R/vita/suite; O=${TMPDIR:-/tmp}/zg_suite_pc; mkdir -p $O; rm -f $O/*.o
CXX=${CXX:-g++}; F="-std=c++17 -O2 -DZG_SUITE -I$R/include"
$CXX $F -c $S/suite_main.cpp -o $O/suite_main.o
for f in main platform suite_o2 suite_o3; do $CXX $F -include $S/b5_rename.h -c $R/vita/b5_bench/$f.cpp -o $O/b5_$f.o; done
for f in main platform; do $CXX $F -include $S/m1_rename.h -c $R/vita/m1_audio/$f.cpp -o $O/m1_$f.o; done
$CXX $O/*.o -pthread -o $O/zerog_suite_pc
echo "linked: $O/zerog_suite_pc"
ZEROG_SUITE_AUTO=m1 ZEROG_M1_SECONDS=3 $O/zerog_suite_pc
test -s /tmp/zerog_m1/ZEROG_REPORT.txt && echo "report written:" && head -4 /tmp/zerog_m1/ZEROG_REPORT.txt && grep -c '====================' /tmp/zerog_m1/ZEROG_REPORT.txt
