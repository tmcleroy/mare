// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// Sega AM2's AICA sound driver ("AM2/AICAsoundDrv", with Y. Takeda's sequencer), as ordinary code: what the ARM7
// program the game uploads into sound RAM does, without the ARM. Three builds are known: version 1.76 (Marvel vs.
// Capcom 2), 1.78f (Capcom vs. SNK 2) and 1.78h (Guilty Gear XX: 1.78f with its bank task changed): the same design
// and the same work-RAM layout, every address moved
// (docs/SOUND.md).
//
// It keeps its state where the ARM program keeps it (its work RAM in sound RAM, the header and the command ring the
// SH-4 shares), takes the same timer-B interrupt, runs the same round of main-loop tasks and programs the AICA
// through the same addresses the ARM uses (Arm7Bus: sound RAM at 0, the registers at 0x800000), reading the
// monitor registers as the ARM does. Written from the program in sound RAM (the addresses in the comments are
// version 1.76's routines), and checked against it: with the ARM running the original beside it
// (NAOMICOMP_SOUND_SHADOW=1), every piece of work (the start, each main-loop task, each FIQ) must write the same
// AICA registers with the same values in the same order and leave the same bytes in the header and work RAM
// (aica_driver_check.h). A game that uploads another driver keeps the ARM.
//
// A few paths are not written (Unprovided: the MIDI input and output, the ports, mono and legato channels, portamento,
// exclusive groups other than the usual kind, a stereo sample's second voice, a bank using another's samples): before
// each task the C++ tries it on the side, and a task that would need one is handed to the ARM (Try, ArmAt), which
// does it from its main loop's call and gives it back at the next.
#pragma once

#include "arm7.h"

#include <cstdint>
#include <utility>
#include <vector>

namespace naomicomp {

class Archive;

class AicaDriver {
public:
    // A build of the driver: where things are in it (aica_driver_layout.h)
    struct Version;
    enum class TaskKind : uint8_t;
    // The routines the driver runs over voices, channels and slots (their addresses are stored in work RAM)
    enum class Handler : uint8_t {
        EndSlotVoice, NoteOffVoice, RepitchVoice, RelevelVoice, PanVoice, EndMusicVoice, EndEffectVoice, EndAnyVoice,
        NoteOffChannel, NoteOnChannel, ProgramChannel, ToneChannel, BendChannel, BankChannel, VolumeChannel, PanChannel,
        ResetChannel, LevelChannel,
        SlotLevel,
        // (the controllers: modulation, breath, sustain, all sound off; 1.78f's effect sends and portamento)
        ModulationChannel, BreathChannel, SustainChannel, LfoVoice, SustainVoice, SoundOffVoice,
        SendLowChannel, SendLowVoice, SendHighChannel, SendHighVoice, PortamentoChannel,
        // (A0 07: a music channel's tuning; A0 28 / 29: a MIDI channel's channels made sound effects' or music's)
        TuneChannel, EffectChannel, MusicChannel,
        Count
    };
    // Whether the C++ driver takes the ARM's place by default for the builds it knows (NAOMICOMP_SOUND_ARM=1 keeps
    // the ARM; NAOMICOMP_SOUND_NATIVE=1 asks for the C++ one)
    static const bool kNativeByDefault;

    // The build the game has uploaded (sound RAM as the SH-4 leaves it when it releases the ARM), or null
    static const Version *Recognise(const std::vector<uint8_t> &soundRam);
    static uint64_t Hash(const std::vector<uint8_t> &soundRam); // (the program, 0x500-0xAFFF)

    AicaDriver(const Version &version, Arm7Bus &bus);
    const Version &version;

    // The pieces of work, as the ARM does them (each runs to its end)
    void Reset();             // the start, up to the main loop
    // (in place of the ARM: "INIT" is told when the ARM would have got to it, not at once)
    bool holdInit = false;
    void SayInit();
    static constexpr unsigned kMaxTasks = 11;
    unsigned TaskCount() const;
    void Task(unsigned task); // one task of the main loop's round
    void Next();              // (the next task in the round)
    uint32_t Lead();          // (... and the ARM's time into it before its work shows)
    void Fiq();               // the FIQ handler (timer B), the nested entry it causes included

