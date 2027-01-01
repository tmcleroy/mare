#!/bin/zsh
# SPDX-License-Identifier: GPL-3.0-only
# run.sh CAIQUE [CASE...]: caique-rtl's AICA test cases (https://github.com/skmp/caique-rtl, MIT; not part of this
# repository) built against tests/aica/io_naomicomp.cpp and run on naomicomp's AICA. Each case's files go to
# work/aica/<case>/, to set beside caique's tests/<case>/hw9 (what a Dreamcast gave).
# Needs build/lib's naomi_machine: cmake -S . -B build/lib -G Ninja -DGAME=mvsc2; ninja -C build/lib naomi_machine
cd ${0:A:h}/../..
C=${1:A}/model
shift
B=work/aica/build
mkdir -p $B
cases=(${@:-$(cd $C/cases && ls *.c | sed 's/\.c$//')})
c++ -O2 -std=c++20 -I$C/cases -c tests/aica/io_naomicomp.cpp -o $B/io.o || exit 1
cc -O2 -std=gnu11 -w -I$C/cases -c $C/cases/common/replay.c -o $B/replay.o || exit 1
for n in $cases; do
  [ -f $C/cases/$n.c ] || continue
  mkdir -p work/aica/$n
  if ! cc -O2 -std=gnu11 -w -DCASE=\"$n\" -I$C/cases -c $C/cases/$n.c -o $B/$n.o 2>work/aica/$n/build.log ||
     ! c++ -o $B/$n $B/$n.o $B/io.o $B/replay.o build/lib/libnaomi_machine.a -lz -llzma 2>>work/aica/$n/build.log; then
    echo "$n: does not build"
    continue
  fi
  rp=$C/tests/$n/hw9/replay.txt
  (cd work/aica/$n && { [ -f $rp ] && export CAIQUE_REPLAY=$rp; true; } && timeout 600 ../build/$n . > out.txt 2>&1; echo $? > rc) &
  while [ $(jobs -r | wc -l) -ge 6 ]; do sleep 0.5; done
done
wait
for n in $cases; do [ -f work/aica/$n/rc ] && echo "$n: ran ($(cat work/aica/$n/rc))"; done
