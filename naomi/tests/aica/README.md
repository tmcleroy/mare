# tests/aica: caique-rtl's sound cases on naomicomp's AICA

[caique-rtl](https://github.com/skmp/caique-rtl) (MIT) has 85 test programs for the AICA, each run on a Dreamcast (its
`model/tests/<case>/hw9`: captures and text) and on its sample model. They are written against `cases/aica_io.h`;
`io_naomicomp.cpp` is that interface on naomicomp's `Aica` (machine/aica.cpp), with the SH-4's time per access,
the sound RAM latch, and the console run's replay parameters (`replay.txt`) taken at the sync point.

    git clone https://github.com/skmp/caique-rtl ../naomi-reference/caique-rtl
    cmake -S . -B build/lib -G Ninja -DCMAKE_BUILD_TYPE=Release -DGAME=mvsc2 && ninja -C build/lib naomi_machine
    tests/aica/run.sh ../naomi-reference/caique-rtl            # every case, 6 at a time: work/aica/<case>/
    make -C ../naomi-reference/caique-rtl/model/tools ../build/tools/cap_cmp   # (drop -fopenmp with clang)
    python3 tests/aica/score.py ../naomi-reference/caique-rtl work/aica       # beside the console

To show the chip is caique's model, run caique's own host model on the same cases (`model/run_model.sh`) and compare
the files byte for byte. To check the model itself against the console, copy `third_party/caique_aica_model.*` over
caique's `sample-model/` (the header as `aica_model.h` or included from it) and run its `tools/validate_s5.sh`,
`feg_validate`, `filt_validate_model`, `filt_overflow_model` and `coll_check`. Results: docs/ACCURACY.md, "The sound".