    // Where the ARM's main loop calls each task and its FIQ handler returns, and the ARM's stacks (for the check)
    uint32_t TaskCall(unsigned task) const;
    uint32_t FiqReturn() const;
    uint32_t StackLow() const;
    uint32_t StackHigh() const;

    // The driver has re-enabled interrupts inside its FIQ handler with timer B still pending: does the FIQ come
    // again here? (the AICA: whether its line is up; the check: whether the ARM's did)
    bool (*nestedFiq)(void *) = nullptr;
    void *nestedFiqContext = nullptr;

    // The ARM's cycles (Arm7's count) the piece of work just done would have taken, roughly (for its timing)
    uint32_t spent = 0;
    // What was asked for that is not written in C++ (each time it was carried on past: none should be, as such work
    // is handed to the ARM first, below)
    uint64_t unprovided = 0;

    // Handing work back to the ARM. Before a task, the C++ can try it on the side (nothing it does reaches sound RAM
    // or the chip): if it would need something not written in C++, it says what (else null), and the ARM does that
    // task instead, from the main loop's call of it, with its registers as they are there (ArmAt); the C++ takes
    // over again when the ARM's main loop calls the next.
    const char *Try(unsigned task);
    unsigned NextTask() const {
        return m_nextTask;
    }
    void SetNextTask(unsigned task);
    // The ARM's registers at its main loop's call of a task (the main loop holds nothing in registers but its
    // variables' base and its stack; the FIQ handler sets its own stack the first time it runs and keeps it in its
    // banked r13 from then on)
    struct ArmPlace {
        uint32_t cpsr; // (supervisor mode, interrupts on)
        uint32_t pc, r12, sp;
        uint32_t fiqSp;
    };
    ArmPlace ArmAt(unsigned task) const;
    // The pause (0974) waits in the main loop until the SH-4 lets it go: the check's driver waits there at once (it
    // reads what the ARM read); in the ARM's place, the task is done again until it is let go
    bool waitsInPlace = false;
    // (for looking into a difference: the commands the last piece of work took, as "where:command")
    std::vector<std::pair<char, uint32_t>> seen;

    void Serialize(Archive &ar);

private:
    Arm7Bus *m_bus;
    uint32_t work; // the work RAM's start
    uint32_t ip;   // its variables (the ARM's r12)
    unsigned m_nextTask = 0;
    bool m_paused = false;
    uint32_t m_heavy = 0; // (the ARM's time over the long loops of the piece of work being done)
    uint32_t m_slotField = 0x14;

    // Sound RAM and the registers, as the ARM reaches them
    uint32_t W(uint32_t a) { return m_bus->Read32(a & ~3u); }
    uint32_t WRot(uint32_t a); // (a word load at any address: the ARM rotates the aligned word)
    uint8_t B(uint32_t a) { return m_bus->Read8(a); }
    void SetW(uint32_t a, uint32_t v) { m_bus->Write32(a & ~3u, v); }
    void SetB(uint32_t a, uint8_t v) { m_bus->Write8(a, v); }
    void SetB(uint32_t a, uint32_t v) { m_bus->Write8(a, static_cast<uint8_t>(v)); }
    void SetB(uint32_t a, int v) { m_bus->Write8(a, static_cast<uint8_t>(v)); }
    class TrialBus;
    bool m_trial = false;
    const char *m_wanted = nullptr;

    uint32_t Voice(uint32_t v) const { return work + 0x1800 + (v & 0xFF) * 0x40; }
    uint32_t Regs(uint32_t v) const { return 0x800000 + (v & 0xFF) * 0x80; }
    uint32_t Channel(uint32_t c) const { return work + 0x800 + (c & 0xFF) * 0x40; }
    uint32_t Slot(uint32_t s) const { return work + 0x2B00 + (s & 7) * 0x20; }
    uint32_t Stream(uint32_t n) const { return 0x100 + (n & 0xFF) * 0x60; }

