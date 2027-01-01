// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from satrecomp: https://github.com/tmcleroy/satrecomp
// Save states: the sound CPU's part (runtime/state.h).
#include "sound_m68k.h"

#include "../../runtime/state.h"

namespace mare::stv::sound {

void M68K::Serialize(Archive &ar) {
    ar.Mark(0x4D36384B);
    ar.Pod(d);
    ar.Pod(a);
    ar.Pod(otherSP);
    ar.Pod(pc);
    ar.Pod(flagC);
    ar.Pod(flagV);
    ar.Pod(flagZ);
    ar.Pod(flagN);
    ar.Pod(flagX);
    ar.Pod(supervisor);
    ar.Pod(trace);
    ar.Pod(interruptMask);
    ar.Pod(stopped);
    ar.Pod(m_interruptLevel);
}

} // namespace mare::stv::sound
