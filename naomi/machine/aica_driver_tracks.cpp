// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// The driver's sequencer (aica_driver.h): 16 tracks, each playing a sequence from a bank (a sound effect or a voice
// is one: A9 set sound starts it). A track's events are MIDI messages it puts in the command queue like the SH-4's;
// its clock runs in the interrupt (a tempo taken from its time each tick), its events in the main loop. Also the
// sequencer's own commands (A0 to the sequencer, A8-AD) and the ports (not used by these games).
#include "aica_driver.h"
#include "aica_driver_layout.h"

namespace naomicomp {

using namespace aicadriver;

// Track (0x30 bytes): +0 flags (0x80 playing, 0x20 waiting for another, 0x02 fading, 0x08/0x10 a fade to come at
// the end of the list, 0x01 held), +1 how its events go out (0x40 the queue, 0x20 the out queue; low bits its
// channel), +2 the slot (port) of its commands, +3 the running status, +4 its tempo (16.16 per tick), +8 the
// command that started it, +0xC its sequence, +0x10 its list (0xFF000000: none), +0x14 the time to its next event
// (16.16 ticks), +0x18 where it is, +0x1C its level (fades; 0x7F0000 full), +0x20 the fade's step, +0x24 the level
// last sent, +0x28 its sound number, +0x29 its priority

// 6810 (in the interrupt): the tracks' time runs on, their fades move
void AicaDriver::ClockTracks() {
    const uint32_t clock = work + version.clock;
    SetW(clock + 0xC, W(clock + 0xC) + 1);
    int32_t late = static_cast<int32_t>(W(clock + 8));
    if (late > 0) {
        SetW(clock + 8, static_cast<uint32_t>(late - 1));
        return;
    }
    for (;;) {
        for (uint32_t t = work + version.tracks, n = 0; n < 16; n++, t += 0x30) {
            const uint8_t f = B(t);
            spent += 6;
            if (!(f & 0x80) || (f & 1) || (f & 0x20)) {
                continue;
            }
            SetW(t + 0x14, W(t + 0x14) - W(t + 4));
            if (f & 2) {
                int32_t level = static_cast<int32_t>(W(t + 0x1C) + W(t + 0x20));
                if (level < 0) {
                    level = 0;
                }
                if (level > 0x7F0000) {
                    level = 0x7F0000;
                }
                SetW(t + 0x1C, static_cast<uint32_t>(level));
            }
            spent += 10;
        }
        if (!late) {
            return;
        }
        late++;
        SetW(clock + 8, static_cast<uint32_t>(late));
        late = 0;
    }
}

// A track's message out: to the command queue and/or the out queue
void AicaDriver::Emit(uint32_t flags, uint32_t command) {
    seen.push_back({'E', command});
    if (flags & 0x40) {
        Enqueue(command);
    }
    if (flags & 0x20) {
        OutPush(command);
    }
}

// 68D8: each track whose time has come plays its events (until one with a wait)
void AicaDriver::StepTracks() {
    spent += 8;
    for (uint32_t t = work + version.tracks, n = 0; n < 16; n++, t += 0x30) {
        spent += 8;
        uint8_t f = B(t);
        if (!f || (f & 1) || (f & 0x20)) {
            continue;
        }
        if (f & 2) {
            // Its fade: the level sent when it has changed (controller 0x1C); out at nothing, done at full
            const uint32_t level = W(t + 0x1C) & 0x7F0000;
            if (level != W(t + 0x24)) {
                SetW(t + 0x24, level);
                Emit(B(t + 1), 0xA01C0000u | (level >> 8) | B(t + 2));
                if (!level) {
                    StopTrack(t);
                    continue;
                }
                if (level == 0x7F0000) {
                    f &= ~6;
                    SetB(t, f);
                }
            }
        }
        uint32_t flags = B(t + 1);
        if (static_cast<int32_t>(W(t + 0x14)) >> 16 > 0) {
            continue;
        }
        spent += 40;
        PlayEvents(t, flags);
    }
}

void AicaDriver::PlayEvents(uint32_t t, uint32_t flags) {
    uint32_t at = W(t + 0x18);
    for (;;) {
        uint8_t status = B(at);
        if (status == 0xFF) {
            // (6A84) the end of a block: the list goes on
            uint32_t list = W(t + 0x10);
            if (list == 0xFF000000) {
                StopTrack(t);
                return;
            }
            bool play = false;
            while (!play) {
                // (6A90)
                const uint32_t word = W(list);
                list += 4;
                const uint32_t op = word >> 24, arg = word & 0xFFFFFF;
                if (op == 0) {
                    SetW(t + 0x10, list);
                    at = arg + W(t + 0xC);
                    play = true;
                } else if (op == 0x80) {
                    // A message of the list's own
                    uint32_t command = B(t + 2) | (arg << 8);
                    if ((command >> 24) == 0xA0 && TrackCommand(t, command, flags)) {
                        SetB(t, 0);
                        return;
                    }
                    Emit(flags, command);
                    uint8_t f = B(t);
                    if (f & 0x18) {
                        // (6B14) the fade to come: in (from nothing) or out
                        uint32_t c = 0xA01C0000u;
                        if (f & 8) {
                            f ^= 0xA;
                        } else {
                            f ^= 0x10;
                            c |= 0x7F00;
                        }
                        SetB(t, f);
                        Emit(flags, c | B(t + 2));
                    }
                } else if (op == 0x90) {
                    list = W(t + 0xC) + arg; // (a jump in the list)
                } else {
                    at = W(t + 0xC) + arg;
                    if (!arg) {
                        StopTrack(t);
                        return;
                    }
                    SetW(t + 0x10, 0xFF000000);
                    play = true;
                }
            }
            continue;
        }
        if (status & 0x80) {
            at++;
            SetB(t + 3, status);
        } else {
            status = B(t + 3);
        }
        uint32_t command = static_cast<uint32_t>(status) << 24;
        uint8_t data = B(at++);
        command |= (data & 0x7Fu) << 16;
        switch ((status & 0x70) >> 4) {
        case 0: case 4: break; // (note off, program: one byte)
        case 5:
            // (a note with its velocity and length, on tracks that send them so)
            if (flags & 0x80) {
                command &= ~0x40000000u;
                data = B(at++);
                command |= static_cast<uint32_t>(data) << 8;
                data = B(at++);
                command |= (data & 0x7Fu) << 4;
            }
            break;
        case 6:
            command &= ~0xFF0000u;
            command |= (data & 0x7Fu) << 8;
            break;
        default:
            data = B(at++);
            command |= (data & 0x7Fu) << 8;
            break;
        }
        command |= B(t + 2);
        if ((command >> 24) == 0xA0 && TrackCommand(t, command, flags)) {
            SetB(t, 0);
            return;
        }
        Emit(flags, command);
        spent += 30;
        if (data & 0x80) {
            continue; // (another event at once)
        }
        // The wait to the next: one byte, or two
        uint32_t wait = B(at++);
        if (wait & 0x80) {
            wait = (B(at++) | (wait << 7)) & ~0x4000u;
        }
        SetW(t + 0x14, W(t + 0x14) + (wait << 16));
        SetW(t + 0x18, at);
        return;
    }
}

// 6BCC: a track's own A0 messages (data 1: 0 how it sends, 0x20 let waiting tracks go, 0x24 a value for the SH-4);
// true: the track ends here. `flags` may change; the message goes out marked (0x80).
bool AicaDriver::TrackCommand(uint32_t t, uint32_t &command, uint32_t &flags) {
    command |= 0x80;
    const uint32_t what = (command >> 16) & 0x7F;
    if (what == 0) {
        const int32_t how = static_cast<int32_t>((command >> 8) & 0x7F) - 0xC;
        if (how >= 0 && how < 3) {
            flags |= how == 0 ? 0x40 : how == 1 ? 0x20 : 0x60;
            SetB(t + 1, static_cast<uint8_t>(flags));
        }
        return false;
    }
    if (what == 0x24) {
        const uint32_t to = ip + 0x1B0;
        if (!W(to)) {
            SetW(to, (command >> 8) & 0x7F);
        }
        return false;
    }
    if (what != 0x20) {
        return false;
    }
    const uint32_t up = (command >> 8) & 0xFF;
    if (!up) {
        return false;
    }
    bool ends = false;
    const uint8_t sound = B(t + 0x28);
    for (uint32_t o = work + version.tracks, n = 0; n < 16; n++, o += 0x30) {
        if (o == t) {
            continue;
        }
        uint8_t f = B(o);
        if (!(f & 0x80) || !(f & 0x20) || B(o + 0x28) != sound || up > B(o + 0x29)) {
            continue;
        }
        SetB(o, f & ~0x20);
        const uint8_t other = B(o + 1);
        if (flags & 0x80) {
            if ((other & 0x80) && (other & 0x1F) == (flags & 0x1F)) {
                ends = true;
            }
        } else if (!(other & 0x80) && B(o + 2) == B(t + 2)) {
            ends = true;
        }
    }
    return ends;
}

// 6B84 (6D20): a track ends; the tracks waiting on its sound (to play after it) end too
void AicaDriver::StopTrack(uint32_t t) {
    const uint8_t sound = B(t + 0x28);
    for (uint32_t o = work + version.tracks, n = 0; n < 16; n++, o += 0x30) {
        if (o == t) {
            continue;
        }
        const uint8_t f = B(o);
        if ((f & 0x80) && (f & 0x20) && B(o + 0x28) == sound) {
            SetB(o, 0);
        }
    }
    SetB(t, 0);
}

// 6D6C: the sequencer's commands: A0 (stopping tracks, fades), any other a sound to start (71CC)
void AicaDriver::SequencerCommand(uint32_t command) {
    seen.push_back({'S', command});
    if ((command >> 24) != 0xA0) {
        StartSound(command);
        return;
    }
    const uint32_t what = (command >> 16) & 0xFF;
    if (what > 0x0A) {
        return;
    }
    switch (what) {
    case 0x00: StopTracks(command); break;
    case 0x09: {
        // (6F70) the fade rate for the next sound of a slot
        const uint32_t clock = work + version.clock;
        SetB(clock, command & 7);
        SetW(clock + 4, FadeRate(command));
        break;
    }
    case 0x0A: {
        // (6FA8) the first music track of the slot fades out
        for (uint32_t t = work + version.tracks, n = 0; n < 16; n++, t += 0x30) {
            const uint8_t f = B(t);
            if (!f || (B(t + 1) & 0x80) || (command & 0xFF) != B(t + 2)) {
                continue;
            }
            SetB(t, f | 6);
            SetW(t + 0x20, 0 - FadeRate(command));
            return;
        }
        break;
    }
    case 0x02: case 0x03: HoldTracks(command, what == 2); break;
    default: break;
    }
}

// (7028 / 7078) the first music track of the slot (data 3) held, or let go
void AicaDriver::HoldTracks(uint32_t command, bool hold) {
    for (uint32_t t = work + version.tracks, n = 0; n < 16; n++, t += 0x30) {
        const uint8_t f = B(t);
        if (!f || (B(t + 1) & 0x80) || (command & 0xFF) != B(t + 2)) {
            continue;
        }
        SetB(t, hold ? f | 1 : f & 0xFE);
        return;
    }
}

// (70CC) a fade's step per tick, from a table by data 2
uint32_t AicaDriver::FadeRate(uint32_t command) {
    const uint32_t word = W(version.fadeRates + ((command & 0x7E00) >> 7));
    return (command & 0x100) ? word >> 16 : word & 0xFFFF;
}

// 6DBC: A0 00 xx to the sequencer: which tracks stop (all, music, effects, a slot's ...)
void AicaDriver::StopTracks(uint32_t command) {
    const uint32_t what = (command >> 8) & 0xFF;
    const uint32_t slot = command & 7;
    const bool marked = command & 0x80;
    auto each = [&](auto stop) {
        for (uint32_t t = work + version.tracks, n = 0; n < 16; n++, t += 0x30) {
            if (stop(t)) {
                SetB(t, 0);
            }
        }
    };
    auto music = [&](uint32_t t) { return !(B(t + 1) & 0x80); };
    switch (what) {
    case 0x01: // (6E3C) all tracks, or (marked) all but the slot's music
        if (!marked) {
            for (uint32_t t = work + version.tracks, n = 0; n < 16; n++, t += 0x30) {
                SetW(t, 0);
            }
        } else {
            each([&](uint32_t t) { return B(t + 2) != slot || !music(t); });
        }
        break;
    case 0x02: // (6E74)
        if (!marked) {
            each(music);
        } else {
            each([&](uint32_t t) { return music(t) && B(t + 2) != slot; });
        }
        break;
    case 0x03: each([&](uint32_t t) { return !music(t); }); break; // (6EBC)
    case 0x11: // (6ED8)
        if (!marked) {
            each([&](uint32_t t) { return B(t + 2) == slot; });
        } else {
            each([&](uint32_t t) { return B(t + 2) == slot && !music(t); });
        }
        break;
    case 0x12: // (6F20)
        if (!marked) {
            each([&](uint32_t t) { return B(t + 2) == slot && music(t); });
        }
        break;
    case 0x13: // (6F48)
        each([&](uint32_t t) { return B(t + 2) == slot && (W(t) & 0x8000); });
        break;
    case 0x18: case 0x19: break;
    default: break;
    }
}

// 71CC: a sound started (data 2 of set data 1, from the first slot's bank that has the set): a track for it (its own
// again if it is playing and may restart, or a free one), and the tracks stepped at once
void AicaDriver::StartSound(uint32_t command) {
    uint32_t slot = 0, sets = 0;
    uint32_t entry = 0;
    bool found = false;
    for (; slot < 8 && !found; slot++) {
        const uint32_t bank = W(Slot(slot));
        if (!bank) {
            continue;
        }
        sets = bank + W(bank + 0x2C);
        int32_t left = B(sets);
        for (uint32_t at = sets + 4; left >= 0; left--, at += 4) {
            entry = W(at);
            if ((entry >> 16) == (command >> 16)) {
                found = true;
                break;
            }
        }
    }
    if (!found) {
        return;
    }
    slot--;
    const uint32_t set = sets + (entry & 0xFFFF);
    const uint32_t count = B(set);
    const uint32_t sound = (command & 0xFF00) >> 8;
    if (count < sound) {
        return;
    }
    uint32_t at = W(set + 4 + sound * 4);
    if (!at) {
        return;
    }
    uint32_t seq = sets + at;
    uint8_t kind = B(seq);
    uint8_t priority = 0, number = 0, mode;
    uint32_t list = 0;
    uint32_t track = 0;
    const uint32_t tracks = work + version.tracks;
    if (kind & 0x80) {
        // A sound effect with a channel (low bits) and a number
        mode = 0x80;
        seq++;
        number = B(seq);
        if (number & 0x80) {
            number = 0;
            if (kind & 0x10) {
                // (7324) on a channel's track already playing
                for (uint32_t t = tracks, n = 0; n < 16; n++, t += 0x30) {
                    if (B(t) && (B(t + 1) & 0xF) == (kind & 0xFu)) {
                        track = t;
                        break;
                    }
                }
            }
        } else {
            if (!(kind & 0x10)) {
                for (uint32_t t = tracks, n = 0; n < 16; n++, t += 0x30) {
                    if (B(t) && B(t + 0x28) == number) {
                        mode = 0xA0;
                    }
                }
            } else {
                for (uint32_t t = tracks, n = 0; n < 16; n++, t += 0x30) {
                    const uint8_t f = B(t);
                    if (!f) {
                        continue;
                    }
                    const uint8_t other = B(t + 1), its = B(t + 0x28);
                    if ((other & 0x80) && (other & 0xF) == (kind & 0xFu)) {
                        if (number != its || (f & 0x20)) {
                            SetB(t, 0);
                        } else {
                            mode = 0xA0;
                        }
                    } else if (number == its) {
                        mode = 0xA0;
                    }
                }
            }
            seq++;
            priority = B(seq);
            seq++;
        }
    } else {
        // Music (a sequence with a list)
        mode = 0x90;
        list = seq + 1;
        number = B(list++);
        if (!number) {
            list += 2;
            for (uint32_t t = tracks, n = 0; n < 16; n++, t += 0x30) {
                if (B(t) && B(t + 2) == slot) {
                    track = t;
                    break;
                }
            }
        } else {
            for (uint32_t t = tracks, n = 0; n < 16; n++, t += 0x30) {
                const uint8_t f = B(t);
                if (!f) {
                    continue;
                }
                const uint8_t its = B(t + 0x28);
                if (B(t + 2) == slot && !(B(t + 1) & 0x80)) {
                    if (number != its || (f & 0x20)) {
                        SetB(t, 0);
                    } else {
                        mode = 0xB0;
                    }
                } else if (number == its) {
                    mode = 0xB0;
                }
            }
            priority = B(list);
            list += 2;
        }
    }
    if (!track) {
        for (uint32_t t = tracks, n = 0; n < 16; n++, t += 0x30) {
            if (!B(t)) {
                track = t;
                break;
            }
        }
    }
    if (!track) {
        for (uint32_t t = tracks, n = 0; n < 16; n++, t += 0x30) {
            if (B(t + 1) & 0x80) {
                track = t;
                break;
            }
        }
    }
    if (!track) {
        Dropped("no track free for a sound (the ARM waits forever there, 743C): dropped");
        return;
    }
    // (7440)
    const uint32_t t = track;
    SetB(t + 1, kind);
    SetB(t + 2, static_cast<uint8_t>(slot));
    SetW(t + 4, 0x10000);
    SetW(t + 8, command & ~0xF0000000u);
    SetW(t + 0x14, 0);
    SetB(t + 0x28, number);
    SetB(t + 0x29, priority);
    SetB(t, mode);
    if (kind & 0x80) {
        SetW(t + 0x10, 0xFF000000);
        SetW(t + 0x18, seq);
    } else {
        SetW(t + 0xC, seq);
        SetW(t + 0x10, list);
        SetW(t + 0x18, version.emptySequence);
        const uint32_t clock = work + version.clock;
        const uint32_t rate = W(clock + 4);
        if (rate && B(clock) == slot) {
            // (7498) the fade-in asked for (A0 09)
            SetB(t, B(t) ^ 0x18);
            SetW(t + 0x20, rate);
            SetW(t + 0x1C, 0);
            SetW(t + 0x24, 0);
            SetW(clock + 4, 0);
        } else {
            SetW(t + 0x1C, 0x7F0000);
            SetW(t + 0x24, 0x7F0000);
        }
    }
    spent += 200;
    StepTracks();
}

// ---- The ports (not used by these games' sounds) ----

// 6428: every port closed
void AicaDriver::StopPorts() {
    for (uint32_t n = 0; n < 16; n++) {
        const uint32_t port = work + kPorts + n * 0x60;
        uint32_t e = port + 0x20;
        uint32_t left = 16;
        if (B(port) & 0x80) {
            SetB(port, B(port) & 0x7F);
        } else {
            e += 4;
            left--;
        }
        for (; left; left--, e += 4) {
            if (!(B(e) & 0x80)) {
                continue;
            }
            for (uint32_t o : {2u, 3u}) {
                const uint8_t v = B(e + o);
                if (v != 0xFF) {
                    EndVoice(v); // 64CC
                }
            }
            SetW(e, 0xFFFF0000);
        }
    }
}

// 5CB0
void AicaDriver::ClosePort(uint32_t) {
    Unprovided("a port closed (5CB0)");
}

// 66D4: a voice taken from a port's note forgets it
void AicaDriver::LeavePort(uint32_t v) {
    const uint32_t state = Voice(v);
    if (!(B(state) & 4)) {
        return;
    }
    const uint32_t port = work + kPorts + B(state + 0x12) * 0x60;
    if (!(B(port) & 0x80)) {
        return;
    }
    for (uint32_t e = port + 0x20, n = 0; n < 16; n++, e += 4) {
        bool hit = false;
        if (B(e + 2) == v) {
            SetB(e + 2, 0xFF);
            hit = true;
        } else if (B(e + 3) == v) {
            SetB(e + 3, 0xFF);
            hit = true;
        }
        if (hit) {
            if ((W(e) & 0xFFFF0000) == 0xFFFF0000) {
                SetB(e, B(e) & 0x7F);
            }
            return;
        }
    }
}

} // namespace naomicomp