    void Unprovided(const char *what);
    void Dropped(const char *what); // (not handed back: the ARM would hang there)
    void Fill(uint32_t to, uint32_t bytes, uint32_t value);
    void Copy(uint32_t from, uint32_t to, uint32_t bytes);

    // The start
    void ClearEffects();
    void MonoPan(uint32_t regs);
    uint8_t MonoLevel(uint32_t level, uint32_t pan);
    void StereoEffects();
    void MonoEffects();
    void SetEffectLevels(uint32_t table);
    void ClearDelayRing();
    void SetUpChip();
    void ClearVoice(uint32_t regs);
    void SetUpWork();
    void SetMemoryLayout();
    void TellFree();
    void TakeBankTable();

    // Banks, channels, voices
    void RegisterBanks();
    void TakeBank(uint32_t slot, uint32_t wanted, uint32_t &bank);
    uint32_t PastBank(uint32_t bank);
    void GiveChannels(uint32_t slot, uint32_t map, uint32_t program);
    void SetUpChannel(uint32_t channel, uint32_t part, uint32_t slot);
    uint32_t FindTone(uint32_t slot, uint32_t part);
    uint32_t ChannelLevel(uint32_t slot, uint32_t channel);
    static uint32_t Scaled(uint32_t a, uint32_t b, uint32_t limit);
    void ResetChannel(uint32_t channel);
    void UnloadBanks();
    void UnloadSlot(uint32_t slot);
    void CloseSlotPorts(uint32_t slot);
    void FreeChannels(uint32_t slot, uint32_t flags);
    int TakeChannel();
    void GiveBackChannel(uint32_t c);
    int TakeVoice();
    void GiveBackVoice(uint32_t v);
    void Append(uint32_t list, uint32_t v);
    void Unlink(uint32_t list, uint32_t v);
    uint32_t ListOf(uint32_t state);
    void EndVoice(uint32_t v);
    void SilenceVoice(uint32_t regs);
    void EndLoop(uint32_t regs);
    void EndUnlessReleasing(uint32_t v);

    // The handlers
    void StoreHandler(Handler h);
    void Call(Handler h, uint32_t a, uint32_t b);
    void ForEachVoice(Handler h, uint32_t arg);
    void ForMatchingVoices(Handler h, uint32_t mask);
    void ForListedVoices(Handler h, uint32_t mask);
    void ForControllerVoices(Handler h);
    void ForVoicesOfCommand(Handler h);
    uint32_t MapRow(uint32_t command);
    void ForCommandChannels(Handler h);
    void ForMapChannels(Handler h, uint32_t map, uint32_t slot);
    void ForAllChannels(Handler h);
    void ForSlotChannels(Handler h);
    void ForChannelsOfCommand(Handler h);
    void ForMidiChannel(Handler h);
    void ForSlotsOfCommand(Handler h, uint32_t arg);

    // The main loop
    void RunCommands();
    bool Dequeue(uint32_t &command);
    void Enqueue(uint32_t command);
    void OutPush(uint32_t word);
    void OutPushQuiet(uint32_t word);
    void ReadRing();
    void Echo();
    void BankTask();
    void Housekeeping();
    void PauseTask();
    void MidiOut();
    void Statistics();
    void ScanVoiceEnds();
    void StreamOrVoice();
    void NextStream(uint32_t stream);
    void CheckVoiceEnd();
    void Ticks();
    void Slide(uint32_t state, uint32_t regs);
    uint32_t PitchRegister(uint32_t pitch);

    // The interrupt
    friend class Aica;
    bool FiqBegin();
    void FiqEnd();
    void FiqStatistics();
    void OutTick();

