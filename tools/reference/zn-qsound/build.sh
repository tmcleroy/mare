#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# The core's DSP16 (Jotego's jtdsp16, in the ZN-2 core's folder ZN2-Capcom_MiSTer in $ZN_REFERENCE; not ours, not in this
# repository) compiled with Verilator and bench.cpp. Then: MARE_QSOUND_LOG=1 mare-zn-headless ... 2>&1 | grep '^qs ' |
# cut -c4- > LOG, cut.py LOG 60000 CUT, bench CUT SAMPLES dl-1425.bin OUT OURS, compare.py OUT OURS NAME
set -e
HERE=$(cd "$(dirname "$0")"; pwd); W=${ZN_REFERENCE:-$HERE/../../../../zn-reference}; mkdir -p $W/bench-qsound; cd $W/bench-qsound
R=$(cd ../ZN2-Capcom_MiSTer/rtl/sound/jt_qsound; pwd)
verilator --cc --exe --build -j 4 -O3 --top-module jtdsp16 -Wno-fatal -Wno-lint -Wno-style -Wno-TIMESCALEMOD -CFLAGS "-std=c++20 -O2" --Mdir obj $R/*.v $HERE/bench.cpp $HERE/../../../chips/qsound.cpp -o ../bench
