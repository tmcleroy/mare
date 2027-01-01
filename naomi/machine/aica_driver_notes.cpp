// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// The driver's commands (aica_driver.h): the MIDI channel messages (notes, controllers, programs, pitch bend) on
// the channels a bank's programs were given, its own system commands (A0-A2: the streams among them), and how a note
// becomes a voice: its tone found in the bank, a voice taken (or another taken from), its ~17 registers written.
#include "aica_driver.h"
#include "aica_driver_layout.h"

#include <cstdio>
#include <cstdlib>

namespace naomicomp {

using namespace aicadriver;

// ---- The handlers the driver runs over voices, channels and slots ----

void AicaDriver::StoreHandler(Handler h) {
    SetW(ip + 0xE8, version.handlers[static_cast<unsigned>(h)]);
}

// 2664: over the playing voices (not being let go) whose command matches this one under `mask` (all, for 0)
void AicaDriver::ForMatchingVoices(Handler h, uint32_t mask) {
    StoreHandler(h);
    for (uint32_t v = 0; v < 64; v++) {
        const uint32_t state = Voice(v);
        const uint8_t f = B(state);
        spent += 6;
        if (!(f & 0x80) || (f & 0x14)) {
            continue;
        }
        if (mask && (W(state + 4) & mask) != (W(ip + 0xE0) & mask)) {
            continue;
        }
        Call(h, v, 0);
    }
}

// (1.78f, 2804: the controllers') over the voices in use by their lists, the music's then the sound effects', while
// fewer than 40 are in use (the music's as they are; the sound effects' not being let go); otherwise as 2664
void AicaDriver::ForListedVoices(Handler h, uint32_t mask) {
    if (B(ip + 0x100) >= 40) {
        ForMatchingVoices(h, mask);
        return;
    }
    StoreHandler(h);
    auto matches = [&](uint32_t state) { return !mask || (W(state + 4) & mask) == (W(ip + 0xE0) & mask); };
    if (B(ip + 0x104)) {
        for (uint32_t v = B(ip + 0x105);;) {
            const uint32_t state = Voice(v);
            spent += 6;
            if (matches(state)) {
                Call(h, v, 0);
            }
            v = B(state + 0x11);
            if (v == 0xFF) {
                break;
            }
        }
    }
    if (!B(ip + 0x108)) {
        return;
    }
    for (uint32_t v = B(ip + 0x109);;) {
        const uint32_t state = Voice(v);
        spent += 6;
        if (!(B(state) & 0x14) && matches(state)) {
            Call(h, v, 0);
        }
        v = B(state + 0x11);
        if (v == 0xFF) {
            break;
        }
    }
}

// The voices a controller changes: those of its channel and port (1.78f: by their lists)
void AicaDriver::ForControllerVoices(Handler h) {
    if (version.late) {
        ForListedVoices(h, 0x0F000007);
    } else {
        ForMatchingVoices(h, 0x0F000007);
    }
}

// 2644: (all voices, or the command's slot's)
void AicaDriver::ForVoicesOfCommand(Handler h) {
    ForMatchingVoices(h, (W(ip + 0xE0) & 8) ? 0 : 7);
}

// 2C3C: the command's row in its slot's channel map (by its port's slot and its MIDI channel)
uint32_t AicaDriver::MapRow(uint32_t command) {
    return work + kSlotChannels + (command & 7) * 0x40 + ((command >> 24) & 0xF) * 4;
}

// 25A0: over the (up to four) channels of the command's MIDI channel
void AicaDriver::ForCommandChannels(Handler h) {
    StoreHandler(h);
    const uint32_t row = MapRow(W(ip + 0xE0));
    for (uint32_t i = 0; i < 4; i++) {
        const uint8_t c = B(row + i);
        if (c == 0xFF) {
            return;
        }
        Call(h, 0, c);
    }
}

// 24E0: over a slot's channels (each group of four up to its first free place)
void AicaDriver::ForMapChannels(Handler h, uint32_t map, uint32_t slot) {
    for (uint32_t group = 0; group < 0x40; group += 4) {
        for (uint32_t i = group; i < group + 4; i++) {
            const uint8_t c = B(map + i);
            if (c == 0xFF) {
                break;
            }
            Call(h, slot, c);
        }
    }
}

// 2498 / 252C: over every slot's channels, or the command's slot's
void AicaDriver::ForAllChannels(Handler h) {
    StoreHandler(h);
    for (uint32_t s = 0; s < 8; s++) {
        if (W(Slot(s))) {
            ForMapChannels(h, work + kSlotChannels + s * 0x40, Slot(s));
        }
    }
}
void AicaDriver::ForSlotChannels(Handler h) {
    StoreHandler(h);
    const uint32_t s = W(ip + 0xE0) & 7;
    ForMapChannels(h, work + kSlotChannels + s * 0x40, Slot(s));
}
// 246C: (all slots' channels, or the command's slot's)
void AicaDriver::ForChannelsOfCommand(Handler h) {
    if (W(ip + 0xE0) & 8) {
        ForAllChannels(h);
    } else {
        ForSlotChannels(h);
    }
}
// 25E8: over the channels of data 2's MIDI channel in the command's slot
void AicaDriver::ForMidiChannel(Handler h) {
    StoreHandler(h);
    const uint32_t command = W(ip + 0xE0);
    const uint32_t row = work + kSlotChannels + (command & 7) * 0x40 + ((command >> 8) & 0xF) * 4;
    for (uint32_t i = 0; i < 4; i++) {
        const uint8_t c = B(row + i);
        if (c == 0xFF) {
            return;
        }
        Call(h, 0, c);
    }
}

// 23DC: over every slot in use, or the command's slot
void AicaDriver::ForSlotsOfCommand(Handler h, uint32_t arg) {
    if (W(ip + 0xE0) & 8) {
        for (uint32_t s = 0; s < 8; s++) {
            if (W(Slot(s))) {
                Call(h, s, arg);
            }
        }
    } else {
        Call(h, W(ip + 0xE0) & 7, arg);
    }
}

void AicaDriver::Call(Handler h, uint32_t a, uint32_t b) {
    switch (h) {
    // (voices: a the voice)
    case Handler::EndSlotVoice: // 190C
        if ((W(Voice(a) + 4) & 7) == b) {
            EndVoice(a);
        }
        break;
    case Handler::NoteOffVoice: NoteOffVoice(a); break;
    case Handler::RepitchVoice: RepitchVoice(a); break;
    case Handler::RelevelVoice: RelevelVoice(a); break;
    case Handler::PanVoice: PanVoice(a); break;
    case Handler::EndMusicVoice: // 4710
        if (!(B(Voice(a)) & 0x40)) {
            EndUnlessReleasing(a);
        }
        break;
    case Handler::EndEffectVoice: // 4720
        if (B(Voice(a)) & 0x40) {
            EndUnlessReleasing(a);
        }
        break;
    case Handler::EndAnyVoice: EndUnlessReleasing(a); break; // 4730 (4C1C)
    // (channels: b the channel)
    case Handler::NoteOffChannel: NoteOffChannel(b); break;
    case Handler::NoteOnChannel: NoteOnChannel(b); break;
    case Handler::ProgramChannel: SetB(Channel(b) + 3, (W(ip + 0xE0) >> 16) & 0xFF); break; // 3AF0
    case Handler::ToneChannel: SetW(Channel(b) + 4, W(ip + 0xEC)); break;                   // 3B0C
    case Handler::BendChannel: SetB(Channel(b) + 0x12, (W(ip + 0xE0) >> 8) & 0xFF); break;  // 3B50
    case Handler::BankChannel: SetB(Channel(b) + 2, (W(ip + 0xE0) >> 8) & 0xFF); break;     // 4B78
    case Handler::VolumeChannel: SetB(Channel(b) + 0xA, (W(ip + 0xE0) >> 8) & 0xFF); break; // 4BCC
    case Handler::PanChannel: SetB(Channel(b) + 0xB, PanPlace((W(ip + 0xE0) >> 8) & 0xFF)); break; // 4BE8
    case Handler::ResetChannel: { // 474C
        const uint32_t c = Channel(b), part = W(c + 0x1C);
        if (version.late && (B(c) & 1) && B(ip + 0xF0) == 1) {
            break; // (1.78f: the sound effects' channels kept when only the music is reset)
        }
        ResetChannel(c);
        SetB(c + 0xB, B(part + 0xB));
        SetB(c + 0xC, B(part + 0xC));
        SetB(c + 0xD, B(part + 0xD));
        break;
    }
    case Handler::LevelChannel: SetB(Channel(b) + 0x10, ChannelLevel(a, Channel(b))); break; // 4788 (a the slot)
    // (slots: a the slot number)
    case Handler::SlotLevel: SetB(Slot(a) + m_slotField, (W(ip + 0xE0) >> 8) & 0x7F); break; // 47B0
    // (the controllers)
    case Handler::ModulationChannel: SetB(Channel(b) + 0x14, (W(ip + 0xE0) >> 8) & 0xFF); break; // 4B94
    case Handler::BreathChannel: SetB(Channel(b) + 0x15, (W(ip + 0xE0) >> 8) & 0xFF); break;     // 4BB0
    case Handler::SustainChannel: SetB(Channel(b) + 0x13, (W(ip + 0xE0) >> 8) & 0xFF); break;    // 4C10
    case Handler::LfoVoice: LfoVoice(a); break;
    case Handler::SustainVoice: SustainVoice(a); break;
    case Handler::SoundOffVoice: // 4B50: a voice of the command's MIDI channel ended
        if (((W(ip + 0xE0) >> 24) & 0xF) == (B(Voice(a) + 7) & 0xF)) {
            EndVoice(a);
        }
        break;
    case Handler::SendLowChannel: { // (1.78f, 5220) the channel's effect send level (low nibble)
        const uint32_t c = Channel(b);
        SetB(c + 8, ((B(c + 8) >> 4) << 4) | ((W(ip + 0xE0) >> 8) & 0xF));
        break;
    }
    case Handler::SendHighChannel: { // (1.78f, 5254) the channel's effect input (high nibble)
        const uint32_t c = Channel(b);
        SetB(c + 8, (((W(ip + 0xE0) >> 8) & 0xF) << 4) | (B(c + 8) & 0xF));
        break;
    }
    case Handler::SendLowVoice: SendVoice(a, false); break;
    case Handler::SendHighVoice: SendVoice(a, true); break;
    case Handler::PortamentoChannel: { // (1.78f, 52A4) portamento on or off; the slide forgotten
        const uint32_t c = Channel(b);
        SetB(c + 0x21, ((W(ip + 0xE0) >> 8) & 0xFF) ? (B(c + 0x21) | 0x80) : (B(c + 0x21) & 0x7F));
        SetB(c + 0x24, 0);
        SetW(c + 0x28, 0xFFFFFFFF);
        break;
    }
    case Handler::TuneChannel: { // 47C4: a music channel's coarse tuning
        const uint32_t c = Channel(b);
        if (!(B(c) & 1)) {
            SetB(c + 0xC, ((W(ip + 0xE0) >> 8) & 0xFF) - 0x40);
        }
        break;
    }
    case Handler::EffectChannel: SetB(Channel(b) + 1, B(Channel(b) + 1) | 1); break;  // 47F0
    case Handler::MusicChannel: SetB(Channel(b) + 1, B(Channel(b) + 1) & 0xFE); break; // 480C
    case Handler::Count: break;
    }
}

// 2FFC: a pan (0-127) as one of the chip's places
uint32_t AicaDriver::PanPlace(uint32_t value) {
    return B(version.panTable + (value >> 2));
}

// 4730: a voice ended, unless it is being let go
void AicaDriver::EndUnlessReleasing(uint32_t v) {
    if (B(Voice(v)) & 0x14) {
        return;
    }
    if (version.late && (B(Voice(v) + 1) & 0x40)) {
        return; // (1.78f: a voice marked to stay)
    }
    EndVoice(v);
}

// ---- The commands (41C4) ----

void AicaDriver::Dispatch(uint32_t command) {
    seen.push_back({'D', command});
    static const bool trace = getenv("NAOMICOMP_SOUND_TRACE_COMMANDS") != nullptr; // (each command done, for checks)
    if (trace && !m_trial) {
        fprintf(stderr, "sound command %08X\n", command);
    }
    SetW(ip + 0xE0, command);
    const uint32_t status = command >> 28;
    if (status < 8) {
        return;
    }
    switch (status & 7) {
    case 0: NoteOff(); break;
    case 1: NoteOn(); break;
    case 2: SystemCommand(command); break;
    case 3: ControlChange(command); break;
    case 4: ProgramChange(); break;
    case 5: break; // (channel pressure: nothing)
    case 6: PitchBend(); break;
    case 7: break;
    }
}

// 32AC: a note off: its voices let go
void AicaDriver::NoteOff() {
    ForMatchingVoices(Handler::NoteOffVoice, 0x0F7F00F7);
    ForCommandChannels(Handler::NoteOffChannel);
}

// 32D4: a voice let go (keyed off, into the releasing list), unless it plays to its end
void AicaDriver::NoteOffVoice(uint32_t v) {
    const uint32_t state = Voice(v);
    uint8_t f = B(state);
    if (f & 8) {
        return;
    }
    if (f & 1) {
        SetB(state, f | 2); // (held by the sustain pedal)
        return;
    }
    if (f & 0x20) {
        return;
    }
    SetB(state, f | 0x20);
    EndLoop(Regs(v));
    // (21CC) a music voice moves to the releasing list
    if (!(B(state) & 0x40)) {
        Unlink(work + kMusicVoices, v);
        Append(work + kTakenVoices, v);
    }
}

// 3324: (a channel with a held note: not seen)
void AicaDriver::NoteOffChannel(uint32_t channel) {
    if (W(Channel(channel) + 0x20) & 0xC0C0) {
        Unprovided("a note off on a channel holding notes (3360)");
    }
}

// 3488: a note on (velocity 0: off): each of its channels plays it; the voices it started are keyed on together
void AicaDriver::NoteOn() {
    const uint32_t command = W(ip + 0xE0);
    if (!((command >> 8) & 0xFF)) {
        NoteOff();
        return;
    }
    const uint32_t slot = Slot(command & 7);
    SetW(ip + 0xA4, W(slot));
    SetW(ip + 0xB4, slot);
    SetB(ip + 0xA2, 0);
    SetB(ip + 0xA3, 0);
    if (version.late) {
        SetB(ip + 0xA1, 0);
    }
    ForCommandChannels(Handler::NoteOnChannel);
    KeyOnStarted(); // 2204
}

// 34DC: a channel plays the note, if the note and velocity are within its part's range: each of its tone's four
// layers can start a voice
void AicaDriver::NoteOnChannel(uint32_t c) {
    SetB(ip + 0xA0, static_cast<uint8_t>(c));
    Note n;
    n.channel = Channel(c);
    const uint32_t tones = W(n.channel + 4);
    if (!(B(n.channel) & 0x80)) {
        return;
    }
    const uint32_t part = W(n.channel + 0x1C);
    const uint8_t key = B(ip + 0xE2), velocity = B(ip + 0xE1);
    if (key < B(part + 4) || key > B(part + 5) || velocity < B(part + 6) || velocity > B(part + 7)) {
        return;
    }
    Portamento(n.channel); // 3A04
    for (uint32_t o : {8u, 0xAu, 0xCu, 0xEu}) {
        Layer(n, tones, WRot(tones + o));
    }
}

// 3594: one layer of the tone set: the tone for this key and velocity found (three kinds of map), and played
void AicaDriver::Layer(Note n, uint32_t tones, uint32_t offset) {
    offset &= 0xFFFF;
    if (!offset) {
        return;
    }
    n.layer = tones + offset;
    n.slot = W(ip + 0xB4);
    SetW(ip + 0xA8, n.layer);
    const uint8_t kind = B(W(n.channel + 4));
    const uint8_t key = B(ip + 0xE2), velocity = B(ip + 0xE1);
    if (kind == 1) {
        // (366C) a table by key
        const uint32_t map = n.layer + 0x40;
        if (key > B(map + 1)) {
            return;
        }
        const int32_t i = static_cast<int32_t>(key) - B(map);
        if (i < 0) {
            return;
        }
        const uint32_t at = WRot(map + static_cast<uint32_t>(i) * 2 + 2) & 0xFFFF;
        if (!at) {
            return;
        }
        n.tone = n.layer + at;
        SetW(ip + 0xAC, n.tone);
    } else if (kind == 2) {
        // (3630) one tone per key (and port group)
        const uint32_t count = WRot(n.layer) & 0xFFFF;
        const uint32_t i = key | ((B(ip + 0xE0) & 0xF0) << 3);
        if (i > count) {
            return;
        }
        n.tone = n.layer + 0x40 + i * 0x40;
        SetW(ip + 0xAC, n.tone);
    } else {
        // (35C8) key ranges in a list
        if (velocity < B(n.layer + 2) || velocity > B(n.layer + 3)) {
            return;
        }
        n.tone = n.layer + 0x40;
        SetW(ip + 0xAC, n.tone);
        for (int32_t left = B(n.layer); left >= 0; left--, n.tone += 0x40) {
            if (key > B(n.tone)) {
                continue;
            }
            if (!HeldNotes(n.channel)) { // 1E14
                StartNote(n);
            }
            return;
        }
        return;
    }
    // (36AC)
    if (velocity < B(n.tone + 0x20) || velocity > B(n.tone + 0x21)) {
        return;
    }
    if (Exclusive(n.tone)) { // 1FF4
        StartNote(n);
    }
}

// 1E14: (a channel in mono or legato mode: not seen)
bool AicaDriver::HeldNotes(uint32_t channel) {
    if (W(channel + 0x20) & 0xC0C0) {
        Unprovided("a note on a channel in mono or legato mode (1E54)");
        return true;
    }
    return false;
}

// 1FF4 (1.78f 219C): once per note on, what the tone's exclusive kind says about the voices of its channel and port that
// have the same kind: 0x80, those playing the same key end (205C); 0x81, those of its group end (20D8); any other, the
// note is not played while one of its group plays (2164). Says whether the note may play
bool AicaDriver::Exclusive(uint32_t tone) {
    if (B(ip + 0xA3) == 1) {
        return true;
    }
    SetB(ip + 0xA3, 1);
    const uint8_t mode = B(tone + 0x22) & 0x83;
    if (!mode) {
        return true;
    }
    const bool sameKey = mode == 0x80, ends = sameKey || mode == 0x81;
    const uint8_t group = B(tone + 0x23);
    const uint32_t kind = sameKey ? 0x8080 : ends ? 0x8180 : 0x8280;
    const uint32_t mask = sameKey ? 0x0F7F00F7 : 0x0F000007;
    const uint32_t mine = W(ip + 0xE0) & mask;
    for (uint32_t v = 0; v < 64; v++) {
        const uint32_t state = Voice(v);
        spent += 6;
        if ((W(state) & 0x8380) != kind || (W(state + 4) & mask) != mine || (!sameKey && B(state + 2) != group)) {
            continue;
        }
        if (!ends) {
            return false;
        }
        if (version.late) {
            EndLoop(Regs(B(state + 0x16))); // (1.78f: let go rather than cut)
        } else {
            EndVoice(B(state + 0x16));
        }
    }
    return true;
}

// 3A04: the channel's portamento (bit 15 of +0x20: not seen)
void AicaDriver::Portamento(uint32_t channel) {
    SetW(ip + 0xB8, 0);
    if (W(channel + 0x20) & 0x8000) {
        Unprovided("portamento (3A18)");
    }
}

// 39B8: a sound effect channel at no level plays nothing
bool AicaDriver::Silent(uint32_t channel) {
    if (!(B(channel + 1) & 1)) {
        return false;
    }
    return !B(ip + 5) || !B(channel + 0x10) || !B(channel + 0xA) || !B(ip + 0xE1);
}

// 1C74: a voice for a new note: a free one, or (for music, or sound effects under their limit) the oldest
// released voice, else the oldest music voice; a sound effect over the limit takes one of the sound effects' (1D68)
int AicaDriver::FindVoice(uint8_t flags, uint32_t priority) {
    if ((flags & 1) && B(ip + 0x108) >= B(ip + 0x114)) {
        if (!B(ip + 0x108)) {
            return -1;
        }
        const int v = LeastEffect(priority);
        if (v < 0) {
            return -1;
        }
        Unlink(work + kEffectVoices, static_cast<uint32_t>(v));
        Taken(static_cast<uint32_t>(v));
        return v;
    }
    const int free = TakeVoice();
    if (free >= 0) {
        return free;
    }
    int v;
    if (B(ip + 0x10C)) {
        v = B(ip + 0x10D);
        Unlink(work + kTakenVoices, static_cast<uint32_t>(v));
    } else if (B(ip + 0x104)) {
        v = B(ip + 0x105);
        Unlink(work + kMusicVoices, static_cast<uint32_t>(v));
    } else {
        return -1;
    }
    Taken(static_cast<uint32_t>(v));
    return v;
}

// (1CE0) a voice taken from what it played: silenced, out of its port's note; 1.78f also ends its partner (1E90) and
// makes the look at the voices' ends forget it (1F14)
void AicaDriver::Taken(uint32_t v) {
    SilenceVoice(Regs(v));
    LeavePort(v); // 66D4
    if (!version.late) {
        return;
    }
    uint8_t partner = B(Voice(v) + 0x17);
    if (partner == 0xFE) {
        partner = B(Voice(v) + 0xA);
    }
    if (partner != 0xFF) {
        EndVoice(partner);
        ForgetLook(partner);
    }
    ForgetLook(v);
}

// (1.78f, 1F14) the voice-end scan was about to look at this voice: it starts again
void AicaDriver::ForgetLook(uint32_t v) {
    if (B(ip + 0x110) == 2 && B(ip + 0x111) == v) {
        SetB(ip + 0x110, 0);
    }
}

// 1DA4 (1.78f 1F34): the sound effect to take: of those whose priority value is above the new one's, the first with the
// highest; else one with the same (1.76: the last such, and never the list's last voice; 1.78f: the first)
int AicaDriver::LeastEffect(uint32_t priority) {
    uint32_t above = 0xFF, same = 0xFF;
    uint32_t v = B(work + kEffectVoices + 1);
    for (;;) {
        if (version.late && v == 0xFF) {
            break;
        }
        const uint32_t state = Voice(v);
        const uint32_t next = B(state + 0x11), p = B(state + 3);
        if (!version.late && next == 0xFF) {
            break;
        }
        spent += 8;
        if (p == priority) {
            if (!version.late || same == 0xFF) {
                same = v;
            }
        } else if (p > priority) {
            above = v;
            priority = p;
        }
        v = next;
    }
    if (above != 0xFF) {
        return static_cast<int>(above);
    }
    return same != 0xFF ? static_cast<int>(same) : -1;
}

// 36EC: a voice started for the tone: its state, then its registers (envelope, filter, pan, send, sample, pitch,
// level, LFO); it keys on with the others of the note (2204)
void AicaDriver::StartNote(const Note &n) {
    if (Silent(n.channel)) {
        return;
    }
    const uint8_t channelFlags = B(n.channel);
    const int found = FindVoice(channelFlags, B(n.tone + 0x24) + 0x80);
    if (found < 0) {
        return;
    }
    spent += 400;
    const uint32_t v = static_cast<uint32_t>(found), r = Regs(v);
    Append((B(n.channel) & 1) ? work + kEffectVoices : work + kMusicVoices, v);
    SetB(ip + 0x160, static_cast<uint8_t>(v));
    const uint32_t state = Voice(v);
    SetW(ip + 0xB0, state);
    SetW(state + 4, W(ip + 0xE0));
    SetB(state + 9, B(ip + 0xA0));
    SetW(state + 0x1C, n.tone);
    SetW(state + 0xC, n.layer);
    uint8_t f = 0x80;
    if (B(n.channel) & 1) {
        f |= 0x40;
    }
    if (B(n.tone + 1) & 0x80) {
        f |= 8;
    }
    if (B(n.channel + 0x13)) {
        f |= 1;
    }
    SetB(state, f);
    SetB(state + 2, B(n.tone + 0x23));
    SetB(state + 3, B(n.tone + 0x24) + 0x80);
    SetB(state + 1, B(n.tone + 0x22) & (version.late ? 0xC3 : 0x83));
    const uint32_t slide = W(ip + 0xB8);
    SetW(state + 0x30, slide);
    SetB(state + 0x20, slide ? 1 : 0);
    SetB(state + 0xB, 0);
    SetB(state + 0x13, 0);
    SetW(state + 0x3C, 0);
    // The envelope (AR, D1R, D2R; RR, DL, KRS), the LFO
    const uint32_t a = WRot(n.tone + 0xC) & 0xFFFF, b = WRot(n.tone + 0xE) & 0xFFFF, lfo = WRot(n.tone + 0x30) & 0xFFFF;
    SetW(r + 0x10, a);
    SetW(r + 0x14, b);
    SetW(r + 0x1C, lfo);
    // The filter's envelope, if the tone has one
    const uint32_t flv0 = WRot(n.tone + 0x10) & 0x7FF;
    if (!flv0) {
        SetB(r + 0x28, 0x20);
    } else {
        SetW(r + 0x2C, flv0 << 2);
        for (uint32_t i = 1; i < 5; i++) {
            SetW(r + 0x2C + i * 4, (WRot(n.tone + 0x10 + i * 2) & 0x7FF) << 2);
        }
        SetW(r + 0x40, ((B(n.tone + 0x11) << 5) | (B(n.tone + 0x13) >> 3)) & 0x1F1F);
        SetW(r + 0x44, ((B(n.tone + 0x15) << 5) | (B(n.tone + 0x17) >> 3)) & 0x1F1F);
        SetB(r + 0x28, B(n.tone + 0x19) >> 3);
    }
    // Pan and direct level, the effect send
    const uint8_t pan = PanOf(n);
    SetB(r + 0x24, pan);
    SetB(ip + 0x165, pan);
    uint8_t send = B(n.tone + 7);
    if (send & 0x80) {
        send = B(n.channel + 9);
    }
    SetB(r + 0x25, send & 0xF);
    uint8_t isel = B(n.tone + 0x1E);
    isel = (isel & 0x80) ? B(n.channel + 8) : B(n.tone + 0x1F);
    SetB(r + 0x20, isel);
    // The sample
    uint32_t sample[4];
    Sample(W(ip + 0xA4), WRot(n.tone + 2) & 0xFFFF, WRot(n.tone + 4) & 0xFFFF, sample);
    SetW(r + 4, sample[0]);
    SetW(r, sample[1]);
    SetW(r + 8, sample[2]);
    SetW(r + 0xC, sample[3]);
    SetW(ip + 0x170, W(ip + 0x120));
    // Pitch and level
    uint32_t pitch;
    SetW(r + 0x18, NotePitch(n, B(ip + 0xE2), pitch)); // 3C9C
    SetW(ip + 0x168, pitch);
    const uint8_t level = NoteLevel(n, B(n.layer + 6), B(ip + 0xE1), B(n.tone + 8) >> 1);
    SetB(r + 0x29, level); // 3BC0
    SetB(ip + 0x164, level ^ 0xFF);
    const uint32_t s = W(ip + 0xB0);
    SetW(s + 0x18, W(ip + 0x168));
    SetB(s + 0x15, B(ip + 0x164));
    SetB(s + 0x14, B(ip + 0x165));
    SetB(s + 0x17, 0xFF);
    if (version.late) {
        SetB(s + 0xA, 0xFF);
    }
    Lfos(n, r); // 4C54
    Slide(W(ip + 0xB0), r);
    SetB(work + kKeyOnList + B(ip + 0xA2), B(ip + 0x160)); // 22C0
    SetB(ip + 0xA2, B(ip + 0xA2) + 1);
    if (B(W(ip + 0x170) + 8) & 0x80) {
        Unprovided("a stereo sample's second voice (3CF4)");
    }
}

// 3FC4: the voice's place between left and right: the tone's, the channel's, or the next of the layer's cycle
uint8_t AicaDriver::PanOf(const Note &n) {
    uint8_t pan = B(n.tone + 6);
    if (pan & 0x80) {
        return B(n.channel + 0xB);
    }
    pan &= 0x1F;
    uint32_t cycle = B(n.layer + 0x28) & 0x1F;
    if (!cycle) {
        return pan;
    }
    cycle--;
    uint32_t at = B(n.layer + 0x2A);
    uint32_t table = version.panCycles;
    const uint32_t count = W(table);
    table += 4;
    if (cycle > count) {
        return pan;
    }
    table += cycle << 4;
    pan = B(table + at);
    at++;
    if (at == 0x10 || B(table + at) == 0xFF) {
        at = 0;
    }
    SetB(n.layer + 0x2A, static_cast<uint8_t>(at));
    return pan;
}

// 4034: a sample's registers from the bank's sample table: SA (low, high with PCMS and LPCTL), LSA, LEA; the
// start moved on by `skip` samples
void AicaDriver::Sample(uint32_t bank, uint32_t number, uint32_t skip, uint32_t out[4]) {
    const uint32_t base = SampleBank(bank);
    uint32_t record;
    uint32_t start;
    if (number < 0x100) {
        record = version.builtInSamples + number * 16;
        start = W(record);
    } else {
        record = W(base + 0x3C) + base + (number - 0x100) * 16 + 4;
        start = WRot(record) + base;
    }
    SetW(ip + 0x120, record);
    uint32_t loop = WRot(record + 4) & 0xFFFF, end = WRot(record + 6) & 0xFFFF;
    if (skip) {
        // (40F0) in bytes, by the format
        const uint32_t format = (start & 0x1800000) >> 23;
        const uint32_t bytes = format == 0 ? skip << 1 : format == 1 ? skip : skip >> 1;
        start += bytes;
        if (start & 0x2000000) {
            if (loop) {
                loop -= skip;
                end -= skip;
            }
        } else {
            end -= skip;
        }
    }
    out[0] = start & 0xFFFF;
    out[1] = (start >> 16) & 0x7FF;
    out[2] = loop;
    out[3] = end;
}

// 411C: the bank whose samples a bank uses (its own, unless it says otherwise)
uint32_t AicaDriver::SampleBank(uint32_t bank) {
    if (W(bank + 0x50) & 0x80000000u) {
        if (B(ip) == 1) {
            return W(bank + 0x54);
        }
        Unprovided("a bank using another's samples (2E00)");
    }
    return bank;
}

// 3F18: a key's pitch for the voice (semitones in 256ths: the key from 60 for a melodic tone set, the channel's and
// tone's coarse and fine tunings, the bend), and the chip's register for it
uint32_t AicaDriver::NotePitch(const Note &n, uint32_t key, uint32_t &pitch) {
    int32_t semis = 0;
    if (B(W(n.channel + 4)) == 0) {
        semis = static_cast<int32_t>(key) - 0x3C;
    }
    int32_t p = semis << 8;
    p += static_cast<int32_t>(static_cast<uint32_t>(B(n.channel + 0xC)) << 25) >> 17;
    p += static_cast<int32_t>(static_cast<uint32_t>(B(n.tone + 0xA)) << 24) >> 16;
    p += static_cast<int32_t>(static_cast<uint32_t>(B(n.channel + 0xD)) << 25) >> 23;
    p += static_cast<int32_t>(static_cast<uint32_t>(B(n.tone + 0xB)) << 24) >> 22;
    if (B(n.tone + 0x1C)) {
        p += RandomPitch(B(n.tone + 0x1C));
    }
    p += Bend(B(n.channel + 0x12), B(n.layer + 0x21), B(n.layer + 0x22));
    pitch = static_cast<uint32_t>(p);
    return PitchRegister(pitch);
}

// 31B8: a tone's random pitch, up to its depth (in 256ths of six semitones) either way: the random number (31F0) from
// the program's own bytes in turn (from 0x510, 16 KB round), never zero, times voice 0's SA register's low byte
int32_t AicaDriver::RandomPitch(uint32_t depth) {
    const int32_t range = static_cast<int32_t>(depth * 0x600) >> 8;
    uint32_t at = W(ip + 0x3C);
    const uint32_t r = W(at + 0x510);
    at += 4;
    if (at == 0x4000) {
        at = 0;
    }
    SetW(ip + 0x3C, at);
    uint32_t a = (r >> 16) & 0xFF, b = (r >> 8) & 0xFF, c = r & 0xFF;
    a = a ? a : 39;
    b = b ? b : 17;
    c = c ? c : 47;
    const uint32_t x = a * c * b * (W(0x810004) & 0xFF);
    const int32_t random = static_cast<int8_t>((x >> 12) & 0xFF);
    return (static_cast<int32_t>(static_cast<uint32_t>(range) * static_cast<uint32_t>(random)) >> 7) & ~3;
}

// 3194: the pitch bend (0x40 the middle), by the layer's ranges up and down
int32_t AicaDriver::Bend(uint32_t bend, uint32_t up, uint32_t down) {
    int32_t b = static_cast<int32_t>(bend) - 0x40;
    if (!b) {
        return 0;
    }
    int32_t range;
    if (b > 0) {
        b++;
        range = static_cast<int32_t>(up << 8);
    } else {
        range = static_cast<int32_t>(down << 8);
    }
    return static_cast<int32_t>(static_cast<uint32_t>(b) * static_cast<uint32_t>(range)) >> 6;
}

// 3E74: a voice's attenuation (TL) from its layer's level and the velocity curve, the part's level, the channel's
// volume and level, the master level, and (for music) the slot's level
uint8_t AicaDriver::NoteLevel(const Note &n, uint32_t curve, uint32_t velocity, uint32_t toneLevel) {
    const uint32_t table = VelocityCurve(curve, n.slot);
    const uint32_t master = B(ip + 5), volume = B(n.channel + 0xA), level = B(n.channel + 0x10);
    uint32_t slotLevel = B(n.slot + 6);
    uint32_t x = B(table + velocity);
    auto scale = [&x](uint32_t by) {
        x = (by << 1) * x;
        x >>= 8;
        if (x) {
            x++;
        }
    };
    scale(toneLevel);
    scale(volume);
    scale(level);
    scale(master);
    if (!(B(n.channel) & 1)) {
        slotLevel &= 0x7F;
        scale(slotLevel);
    }
    x ^= 0xFF;
    if (x != 0xFF) {
        x >>= 1;
    }
    return static_cast<uint8_t>(x);
}

// 2CA4: a velocity curve of the bank's (128 bytes each)
uint32_t AicaDriver::VelocityCurve(uint32_t n, uint32_t slot) {
    const uint32_t bank = W(slot);
    uint32_t table = W(bank + 0x28) + bank;
    const uint32_t count = W(table);
    table += 4;
    if (n > count) {
        n = 0;
    }
    return n * 128 + table;
}

// 4C54: the tone's four modulations (by the channel's two controllers): only the LFO's depth by the modulation
// wheel is seen
void AicaDriver::Lfos(const Note &n, uint32_t r) {
    Modulation(n, r, B(n.layer + 0x10), B(n.layer + 0x11), B(n.channel + 0x14));
    Modulation(n, r, B(n.layer + 0x12), B(n.layer + 0x13), B(n.channel + 0x14));
    Modulation(n, r, B(n.layer + 0x14), B(n.layer + 0x15), B(n.channel + 0x15));
    Modulation(n, r, B(n.layer + 0x16), B(n.layer + 0x17), B(n.channel + 0x15));
}

// 4CB8
void AicaDriver::Modulation(const Note &n, uint32_t r, uint32_t what, uint32_t depth, uint32_t amount) {
    what &= 0x1F;
    if (!what || !depth) {
        return;
    }
    if (what == 0xF) {
        // (4DA0) the pitch LFO's depth (PLFOS) raised by the controller
        const uint8_t lfo = B(n.tone + 0x30);
        uint32_t d = (lfo >> 5) & 7;
        d = Raised(d, depth, amount, 7);
        SetB(r + 0x1C, static_cast<uint8_t>((lfo & 0x1F) | ((d & 7) << 5)));
    } else if (what == 0x10) {
        // (4D8C, 4DD0) the amplitude LFO's depth (ALFOS)
        const uint8_t lfo = B(n.tone + 0x30);
        const uint32_t d = Raised(lfo & 7u, depth, amount, 7);
        SetB(r + 0x1C, static_cast<uint8_t>((lfo & 0xF8) | (d & 7)));
    } else if (what == 0xA) {
        FilterModulation(n, r, depth, amount);
    }
}

// 4D28, 4DF8: the filter envelope's five levels (FLV0-4) raised; a control change sets only the last two
void AicaDriver::FilterModulation(const Note &n, uint32_t r, uint32_t depth, uint32_t amount) {
    uint32_t level[5];
    for (uint32_t i = 0; i < 5; i++) {
        int32_t v = static_cast<int32_t>((WRot(n.tone + 0x10 + i * 2) & 0x7FF) << 2) - 0xE00;
        if (v < 0) {
            v = 0;
        }
        level[i] = Raised(static_cast<uint32_t>(v), depth, amount, 0x11F7) + 0xE00;
    }
    if (((W(ip + 0xE0) >> 24) & 0xF0) == 0xB0) {
        SetW(r + 0x38, level[3]);
        SetW(r + 0x3C, level[4]);
        return;
    }
    for (uint32_t i = 0; i < 5; i++) {
        SetW(r + 0x2C + i * 4, level[i]);
    }
}

// 2F5C: a value raised towards `limit` by depth x amount (both out of 128)
uint32_t AicaDriver::Raised(uint32_t value, uint32_t depth, uint32_t amount, uint32_t limit) {
    if (amount) {
        amount++;
    }
    if (depth & 0x80) {
        // (2F94) lowered, not below nothing
        int32_t x = static_cast<int8_t>(depth);
        x = static_cast<int32_t>(static_cast<uint32_t>(x) * limit) >> 7;
        x = static_cast<int32_t>(static_cast<uint32_t>(x) * amount) >> 7;
        const int32_t v = static_cast<int32_t>(value + static_cast<uint32_t>(x));
        return v < 0 ? 0 : static_cast<uint32_t>(v);
    }
    if (depth) {
        depth++;
    }
    uint32_t x = (limit * depth) >> 7;
    x = (amount * x) >> 7;
    value += x;
    return value > limit ? limit : value;
}

// 2204: the voices the note started keyed on: KYONB on each, then KYONEX with the last
void AicaDriver::KeyOnStarted() {
    const uint8_t count = B(ip + 0xA2);
    if (!count) {
        return;
    }
    uint32_t list = work + kKeyOnList;
    SetB(list + count, 0xFF);
    uint32_t r = 0;
    for (;;) {
        const uint8_t v = B(list++);
        if (v == 0xFF) {
            break;
        }
        r = Regs(v);
        SetB(Voice(v) + 8, B(list));
        SetB(r + 1, B(r + 1) | 0x40);
        if (version.late) {
            MonoPan(r);
        }
        const uint8_t lfo = B(r + 0x1D);
        if (lfo & 0x80) {
            SetB(r + 0x1D, lfo & 0x7F);
        }
    }
    SetB(r + 1, B(r + 1) | 0xC0);
}

// 3A78: a program change: the channels' program number, and their tone set from the bank
void AicaDriver::ProgramChange() {
    ForCommandChannels(Handler::ProgramChannel);
    const uint32_t command = W(ip + 0xE0);
    const uint32_t slot = Slot(command & 7);
    const uint8_t c = B(MapRow(command));
    if (c == 0xFF) {
        return;
    }
    const uint32_t tones = FindTone(slot, Channel(c));
    if (!tones) {
        return;
    }
    SetW(ip + 0xEC, tones);
    ForCommandChannels(Handler::ToneChannel);
}

// 3B28: a pitch bend: the channels' bend, the playing voices re-pitched
void AicaDriver::PitchBend() {
    ForCommandChannels(Handler::BendChannel);
    ForMatchingVoices(Handler::RepitchVoice, 0x0F000007);
}

// 3CB4: what a playing voice was started from
AicaDriver::Note AicaDriver::NoteOf(uint32_t state) {
    Note n;
    n.tone = W(state + 0x1C);
    n.layer = W(state + 0xC);
    n.channel = Channel(B(state + 9));
    n.slot = Slot(B(state + 4) & 7);
    return n;
}

// 3C50: a voice's pitch again (its key at +6)
void AicaDriver::RepitchVoice(uint32_t v) {
    const uint32_t state = Voice(v), r = Regs(v);
    const Note n = NoteOf(state);
    uint32_t pitch;
    uint32_t reg = NotePitch(n, B(state + 6), pitch);
    SetW(state + 0x18, pitch);
    if (B(state + 0x20) & 1) {
        Slide(state, r);
        reg = PitchRegister((W(state + 0x18) + W(state + 0x30)) & ~3u);
    }
    SetW(r + 0x18, reg);
}

// 3B70: a voice's level again (its velocity at +5)
void AicaDriver::RelevelVoice(uint32_t v) {
    const uint32_t state = Voice(v), r = Regs(v);
    const Note n = NoteOf(state);
    const uint8_t level = NoteLevel(n, B(n.layer + 6), B(state + 5), B(n.tone + 8) >> 1) ^ 0xFF;
    SetB(state + 0x15, level);
    if (B(state + 0x17) != 0xFF) {
        Unprovided("a voice's level with its partner (3C04)");
    } else {
        SetB(r + 0x29, level ^ 0xFF);
    }
}

// 4ADC: a voice's pan again, if its tone follows the channel's
void AicaDriver::PanVoice(uint32_t v) {
    const uint32_t state = Voice(v);
    if (!(B(W(state + 0x1C) + 6) & 0x80)) {
        return;
    }
    const uint8_t place = static_cast<uint8_t>(PanPlace(B(ip + 0xE1)));
    SetB(state + 0x14, place);
    if (B(state + 0x17) != 0xFF) {
        Unprovided("a voice's pan with its partner (3C04)");
    } else {
        SetB(Regs(v) + 0x24, place);
    }
}

// 4C2C: a voice's modulations again (the channel's modulation or breath controller changed)
void AicaDriver::LfoVoice(uint32_t v) {
    Lfos(NoteOf(Voice(v)), Regs(v));
}

// 4B18: the sustain pedal: a voice held (or let go: keyed off if its note has ended meanwhile)
void AicaDriver::SustainVoice(uint32_t v) {
    const uint32_t state = Voice(v);
    uint8_t f = B(state) & 0xFE;
    const bool down = (W(ip + 0xE0) >> 8) & 0xFF;
    if (down) {
        f |= 1;
    }
    SetB(state, f);
    if (!down && (f & 2)) {
        EndLoop(Regs(v));
    }
}

// (1.78f, 50C0 / 50F4) a voice whose tone follows the channel's effect send: its send level or input
void AicaDriver::SendVoice(uint32_t v, bool high) {
    if (!(B(W(Voice(v) + 0x1C) + 0x1E) & 0x80)) {
        return;
    }
    const uint32_t r = Regs(v), value = B(ip + 0xE1) & 0xF, now = B(r + 0x20);
    SetB(r + 0x20, high ? (value << 4) | (now & 0xF) : ((now >> 4) << 4) | value);
}

// 48A4: control changes: bank select, volume (7; 0x27 without the voices), pan (0xA; 0x2A without the voices)
void AicaDriver::ControlChange(uint32_t command) {
    const uint32_t controller = (command >> 16) & 0xFF;
    if (controller > 0x7F) {
        return;
    }
    switch (controller) {
    case 0x00: ForCommandChannels(Handler::BankChannel); break;
    case 0x01: // modulation, breath: the voices' modulations again
    case 0x02:
        ForCommandChannels(controller == 1 ? Handler::ModulationChannel : Handler::BreathChannel);
        ForControllerVoices(Handler::LfoVoice);
        break;
    case 0x07:
        ForCommandChannels(Handler::VolumeChannel);
        ForControllerVoices(Handler::RelevelVoice);
        break;
    case 0x27: ForCommandChannels(Handler::VolumeChannel); break;
    case 0x0A:
        ForCommandChannels(Handler::PanChannel);
        ForControllerVoices(Handler::PanVoice);
        break;
    case 0x2A: ForCommandChannels(Handler::PanChannel); break;
    case 0x40:
        ForCommandChannels(Handler::SustainChannel);
        ForControllerVoices(Handler::SustainVoice);
        break;
    case 0x78: ForMatchingVoices(Handler::SoundOffVoice, 7); break; // (all sound off: the port's voices of the channel)
    case 0x0C: case 0x2C: case 0x0D: case 0x2D:
        // (1.78f) the effect send's level (0xC) or input (0xD); 0x2C / 0x2D without the voices
        if (version.late) {
            const bool high = (controller & 0xF) == 0xD;
            ForCommandChannels(high ? Handler::SendHighChannel : Handler::SendLowChannel);
            if (controller < 0x20) {
                ForControllerVoices(high ? Handler::SendHighVoice : Handler::SendLowVoice);
            }
        }
        break;
    case 0x41: // (1.78f) portamento
        if (version.late) {
            ForCommandChannels(Handler::PortamentoChannel);
        }
        break;
    default: break;
    }
}

// ---- The system commands (A0-A2) ----

void AicaDriver::SystemCommand(uint32_t command) {
    switch ((command >> 24) & 0xF) {
    case 0: Command0(command); break;
    case 1: StreamCommand(command); break;
    case 2: StreamLevel(command); break;
    case 8: case 9: case 0xA: case 0xB: case 0xC: case 0xD:
        ToSequencer();
        break;
    case 3: ExternalInput(command); break;
    case 0xE: case 0xF: break;
    case 5: case 7: PortCommand(command); break;
    default: Unprovided("a port command (A4, A6)"); break;
    }
}

// 42A8, 42B0 (1.78f 46B0, 46B8): A5 and A7, by data 1's high digit: a setting of the port in its low digit (6564)
void AicaDriver::PortCommand(uint32_t command) {
    static const uint8_t kSettings[2][8] = {{0, 8, 9, 0xA, 0xB, 0xD, 0x14, 0}, {0xC, 0xE, 0, 0, 0, 0, 0, 0}};
    const bool a7 = ((command >> 24) & 0xF) == 7;
    const uint32_t what = (command >> 20) & 7;
    const uint8_t value = static_cast<uint8_t>(command >> 8);
    if (const uint8_t setting = kSettings[a7][what]) {
        // (5D2C) kept; a port that plays starts its sound again with it (5D48)
        const uint32_t port = work + kPorts + ((command >> 16) & 0xF) * 0x60;
        if (B(port) & 0x80) {
            Unprovided("a playing port's setting (5D48)");
            return;
        }
        SetB(port + setting, value);
    } else if (!a7 && what == 7) {
        SetB(ip + 0x1C, value); // (5D60) the bank the ports' sounds are from
    } else if (!a7) {
        Unprovided("a port opened (5BE0)");
    }
}

// 43F8: what is also the sequencer's (commands not from the ring)
void AicaDriver::ToSequencer() {
    if (!(W(ip + 0xE0) & 0x40)) {
        SequencerCommand(W(ip + 0xE0));
    }
}

// 424C: A0, by data 1
void AicaDriver::Command0(uint32_t command) {
    const uint32_t what = (command >> 16) & 0xFF;
    if (what > 0x3F) {
        return;
    }
    switch (what) {
    case 0x00: Command00(command); break;
    case 0x03: case 0x06: case 0x09: case 0x0A: ToSequencer(); break;
    case 0x01:
        // (453C) the master level, every voice's level after it
        SetB(ip + 5, (command >> 8) & 0x7F);
        ForMatchingVoices(Handler::RelevelVoice, 0);
        break;
    case 0x02:
        // (4564) the music's voices ended (all slots' or the command's), and its tracks
        ForVoicesOfCommand(Handler::EndMusicVoice);
        ToSequencer();
        break;
    case 0x07:
        // (45C8) the music channels' tuning, their voices' pitch after it
        ForChannelsOfCommand(Handler::TuneChannel);
        ForVoicesOfCommand(Handler::RepitchVoice);
        break;
    case 0x04: case 0x10: case 0x05: case 0x11: {
        // (4578-4590) the music's or sound effects' level (or the scale of it) of a slot (or all), the channels' and
        // voices' after it
        m_slotField = what == 4 ? 0x14 : what == 0x10 ? 0x15 : what == 5 ? 0x16 : 0x17;
        ForSlotsOfCommand(Handler::SlotLevel, 0);
        ForChannelsOfCommand(Handler::LevelChannel);
        ForVoicesOfCommand(Handler::RelevelVoice);
        break;
    }
    case 0x18: SetB(ip + 0xA, 1); break; // (45EC) the SH-4 will load banks
    case 0x19: SelectProgram(command & 7, (command >> 8) & 0xFF); break; // 45F8
    case 0x1A: SetB(ip + 4, (command >> 8) & 0xF); break;      // (4618)
    case 0x1B: SetB(0x802800, (command >> 8) & 0xF); break;    // (462C) MVOL
    case 0x1C: {
        // (4644) a slot's level (1.78f: through a table)
        const uint32_t slot = Slot(command & 7);
        const uint32_t level = (command >> 8) & 0x7F;
        SetB(slot + 6, version.slotLevels ? B(version.slotLevels + level) : level);
        ForMatchingVoices(Handler::RelevelVoice, 7);
        break;
    }
    case 0x28: ForMidiChannel(Handler::EffectChannel); break; // (466C)
    case 0x29: ForMidiChannel(Handler::MusicChannel); break;  // (4680)
    case 0x2F: // (1.78f, 4B70) the pan law's level in mono
        if (version.late) {
            SetB(ip + 0x1E, (command >> 8) & 0xFF);
        }
        break;
    case 0x30: SetB(ip + 2, (command >> 8) & 0xF); break; // (4694) the commands taken a pass, less one
    case 0x38: {
        // (46A8) a slot's program chosen again
        const uint32_t s = (command >> 8) & 7;
        const uint8_t program = B(Slot(s) + 4);
        if (program != 0xFF) {
            SetB(Slot(s) + 4, 0xFF);
            SelectProgram(s, program);
        }
        break;
    }
    case 0x39: OutPush(0xF1000000u | (((command >> 8) & 0xFF) << 16)); break; // (46EC)
    default: break;
    }
}

// 4350: A0 00, by data 2
void AicaDriver::Command00(uint32_t command) {
    const uint32_t what = (command >> 8) & 0xFF;
    if (what > 0x3F) {
        return;
    }
    if (version.late) {
        Command00Late(what);
        return;
    }
    switch (what) {
    case 0x01:
        // (4414) everything stopped: the ports, every voice, every channel reset
        StopPorts(); // 6428
        ForMatchingVoices(Handler::EndAnyVoice, 0);
        ForAllChannels(Handler::ResetChannel);
        ToSequencer();
        break;
    case 0x03:
        ForMatchingVoices(Handler::EndEffectVoice, 0);
        ToSequencer();
        break;
    case 0x02:
        ForMatchingVoices(Handler::EndMusicVoice, 0);
        ForAllChannels(Handler::ResetChannel);
        ToSequencer();
        break;
    case 0x11:
        ForMatchingVoices(Handler::EndAnyVoice, 7);
        ForSlotChannels(Handler::ResetChannel);
        ToSequencer();
        break;
    case 0x12:
        ForMatchingVoices(Handler::EndMusicVoice, 7);
        ForSlotChannels(Handler::ResetChannel);
        ToSequencer();
        break;
    case 0x13:
        ForMatchingVoices(Handler::EndEffectVoice, 7);
        ToSequencer();
        break;
    case 0x08: case 0x09:
        // (44C8) mono or stereo
        SetB(0x802801, (B(kHeader + 0x11) & 0x7F) | (what == 9 ? 0x80 : 0));
        break;
    case 0x04: StopPorts(); break;                       // (44B8)
    case 0x0A: SetB(ip + 1, B(ip + 1) | 2); break;        // (44F0-4514) the out queue's switches
    case 0x0B: SetB(ip + 1, B(ip + 1) & 0xFD); break;
    case 0x0F: SetB(ip + 1, B(ip + 1) | 1); break;
    case 0x10: SetB(ip + 1, B(ip + 1) & 0xFE); break;
    case 0x20: SetB(ip + 0xB, 1); break;                 // (4524) the copy (08BC)
    case 0x38: SetB(ip + 0xBE, 1); break;                // (4530)
    case 0x0C: case 0x0D: case 0x0E: case 0x18: case 0x19: ToSequencer(); break;
    default: break;
    }
}

// (1.78f, 4758) A0 00 xx: as 1.76's, the resets keeping the sound effects' channels when only the music's voices
// end, and mono with a pan law
void AicaDriver::Command00Late(uint32_t what) {
    switch (what) {
    case 0x01: case 0x02: case 0x11: case 0x12: {
        const bool all = what < 0x10;
        const bool music = what == 0x02 || what == 0x12;
        if (what == 0x01) {
            StopPorts();
        }
        SetB(ip + 0xF0, music ? 1 : 0);
        ForMatchingVoices(music ? Handler::EndMusicVoice : Handler::EndAnyVoice, all ? 0 : 7);
        if (all) {
            ForAllChannels(Handler::ResetChannel);
        } else {
            ForSlotChannels(Handler::ResetChannel);
        }
        ToSequencer();
        break;
    }
    case 0x03: case 0x13:
        ForMatchingVoices(Handler::EndEffectVoice, what == 3 ? 0 : 7);
        ToSequencer();
        break;
    case 0x04: StopPorts(); break;
    case 0x08: case 0x09: {
        if (what == 8) {
            StereoEffects();
        } else {
            MonoEffects();
        }
        const uint8_t mono = what == 9 ? 0x80 : 0;
        SetB(ip + 0x1F, mono);
        SetB(0x802801, (B(kHeader + 0x11) & 0x7F) | mono);
        break;
    }
    case 0x0A: SetB(ip + 1, B(ip + 1) | 2); break;
    case 0x0B: SetB(ip + 1, B(ip + 1) & 0xFD); break;
    case 0x0F: SetB(ip + 1, B(ip + 1) | 1); break;
    case 0x10: SetB(ip + 1, B(ip + 1) & 0xFE); break;
    case 0x20: SetB(ip + 0xB, 1); break;
    case 0x21: SetB(ip + 0x1D, 0); break;
    case 0x22: SetB(ip + 0x1D, 1); break;
    case 0x38: SetB(ip + 0xBE, 1); break;
    case 0x0C: case 0x0D: case 0x0E: case 0x18: case 0x19: ToSequencer(); break;
    default: break;
    }
}

// 12EC: a slot's program chosen: its music channels freed, its effects program loaded, its parts given channels
void AicaDriver::SelectProgram(uint32_t s, uint32_t program) {
    const uint32_t slot = Slot(s);
    const uint32_t bank = W(slot);
    if (!bank) {
        return;
    }
    const uint32_t programs = W(bank + 0x20) + bank;
    if (program >= B(programs)) {
        return;
    }
    uint32_t at = WRot(programs + program * 2 + 4) & 0xFFFF;
    if (!at) {
        return;
    }
    at += programs;
    SetW(slot + 8, at);
    SetB(slot + 4, static_cast<uint8_t>(program));
    SetB(slot + 0x14, B(at + 1));
    FreeChannels(s, 1);
    // (1A18) its effects program
    const uint32_t chosen = W(slot + 8);
    const uint8_t effects = B(chosen + 4);
    uint8_t set = B(chosen + 3);
    if (set == 0xFF) {
        set = B(W(slot) + 0x12);
    }
    SelectEffects(set, effects);
    spent += 2000;
    GiveChannels(slot, W(slot + 0x10), W(slot + 8));
}

// 576C: an effects DSP program from the banks (set, number): the sends off, the DSP cleared, the delay ring
// silenced, the program and its outputs' levels loaded
void AicaDriver::SelectEffects(uint32_t set, uint32_t number) {
    if (number == 0xFF) {
        return;
    }
    if (number == 0x7F) {
        ClearEffects();
        return;
    }
    if (set == B(ip + 0x18) && number == B(ip + 0x19)) {
        return;
    }
    uint32_t programs;
    if (!FindInBanks(set, 0x12, programs)) {
        return;
    }
    const uint32_t count = W(programs);
    programs += 4;
    if (number > count) {
        return;
    }
    programs += number * 0xC24;
    for (uint32_t v = 0; v < 64; v++) {
        SetB(0x800020 + v * 0x80, 0); // (2B04) ISEL, IMXL
    }
    m_heavy += 64 * 6 + 768 * 10;
    ClearEffects();
    Fill(W(ip + 0x84) - W(ip + 0x90), W(ip + 0x90), 0x60006000); // 571C
    for (uint32_t i = 0; i < 0xC00; i += 4) {
        SetW(0x803000 + i, WRot(programs + 0x24 + i)); // 58E4
    }
    SetEffectLevels(programs);
    SetB(ip + 0x18, static_cast<uint8_t>(set));
    SetB(ip + 0x19, static_cast<uint8_t>(number));
    if (version.late) {
        Copy(programs, work + kEffectLevels, 0x20);
        if (B(ip + 0x1F) == 0x80) {
            MonoEffects();
        }
    }
    spent += 6000;
}

// 2D94: the bank (in slot order) whose byte at `field` is `id`, and the table it points at (+0x38 for effects
// programs, +0x34 otherwise)
bool AicaDriver::FindInBanks(uint32_t id, uint32_t field, uint32_t &table) {
    uint32_t bank = W(ip + 0x80);
    for (uint32_t s = 0; s < 8; s++) {
        if (W(work + kBanksRegistered + s * 4) == 0xFFFFFFFF) {
            continue; // (2DB0: an empty slot has no bank to pass, and a later slot may have one)
        }
        if (B(bank + field) == id) {
            const uint32_t at = W(bank + (field == 0x12 ? 0x38 : 0x34));
            if (!at) {
                return false;
            }
            table = bank + at;
            return true;
        }
        bank += W(bank + 8);
    }
    return false;
}

// ---- The streams (A1, A2): the music, ADPCM the SH-4 keeps refilling, on one or two looping voices ----

// 55C0: the stream a command is about (data 1's high nibble), in the header (0x60 bytes each from 0x100)
uint32_t AicaDriver::StreamOf(uint32_t command) {
    return Stream((command >> 20) & 7);
}

void AicaDriver::StreamCommand(uint32_t command) {
    switch ((command >> 16) & 0xF) {
    case 0: {
        // (5514) the streams' buffers: the room they take from the banks'
        const uint32_t size = (W(kHeader + 0x60) + (W(kHeader + 0x64) << 1)) * W(kHeader + 0x68);
        SetW(ip + 0x8C, size);
        TellFree();
        break;
    }
    case 1: StartStream(StreamOf(command)); break;
    case 2: StopStream(StreamOf(command)); break;
    case 8: case 9: case 0xA: case 0xB: case 0xC: StreamSetting(command); break;
    default: break;
    }
}

// (557C, 3118) a stream's pitch: coarse and fine, then FNS added
uint32_t AicaDriver::StreamPitch(uint32_t stream) {
    int32_t p = static_cast<int32_t>(static_cast<uint32_t>(B(stream + 0x40)) << 24) >> 16;
    p += static_cast<int32_t>(static_cast<uint32_t>(B(stream + 0x41)) << 24) >> 22;
    uint32_t pitch = PitchRegister(static_cast<uint32_t>(p)) + (WRot(stream + 0x42) & 0xFFFF);
    if (pitch & 0x400) {
        pitch += 0x800;
        pitch &= 0x7BFF;
    }
    return pitch;
}

// A1 x8-xC (50FC-51F8): a stream's coarse and fine pitch, its filter on or off and its cutoff, its resonance, its
// volume: kept in its block, given to its voices
void AicaDriver::StreamSetting(uint32_t command) {
    const uint32_t stream = StreamOf(command);
    uint32_t left = W(stream + 4), right = W(stream + 8);
    if (left) {
        left += 0x100000;
    }
    if (right) {
        right += 0x100000;
    }
    const uint32_t value = (command >> 8) & 0xFF;
    auto both32 = [&](uint32_t offset, uint32_t v) {
        if (left) {
            SetW(left + offset, v);
        }
        if (right) {
            SetW(right + offset, v);
        }
    };
    auto resonance = [&](uint32_t q) {
        if (B(stream + 0x3F) & 1) {
            q |= 0x20;
        }
        if (left) {
            SetB(left + 0x28, q);
        }
        if (right) {
            SetB(right + 0x28, q);
        }
    };
    switch ((command >> 16) & 0xF) {
    case 8: case 9:
        SetB(stream + ((command >> 16) & 1 ? 0x41 : 0x40), value - 0x40);
        both32(0x18, StreamPitch(stream));
        break;
    case 0xA: {
        // (5148) the filter off with 0; the cutoff (FLV3) from the value
        SetB(stream + 0x3F, value ? B(stream + 0x3F) & 0xFE : B(stream + 0x3F) | 1);
        uint32_t level = (value * 0x11F7) >> 7; // (2FB8)
        if (level > 0x11F7) {
            level = 0x11F7;
        }
        level += 0xE00;
        SetB(stream + 0x36, level);
        SetB(stream + 0x37, level >> 8);
        both32(0x38, level);
        resonance(B(stream + 0x3E));
        break;
    }
    case 0xB:
        SetB(stream + 0x3E, value & 0x1F);
        resonance(value & 0x1F);
        break;
    case 0xC:
        // (51F8) the stream's volume, its voices' levels after it
        SetB(stream + 1, value);
        if (left) {
            SetB(left + 0x29, StreamLevelOf(stream, B(stream + 0x51)));
            if (right) {
                SetB(right + 0x29, StreamLevelOf(stream, B(stream + 0x55)));
            }
        }
        break;
    }
}

// A3 (5648-5684): the external inputs' (the effect returns 16 and 17) level and pan
void AicaDriver::ExternalInput(uint32_t command) {
    const uint32_t what = (command >> 16) & 0xF;
    if (what > 3) {
        return;
    }
    const uint32_t input = 0x802000 + (0x10 + (what & 1)) * 4;
    const uint32_t value = (command >> 8) & 0xFF;
    if (what < 2) {
        SetB(input + 1, value & 0xF);
    } else {
        SetB(input, PanPlace(value & 0x7F));
    }
}

// 4F70: a stream started: its voice (and its right channel's), programmed and keyed on; the SH-4 is told where
// their registers are (it keys them off itself)
void AicaDriver::StartStream(uint32_t stream) {
    if (B(stream) & 0x80) {
        return;
    }
    if (version.late) {
        if (B(stream) & 0x40) {
            return; // (1.78f: still letting its voices go)
        }
        SetB(stream, 0x80);
    } else {
        SetB(stream, B(stream) | 0x80);
    }
    int v = StreamVoice(B(stream + 0x2B), B(stream + 0x18));
    if (v < 0) {
        return;
    }
    SetB(stream + 2, static_cast<uint8_t>(v));
    if (version.late) {
        SetW(Voice(static_cast<uint32_t>(v)) + 0x3C, stream);
    }
    uint32_t r = Regs(static_cast<uint32_t>(v));
    SetW(stream + 4, r - 0x100000);
    ProgramStreamVoice(stream, r, W(stream + 0xC));
    if ((B(stream + 0x29) & 3) != 1) {
        SetB(stream + 3, 0xFF);
        SetW(stream + 8, 0);
    } else {
        v = StreamVoice(B(stream + 0x2B), B(stream + 0x18));
        if (v < 0) {
            return;
        }
        SetB(stream + 3, static_cast<uint8_t>(v));
        if (version.late) {
            SetW(Voice(static_cast<uint32_t>(v)) + 0x3C, stream);
        }
        r = Regs(static_cast<uint32_t>(v));
        SetW(stream + 8, r - 0x100000);
        ProgramStreamVoice(stream, r, W(stream + 0x10));
        // (54DC) the right channel's pan, send and level
        const uint32_t right = W(stream + 8) + 0x100000;
        SetB(right + 0x25, B(stream + 0x54));
        SetB(right + 0x24, B(stream + 0x56));
        SetB(right + 0x20, B(stream + 0x57));
        SetB(right + 0x29, StreamLevelOf(stream, B(stream + 0x55)));
        if (version.late) {
            MonoPan(right);
        }
    }
    SetB(r + 1, B(r + 1) | 0xC0);
    spent += 300;
}

// 1BF0: a voice for a stream (as a sound effect's), its state cleared and marked as the stream's
int AicaDriver::StreamVoice(uint32_t priority, uint32_t n) {
    const int v = FindVoice(1, priority);
    if (v < 0) {
        return -1;
    }
    const uint32_t state = Voice(static_cast<uint32_t>(v));
    Fill(state, 0x40, 0);
    Append(work + kEffectVoices, static_cast<uint32_t>(v));
    SetB(state, 0xD0);
    SetB(state + 0x16, static_cast<uint8_t>(v));
    SetB(state + 3, static_cast<uint8_t>(priority));
    SetB(state + 0x12, static_cast<uint8_t>(n));
    if (version.late) {
        SetB(state + 0x17, 0xFF);
        SetB(state + 0xA, 0xFF);
    }
    return v;
}

// 53B8: a stream voice's registers: its buffer (looping, the stream's format), pitch, envelope, filter, pan, send,
// level; KYONB
void AicaDriver::ProgramStreamVoice(uint32_t stream, uint32_t r, uint32_t start) {
    const uint32_t format = B(stream + 0x28) & 3;
    const uint32_t sa = start | (format << 23) | 0x2000000;
    SetW(r + 4, sa & 0xFFFF);
    SetW(r, sa >> 16);
    SetW(r + 8, 0);
    // (55DC) the loop's end: the buffer's length in samples
    uint32_t end = W(kHeader + 0x68) - 0x40;
    end = format == 1 ? end : format == 0 ? end >> 1 : end << 1;
    SetW(r + 0xC, end);
    // (557C) the pitch: coarse and fine, then FNS added
    int32_t p = static_cast<int32_t>(static_cast<uint32_t>(B(stream + 0x40)) << 24) >> 16;
    p += static_cast<int32_t>(static_cast<uint32_t>(B(stream + 0x41)) << 24) >> 22;
    uint32_t pitch = PitchRegister(static_cast<uint32_t>(p)) + (WRot(stream + 0x42) & 0xFFFF);
    if (pitch & 0x400) {
        pitch += 0x800;
        pitch &= 0x7BFF;
    }
    SetW(r + 0x18, pitch);
    SetW(r + 0x10, WRot(stream + 0x44) & 0xFFFF);
    SetW(r + 0x14, WRot(stream + 0x46) & 0xFFFF);
    SetW(r + 0x40, WRot(stream + 0x3A) & 0xFFFF);
    SetW(r + 0x44, WRot(stream + 0x3C) & 0xFFFF);
    if (!(B(stream + 0x3F) & 1)) {
        for (uint32_t i = 0; i < 5; i++) {
            SetW(r + 0x2C + i * 4, WRot(stream + 0x30 + i * 2) & 0xFFFF);
        }
        SetB(r + 0x28, B(stream + 0x3E));
    } else {
        SetB(r + 0x28, 0x20);
    }
    SetB(r + 0x25, B(stream + 0x50));
    SetB(r + 0x24, B(stream + 0x52));
    SetB(r + 0x20, B(stream + 0x53));
    SetB(r + 0x29, StreamLevelOf(stream, B(stream + 0x51)));
    SetB(r + 1, B(r + 1) | 0x40);
    if (version.late) {
        MonoPan(r);
    }
}

// 5558: a stream channel's level (by the stream's volume at +1) as TL
uint8_t AicaDriver::StreamLevelOf(uint32_t stream, uint32_t level) {
    const uint32_t l = Scaled(level, B(stream + 1) - 0x40u, 0x7F);
    return B(version.levelTable + l) ^ 0xFF; // 2FD8
}

// 5060: a stream stopped, its voices ended
void AicaDriver::StopStream(uint32_t stream) {
    if (version.late) {
        // (1.78f) the stream marked closing; its voices ended (or let go, with [+0x1D] bit 0 clear), the voices'
        // end closes it
        const bool end = B(ip + 0x1D) & 1;
        const uint8_t f = B(stream);
        if ((!end && (f & 0x40)) || !(f & 0x80)) {
            return;
        }
        SetB(stream, 0xC0);
        for (uint32_t o : {2u, 3u}) {
            const uint8_t v = B(stream + o);
            if (v == 0xFF) {
                continue;
            }
            if (end) {
                EndVoice(v);
            } else {
                EndLoop(Regs(v));
            }
        }
        SetW(stream + 4, 0);
        SetW(stream + 8, 0);
        SetW(stream + 0x14, 0);
        return;
    }
    if (!(B(stream) & 0x80)) {
        return;
    }
    SetB(stream, B(stream) & 0x7F);
    for (uint32_t o : {2u, 3u}) {
        const uint8_t v = B(stream + o);
        if (v != 0xFF) {
            EndVoice(v);
        }
    }
    SetW(stream + 4, 0);
    SetW(stream + 8, 0);
    SetW(stream + 0x14, 0);
    SetB(stream + 2, 0);
    SetB(stream + 3, 0);
}

// A2: a stream channel's level (data 1: the stream, 0 left / 8 right)
void AicaDriver::StreamLevel(uint32_t command) {
    const uint32_t which = (command >> 16) & 0xF;
    if (which != 0 && which != 8) {
        // (5270-5314) a stream channel's pan, or its effect send's input or level: kept, given to its voice
        if ((which & 7) > 3) {
            return;
        }
        const uint32_t stream = StreamOf(command);
        uint32_t r = W(stream + (which & 8 ? 8 : 4));
        if (r) {
            r += 0x100000;
        }
        const uint32_t value = (command >> 8) & 0xFF, block = which & 8 ? 0x56 : 0x52;
        uint32_t v = value;
        uint32_t reg = 0x24;
        if ((which & 7) == 1) {
            SetB(stream + block, value);
        } else {
            const uint8_t now = B(stream + block + 1);
            v = (which & 7) == 2 ? ((value & 0xF) << 4) | (now & 0xF) : (((now >> 4) & 0xF) << 4) | (value & 0xF);
            SetB(stream + block + 1, v);
            reg = 0x20;
        }
        if (r) {
            SetB(r + reg, v);
        }
        return;
    }
    // (532C)
    const uint32_t stream = StreamOf(command);
    uint32_t left = W(stream + 4), right = W(stream + 8);
    if (left) {
        left += 0x100000;
    }
    if (right) {
        right += 0x100000;
    }
    const uint32_t level = (command >> 8) & 0xFF;
    SetB(stream + (which ? 0x55 : 0x51), static_cast<uint8_t>(level));
    const uint8_t tl = StreamLevelOf(stream, level);
    const uint32_t r = which ? right : left;
    if (r) {
        SetB(r + 0x29, tl);
    }
}

} // namespace naomicomp