    // Commands and notes
    struct Note {
        uint32_t channel = 0, tone = 0, layer = 0, slot = 0;
    };
    void Dispatch(uint32_t command);
    void NoteOff();
    void NoteOffVoice(uint32_t v);
    void NoteOffChannel(uint32_t channel);
    void NoteOn();
    void NoteOnChannel(uint32_t channel);
    void Layer(Note n, uint32_t tones, uint32_t offset);
    bool HeldNotes(uint32_t channel);
    bool Exclusive(uint32_t tone);
    void Portamento(uint32_t channel);
    bool Silent(uint32_t channel);
    int FindVoice(uint8_t flags, uint32_t priority);
    int LeastEffect(uint32_t priority);
    void Taken(uint32_t v);
    void ForgetLook(uint32_t v);
    void StartNote(const Note &n);
    uint8_t PanOf(const Note &n);
    void Sample(uint32_t bank, uint32_t number, uint32_t skip, uint32_t out[4]);
    uint32_t SampleBank(uint32_t bank);
    uint32_t NotePitch(const Note &n, uint32_t key, uint32_t &pitch);
    static int32_t Bend(uint32_t bend, uint32_t up, uint32_t down);
    int32_t RandomPitch(uint32_t depth);
    uint8_t NoteLevel(const Note &n, uint32_t curve, uint32_t velocity, uint32_t toneLevel);
    uint32_t VelocityCurve(uint32_t n, uint32_t slot);
    void Lfos(const Note &n, uint32_t regs);
    void Modulation(const Note &n, uint32_t regs, uint32_t what, uint32_t depth, uint32_t amount);
    uint32_t Raised(uint32_t value, uint32_t depth, uint32_t amount, uint32_t limit);
    void FilterModulation(const Note &n, uint32_t regs, uint32_t depth, uint32_t amount);
    void LfoVoice(uint32_t v);
    void SustainVoice(uint32_t v);
    void SendVoice(uint32_t v, bool high);
    void KeyOnStarted();
    void ProgramChange();
    void PitchBend();
    Note NoteOf(uint32_t state);
    void RepitchVoice(uint32_t v);
    void RelevelVoice(uint32_t v);
    void PanVoice(uint32_t v);
    uint32_t PanPlace(uint32_t value);
    void ControlChange(uint32_t command);
    void SystemCommand(uint32_t command);
    void PortCommand(uint32_t command);
    void ToSequencer();
    void Command0(uint32_t command);
    void Command00(uint32_t command);
    void Command00Late(uint32_t what);
    void SelectProgram(uint32_t slot, uint32_t program);
    void SelectEffects(uint32_t set, uint32_t number);
    bool FindInBanks(uint32_t id, uint32_t field, uint32_t &table);

    // Streams
    uint32_t StreamOf(uint32_t command);
    void StreamCommand(uint32_t command);
    void StartStream(uint32_t stream);
    int StreamVoice(uint32_t priority, uint32_t n);
    void ProgramStreamVoice(uint32_t stream, uint32_t regs, uint32_t start);
    uint8_t StreamLevelOf(uint32_t stream, uint32_t level);
    void StopStream(uint32_t stream);
    void StreamLevel(uint32_t command);
    uint32_t StreamPitch(uint32_t stream);
    void StreamSetting(uint32_t command);
    void ExternalInput(uint32_t command);
    void HoldTracks(uint32_t command, bool hold);

    // The sequencer
    void ClockTracks();
    void Emit(uint32_t flags, uint32_t command);
    void StepTracks();
    void PlayEvents(uint32_t track, uint32_t flags);
    bool TrackCommand(uint32_t track, uint32_t &command, uint32_t &flags);
    void StopTrack(uint32_t track);
    void SequencerCommand(uint32_t command);
    uint32_t FadeRate(uint32_t command);
    void StopTracks(uint32_t command);
    void StartSound(uint32_t command);
    void StopPorts();
    void ClosePort(uint32_t port);
    void LeavePort(uint32_t v);
};

} // namespace naomicomp
