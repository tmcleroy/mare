// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// dr_flac, compiled once: for a disc's FLAC hunks (runtime/chd.cpp) and a custom soundtrack's FLAC files
// (naomi/port/decoders.cpp), which read them from memory or through their own callbacks, never a file of their own
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#include "../third_party/dr_flac.h"
