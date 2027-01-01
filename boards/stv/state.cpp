// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from satrecomp: https://github.com/tmcleroy/satrecomp
// Save states: the machine's part (runtime/state.h).
#include "machine.h"

#include "../../runtime/state.h"

namespace mare::stv::machine {

void SH2::Serialize(Archive &ar) {
    ar.Mark(0x53483220);
    ar.Pod(R);
    ar.Pod(PC);
    ar.Pod(PR);
    ar.Pod(GBR);
    ar.Pod(VBR);
    ar.Pod(MAC.u64);
    ar.Pod(SR.u32);
    ar.Pod(m_intrFlags);
    ar.Pod(m_delaySlot);
    ar.Pod(m_delaySlotTarget);
    ar.Pod(m_sleep);
    ar.Pod(m_standby);
    ar.Pod(m_standbyLeft);
    ar.Pod(m_yieldRequest);
    ar.Pod(INTC);
    SettleTimer(); // (saved as if they had counted at every instruction)
    ar.Pod(m_frt);
    ar.Pod(m_wdt);
    m_timerOwed = m_timerQuiet = 0;
    ar.Pod(m_divu);
    ar.Pod(m_dma);
    ar.Pod(m_dmaOperation);
    ar.Pod(m_dmaRunning);
    ar.Pod(m_dmaHadBus);
    ar.Pod(m_dmaNext);
    ar.Pod(m_dmaReady);
    ar.Pod(m_busGranted);
    ar.Pod(m_cacheControl);
    ar.Pod(m_cacheData);
    ar.Pod(m_cache);
    ar.Pod(m_busFree);
    ar.Pod(m_refresh);
    ar.Pod(m_refreshCount);
    ar.Pod(m_turn);
    ar.Pod(m_productReady);
    ar.Pod(m_fetched);
    ar.Pod(m_loaded);
}

void Machine::Serialize(Archive &ar) {
    ar.Mark(0x4D414348);
    m_drawing->Wait();
    ar.Vec(m_ramHigh);
    ar.Vec(m_ramLow);
    ar.Vec(m_soundRam);
    ar.Vec(m_vram1);
    ar.Vec(m_fb[0]);
    ar.Vec(m_fb[1]);
    ar.Vec(m_vram2);
    ar.Vec(m_cram);
    ar.Pod(m_now);
    ar.Pod(m_masterSpillover);
    ar.Pod(m_slaveSpillover);
    ar.Pod(m_cpuBus);
    ar.Pod(m_secondAsked);
    ar.Pod(m_clock);
    ar.Pod(m_clock352);
    ar.Pod(slaveEnabled);
    ar.Pod(m_scu);
    ar.Pod(m_busTimes);
    ar.Pod(m_smpc);
    ar.Pod(m_vdp);
    ar.Pod(m_vramTaken);
    ar.Pod(m_vramLine);
    ar.Vec(m_kept);
    ar.Pod(swaps);
    ar.Pod(eeprom.s);
    ar.Pod(m_io);
    if (m_cipher) {
        ar.Pod(m_cipherRegisters);
        ar.Pod(m_cipher->s);
    }
    ar.Pod(m_soundCpuEnabled);
    ar.Pod(m_soundCpuSpillover);
    ar.Pod(m_sampleDue);
    ar.Pod(m_sampleFraction);
    masterSH2.Serialize(ar);
    slaveSH2.Serialize(ar);
    m_soundCpu.Serialize(ar);
    m_sound->Serialize(ar);
    m_drawing->Renderer().Serialize(ar);
    ar.Mark(0x454E444D);
    if (!ar.Saving()) {
        m_drawing->Renew();
        m_drawing->Renderer().ShowAgain(); // (what is on the screen goes back as well: rewind, the practice point)
        // (the RAM vectors keep their place, but in case: what points into them)
        ramHigh = m_ramHigh.data();
        ramLow = m_ramLow.data();
        m_soundCode.Renew();
        code.Renew(); // (work RAM is other RAM now: translations are compared with it again)
    }
}

} // namespace mare::stv::machine
