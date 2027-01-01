// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The board's video side as the game observes it, without the PowerVR2 model (docs/VIDEO.md, "The model out of the
// default path"). With the frame taken from the graphics library (video/native_video.h), what is left of the video
// chip that the game's code can see is small:
//
//   - its register file: what the CPU writes and reads back (the library reads TA_LIST_INIT after starting a list, the
//     display timing is read from it by the board), stored as the board stores it (the registers that start
//     something are not kept; ID, revision and SPG_STATUS are read-only);
//   - the TA's list-end interrupts: which list a 32-byte packet into the polygon path ends. Only each packet's control
//     word is looked at (a header opens a list of its type; an end-of-list packet ends the open one, raising its ISTNRM
//     bit; the second half of a 64-byte vertex or header is passed over): nothing is kept, parsed into polygons or
//     stored;
//   - Kamui's render-end wait (the library spinning on its own event counter in RAM until the render-end interrupt
//     moves it on), run in C++: the whole iterations a run of the CPU has room for are done at once, leaving RAM,
//     registers and cycles as the guest's loop would (see Wait in native_board.cpp).
//
// The render-end, DMA-end and display interrupts were never the model's (machine/naomi.cpp schedules them), and
// video memory is plain memory (the native frame's: machine/naomi.cpp writes there what the bus writes).
#pragma once

#include "../machine/pvr.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace naomicomp {

class Archive;
class SH4;

namespace video {

class NativeBoard {
public:
    // The PVR's registers (offsets from 0x005F8000), as Pvr::regs
    std::array<uint32_t, 0x2000 / 4> regs{};
    uint32_t Read(uint32_t offset, unsigned line, bool inVblank) const;
    // Stores a written value as the board keeps it; what the write sets off (the same as Pvr::WriteRegister's)
    Pvr::Action Write(uint32_t offset, uint32_t value);

    // A 32-byte packet into the TA's polygon path: the ISTNRM bit of the list it ends, or -1
    int Packet(const uint32_t *packet);
    // Where the TA is in the stream (handed to and from the model when they take turns)
    Pvr::TaState ta;

    // Kamui's render-end wait in C++, if game.cfg's video_render_wait and video_event_poll are the code known
    void InstallWait(SH4 &cpu, const std::map<std::string, std::string> &config);
    uint64_t waitCalls = 0, waitIterations = 0; // (runs of the loop done in C++, and the iterations they stood for)

    void Serialize(Archive &ar);

private:
    static bool Wait(SH4 &cpu, void *self);
    uint32_t m_wait = 0, m_poll = 0;           // (the routines' addresses; 0: not installed)
    std::vector<uint8_t> m_waitCode, m_pollCode; // (their bytes as recognised: checked at each call)
    // One iteration's cycles, measured from the guest's own iterations (two in a row the same)
    uint64_t m_lastCycles = 0, m_iterationCycles = 0, m_candidate = 0;
    uint32_t m_lastStack = 0, m_lastCount = 0;
};

} // namespace video
} // namespace naomicomp
