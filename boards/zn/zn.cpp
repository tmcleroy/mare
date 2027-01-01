// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "zn.h"

#include "../../runtime/chd.h"

#include "capcom.h"
#include "namco12.h"
#include "raizing.h"
#include "taito.h"
#include "taito_fx1a.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace mare::zn {
namespace {
using Wide = __int128;

constexpr uint32_t kTxReady = 1, kRxReady = 2, kTxEmpty = 4, kOverrun = 0x10, kDsr = 0x80, kSioIrq = 0x200;
} // namespace

namespace {
constexpr size_t kEepromSize = 2048, kFramSize = 512; // (Taito's board has an FM1208 of its own, kept after the EEPROM)
constexpr int64_t kBlockClocks = 512;                 // the movie decoder's time for 8 x 8 of a picture's three parts, six of which are 16 x 16
constexpr int64_t kFirstBlock = 412;                  // pixels in colour, and what the first takes besides (measured on five consoles: psx-spx);
                                                      // in the CPU's own clocks, whose chip it is in (Tekken Tag Tournament's film: docs/ZN.md)
constexpr int64_t kWatchdogSeconds = 5;               // (an MB3773; the time is MAME's, not measured)
} // namespace

Board::Board(Roms roms, const Config &config)
    : cpu(*this)
    , ram(4 * 1024 * 1024)
    , eeprom(kEepromSize, 0xFF)
    , cpuHz(config.zn2 ? 50000000 : kSystemHz)
    , m_roms(std::move(roms))
    , m_config(config) {
    // (MARE_CPU_PERCENT, for the checks only: the CPU given that share of its clock, the rest of the board as it is, so that
    // the game itself slows down: the Speed readout must show it)
    if (const char *const percent = std::getenv("MARE_CPU_PERCENT")) {
        const int share = std::atoi(percent);
        if (share > 0 && share < 100) {
            cpuHz = static_cast<int>(static_cast<int64_t>(cpuHz) * share / 100);
        }
    }
    m_baseHz = cpuHz;
    m_offHz = cpuHz + cpuHz / 2;
    m_security[0].SetKey(m_roms.key[0]);
    m_security[1].SetKey(m_roms.key[1]);
    m_roms.bios.resize(m_config.cart == Cart::kNamco12 || m_config.cart == Cart::kNamco11 ? 0x400000 : 0x80000, 0xFF);
    if (m_config.cart == Cart::kCapcom) {
        m_maker = std::make_unique<CapcomSound>(m_roms.sound, m_roms.samples, m_roms.chip);
    } else if (m_config.cart == Cart::kRaizing) {
        m_maker = std::make_unique<RaizingSound>(m_roms.sound, m_roms.samples);
    } else if (m_config.cart == Cart::kTaito) {
        m_roms.sound.resize(0x80000, 0xFF);
        m_maker = std::make_unique<TaitoSound>(m_roms.sound, m_roms.samples);
        eeprom.resize(kEepromSize + kFramSize, 0xFF);
    }
    if (m_config.cart == Cart::kTaitoFx1a) {
        m_maker = std::make_unique<TaitoFx1aSound>(m_roms.sound, m_roms.samples);
    }
    if (m_config.cart == Cart::kGNet) {
        m_roms.first.resize(0x200000, 0xFF);
        m_roms.sound.resize(0x80000, 0xFF);
        m_roms.samples.resize(0x600000, 0xFF);
        GNetCard card;
        ReadChd(m_roms.card, card.data, problem);
        card.key = ChdNote(m_roms.card, "KEY ");
        card.about = ChdNote(m_roms.card, "CIS ");
        card.identity = ChdNote(m_roms.card, "IDNT");
        card.identity.resize(512);
        card.mark = ChdMark(m_roms.card.data(), m_roms.card.size());
        m_roms.card = {};
        auto half = std::make_unique<GNet>(m_roms.first, m_roms.sound, m_roms.samples, std::move(card), m_config.zoom);
        m_gnet = half.get();
        m_maker = std::move(half);
    }
    if (m_config.cart == Cart::kNamco12) {
        m_roms.sound.resize(0x80000, 0xFF);
        auto half = std::make_unique<Namco12>(m_roms.sound, m_roms.samples, m_config.clock);
        half->controls = [](void *context) -> const uint8_t * {
            Board &self = *static_cast<Board *>(context);
            if (self.onInputs) {
                self.onInputs(self.onInputsContext);
            }
            return self.NamcoControls();
        };
        half->controlsContext = this;
        m_maker = std::move(half);
    }
    if (m_config.cart == Cart::kNamco11) {
        m_roms.inside.resize(0x4000, 0xFF);
        m_roms.sound.resize(0x40000, 0xFF);
        auto half = std::make_unique<Namco11>(m_roms.inside, m_roms.sound, m_roms.samples);
        half->controls = [](void *context) -> const Namco11Controls & {
            Board &self = *static_cast<Board *>(context);
            if (self.onInputs) {
                self.onInputs(self.onInputsContext);
            }
            return self.Controls11();
        };
        half->controlsContext = this;
        m_maker = std::move(half);
    }
    std::copy_n(m_roms.eeprom.begin(), std::min(m_roms.eeprom.size(), eeprom.size()), eeprom.begin());
    Reset();
}

bool Board::Fill(const std::function<bool(Board &)> &shown) {
    if (!m_gnet || !problem.empty()) {
        return false;
    }
    m_gnet->quick = true;
    while (!m_gnet->Filled()) { // (the longest takes 1900 frames)
        RunFrame();
        if (frame > 20000 || !shown(*this)) {
            return false;
        }
    }
    return true;
}

void Board::Reset() {
    std::fill(ram.begin(), ram.end(), uint8_t{0});
    cpu.clock = 0;
    cpu.ram = ram.data();
    cpu.ramMask = static_cast<uint32_t>(ram.size() - 1);
    cpu.ramWindow = 0x800000;
    cpu.SetPageTurn(m_config.zn2 ? 1 : 3);
    cpu.Reset();
    gpu.Reset();
    gpu.SetZn2(m_config.zn2);
    gpu.SetOld(m_config.oldVideo);
    gpu.SetRows(m_config.videoRam == 1 ? 512 : 1024);
    m_mdec.Reset();
    m_mdecFree = m_mdecIn = 0;
    spu.Reset();
    m_said.clear();
    m_saidAt.clear();
    if (m_maker) {
        m_maker->Reset();
    }
    std::fill(m_at, m_at + kEvents, kNever);
    m_line = 0;
    m_beam = 0;
    m_soundCount = 1;
    m_at[kLine] = LineClock(1);
    m_at[kSound] = System(768);
    m_irqStatus = m_irqMask = 0;
    for (Timer &t : m_timer) {
        t = {};
    }
    for (Dma &d : m_dma) {
        d = {};
    }
    m_dpcr = 0x07654321;
    m_dicr = 0;
    m_gpuBusy = 0;
    static constexpr uint32_t kMemory[9] = {0x1F000000, 0x1F802000, 0x0013243F, 0x00003022, 0x0013243F, 0x200931E1, 0x00020843, 0x00070777, 0x00031125};
    std::copy(kMemory, kMemory + 9, m_memory);
    m_ramSize = 0xB88;
    m_sioMode = m_sioControl = m_sioBaud = 0;
    m_sioStatus = kTxReady | kTxEmpty;
    m_sioTxBits = m_sioRxBits = 0;
    m_select = m_coin = 0;
    m_bank = m_romDma = 0;
    m_key = {};
    m_eleven = {};
    if (m_config.keyed) { // (twelve bytes its program looks for before anything it does puts them there; which part of the board does is not known)
        std::copy_n(m_roms.bios.begin() + 0x20280, 12, ram.begin() + 0x10000);
    }
    m_eepromBusy = 0;
    m_watchdogLine = 0;
    if (TaitoFx1() || m_gnet) {
        m_at[kWatchdog] = kWatchdogSeconds * cpuHz;
    }
}

void Board::Serialize(Archive &ar) {
    // (a state made with Slowdown: Off says the rate it was made at; one at the board's own is as it always was)
    uint32_t mark = cpuHz == m_baseHz ? 0x315A4E01 : 0x315A4E11;
    ar.Pod(mark);
    if (mark == 0x315A4E11) {
        ar.Pod(cpuHz);
    } else if (mark == 0x315A4E01) {
        cpuHz = m_baseHz;
    } else {
        ar.Fail();
    }
    cpu.Serialize(ar);
    gpu.Serialize(ar);
    spu.Serialize(ar);
    m_mdec.Serialize(ar);
    ar.Pod(m_mdecFree);
    ar.Pod(m_mdecIn);
    ar.Large(ram);
    cpu.ram = ram.data(); // (another's place, where it was traded)
    ar.Vec(eeprom);
    ar.Pod(mcu);
    ar.Pod(frame);
    m_security[0].Serialize(ar);
    m_security[1].Serialize(ar);
    ar.Pod(m_at);
    ar.Pod(m_line);
    ar.Pod(m_beam);
    ar.Pod(m_irqStatus);
    ar.Pod(m_irqMask);
    ar.Pod(m_timer);
    ar.Pod(m_dma);
    ar.Pod(m_dpcr);
    ar.Pod(m_dicr);
    ar.Pod(m_listAt);
    ar.Pod(m_listDone);
    ar.Pod(m_gpuBusy);
    ar.Pod(m_memory);
    ar.Pod(m_ramSize);
    ar.Pod(m_sioMode);
    ar.Pod(m_sioControl);
    ar.Pod(m_sioBaud);
    ar.Pod(m_sioStatus);
    ar.Pod(m_sioTx);
    ar.Pod(m_sioRx);
    ar.Pod(m_sioTxShift);
    ar.Pod(m_sioRxShift);
    ar.Pod(m_sioTxBits);
    ar.Pod(m_sioRxBits);
    ar.Pod(m_select);
    ar.Pod(m_coin);
    ar.Pod(m_bank);
    ar.Pod(m_romDma);
    if (m_config.keyed) {
        ar.Pod(m_key);
    }
    if (m_config.cart == Cart::kNamco11) {
        ar.Pod(m_eleven);
    }
    ar.Pod(m_lastWrite);
    ar.Pod(m_eepromBusy);
    ar.Pod(m_watchdogLine);
    ar.Pod(m_blank);
    ar.Pod(m_zn2Toggle);
    ar.Pod(m_soundCount);
    if (m_maker) {
        m_maker->Serialize(ar);
    }
    ar.Mark(0x315A4E02);
}

std::vector<uint8_t> Board::Card() const {
    return m_gnet ? m_gnet->Written() : std::vector<uint8_t>();
}

bool Board::PutCard(const std::vector<uint8_t> &kept) {
    return m_gnet && m_gnet->PutWritten(kept);
}

void Board::SerializeCard(Archive &ar) {
    if (m_gnet && !ar.AtEnd()) { // (a state from before the card could be written ends here)
        m_gnet->SerializeWritten(ar);
    }
    if (m_config.stacksSize) {
        if (ar.AtEnd()) { // (a state from before these were kept)
            m_kept.clear();
        } else {
            ar.Vec(m_kept);
        }
    }
}

uint64_t Board::StateHash() const {
    uint64_t h = 0xCBF29CE484222325;
    auto add = [&h](const void *data, size_t size) {
        const uint8_t *p = static_cast<const uint8_t *>(data);
        for (size_t i = 0; i + 8 <= size; i += 8) {
            uint64_t v;
            memcpy(&v, p + i, 8);
            h = (h ^ v) * 0x9E3779B97F4A7C15;
            h ^= h >> 32;
        }
    };
    add(ram.data(), ram.size());
    add(gpu.vram.data(), gpu.vram.size() * 2);
    add(cpu.r, sizeof cpu.r);
    add(cpu.scratch, sizeof cpu.scratch);
    add(eeprom.data(), eeprom.size());
    if (m_gnet) {
        add(m_gnet->WrittenSectors().data(), m_gnet->WrittenSectors().size());
    }
    add(&cpu.clock, sizeof cpu.clock);
    return h;
}

void Board::SetSlowdownOff(bool on) {
    const int to = on ? m_offHz : m_baseHz;
    if (to != cpuHz) {
        Retime(to);
    }
}

// The board's times, at the CPU's clocks, to another rate: each is the same moment after the start, rounded up (what is due is never
// earlier). The CPU's own times are its clocks from now, and stay as far from now as they were (R3000::Retime)
void Board::Retime(int to) {
    const auto at = [&](int64_t t) {
        return t == kNever || t <= 0 ? t : static_cast<int64_t>((static_cast<Wide>(t) * to + cpuHz - 1) / cpuHz);
    };
    for (int64_t &t : m_at) {
        t = at(t);
    }
    m_gpuBusy = at(m_gpuBusy);
    m_eepromBusy = at(m_eepromBusy);
    m_mdecFree = at(m_mdecFree);
    m_mdecIn = at(m_mdecIn);
    cpu.Retime(at(cpu.clock), at);
    cpuHz = to;
}

int64_t Board::LineClock(int64_t line) const {
    return static_cast<int64_t>(static_cast<Wide>(line) * kLineClocks * cpuHz / kGpuHz);
}

void Board::RunEvents() {
    cpu.until = *std::min_element(m_at, m_at + kEvents);
    cpu.Run();
    for (int e = 0; e < kEvents; e++) {
        if (m_at[e] <= cpu.clock) {
            Service(e);
        }
    }
}

void Board::RunFrame() {
    m_frameDone = false;
    m_drawn = 0;
    cpu.CodeChanged(); // (the port's own tools write the RAM between frames)
    sound.clear();
    if (m_config.newRestart) {
        if (frame == 0) {
            m_blank = std::all_of(eeprom.begin(), eeprom.begin() + kEepromSize, [](uint8_t v) { return v == 0xFF; });
        } else if (m_blank && frame == m_config.newRestart) {
            m_blank = false;
            Reset();
        }
    }
    FreshControls();
    if (m_maker) {
        m_maker->frameNow = frame; // (a custom soundtrack's ask: the frame it came in)
    }
    while (!m_frameDone) {
        RunEvents();
    }
    frame++;
}

void Board::FreshControls() {
    if (!controlsLate || !m_maker) {
        m_said.clear();
        m_saidAt.clear();
        return;
    }
    if (m_saidAt.size() > static_cast<size_t>(controlsLate)) { // (it was more before)
        m_said.clear();
        m_saidAt.clear();
    }
    if (m_saidAt.size() == static_cast<size_t>(controlsLate)) {
        Archive then(m_halfThen, false);
        m_maker->Serialize(then);
        m_maker->SerializeMusic(then); // (with the half's own state: replayed writes ask again from where it was)
        const size_t second = m_saidAt.size() > 1 ? static_cast<size_t>(m_saidAt[1]) : m_said.size();
        for (size_t i = 0; i <= m_said.size(); i++) {
            if (i == second) { // (these controls are what the first of the frames has from now on)
                m_halfThen.clear();
                Archive now(m_halfThen, true);
                m_maker->Serialize(now);
                m_maker->SerializeMusic(now); // (with the half's own state: replayed writes ask again from where it was)
            }
            if (i == m_said.size()) {
                break;
            }
            const Said &said = m_said[i];
            if (said.size == 0) {
                m_maker->RunTo(said.at);
            } else if (said.size == kBlankSaid) {
                m_maker->VBlank(said.value != 0);
            } else {
                m_maker->GameWrite(said.address, said.value, said.size);
            }
        }
        m_said.erase(m_said.begin(), m_said.begin() + static_cast<std::ptrdiff_t>(second));
        m_saidAt.erase(m_saidAt.begin());
        for (uint64_t &at : m_saidAt) {
            at -= second;
        }
    } else if (m_saidAt.empty()) {
        m_halfThen.clear();
        Archive now(m_halfThen, true);
        m_maker->Serialize(now);
        m_maker->SerializeMusic(now); // (with the half's own state: replayed writes ask again from where it was)
    }
    m_saidAt.push_back(m_said.size());
}

// (at the end of a state, where it is in use: a match's two sides, and a state put back, go on alike)
void Board::SerializeControls(Archive &ar) {
    if (ar.Saving() ? !controlsLate : ar.AtEnd()) {
        m_said.clear();
        m_saidAt.clear();
        return;
    }
    ar.Vec(m_said);
    ar.Vec(m_saidAt);
    ar.Vec(m_halfThen);
}

void Board::RunToPicture() {
    // (at least a few lines: a program tells the chip where to draw next just after what to show)
    const int64_t end = m_line + kLines, least = m_line + 4;
    while (m_line < end && (m_line < least || m_beam < gpu.DisplayStart() || m_beam >= gpu.DisplayEnd())) {
        RunEvents();
    }
}

void Board::RunToBlank() {
    m_frameDone = false;
    while (!m_frameDone) {
        RunEvents();
    }
}

bool Board::RunToFlip(int lines) {
    const uint32_t before = gpu.pictures;
    const int64_t end = m_line + lines;
    while (gpu.pictures == before && m_line < end) {
        RunEvents();
    }
    return gpu.pictures != before;
}

void Board::RunDrawing(int lines) {
    m_drawFree = true;
    m_gpuBusy = std::min(m_gpuBusy, cpu.clock);
    const int64_t end = m_line + lines;
    while (m_line < end) {
        RunEvents();
    }
    m_drawFree = false;
}

void Board::Service(int event) {
    if (event >= kDma0 && event <= kDmaLast) {
        m_at[event] = kNever;
        FinishDma(event - kDma0);
        return;
    }
    switch (event) {
    case kLine:
        NextLine();
        break;
    case kTimer0:
    case kTimer1:
    case kTimer2:
        TimerEvent(event - kTimer0);
        break;
    case kSerial:
        SerialTick();
        break;
    case kMcu: // the chip has a byte ready: it says so for 5 us
        m_at[kMcu] = kNever;
        mcu.Ready();
        if (!(m_sioStatus & kDsr)) {
            m_sioStatus |= kDsr;
            if (m_sioControl & 0x1000) {
                SerialIrq();
            }
        }
        m_at[kMcuAck] = cpu.clock + cpuHz / 200000;
        break;
    case kWatchdog: // (not seen to for too long: the board starts again)
        if (m_config.cart == Cart::kNamco12) { // (what the RAM holds outlives it: a game's mark there says it was one)
            Namco12 &half = static_cast<Namco12 &>(*m_maker);
            if (!half.deaf) { // (the reset takes hold of the other chips first)
                half.deaf = true;
                m_at[kWatchdog] = cpu.clock + cpuHz / 1000;
                break;
            }
            const std::vector<uint8_t> kept = ram;
            Reset();
            ram = kept;
            cpu.ram = ram.data();
            break;
        }
        Reset();
        break;
    case kMcuAck:
        m_at[kMcuAck] = kNever;
        m_sioStatus &= ~kDsr;
        break;
    case kSound: {
        int16_t l, r;
        spu.Sample(l, r);
        if (m_maker) {
            const uint64_t at = RunSound();
            const int level = m_maker->PlayStationLevel(), loudness = m_config.loudness;
            int32_t left, right;
            m_maker->Sample(at, left, right);
            l = static_cast<int16_t>(std::clamp((left + l * level / 100) * loudness / 100, -32768, 32767));
            r = static_cast<int16_t>(std::clamp((right + r * level / 100) * loudness / 100, -32768, 32767));
        } else { // (as loud as the boards with a sound half: MAME's figure for every ZN board)
            l = static_cast<int16_t>(l * 35 / 100);
            r = static_cast<int16_t>(r * 35 / 100);
        }
        sound.push_back(l);
        sound.push_back(r);
        if (spu.TakeInterrupt()) {
            Raise(kIrqSpu);
        }
        m_soundCount++;
        m_at[kSound] = static_cast<int64_t>(static_cast<Wide>(m_soundCount) * 768 * cpuHz / kSystemHz);
        break;
    }
    default:
        break;
    }
}

void Board::NextLine() {
    m_line++;
    m_at[kLine] = LineClock(m_line + 1);
    if (++m_beam >= gpu.Lines()) {
        m_beam = 0;
    }
    gpu.Line(m_beam);
    int blank = gpu.DisplayEnd();
    if (blank < 1 || blank >= kLines) {
        blank = 256;
    }
    if (m_maker && (m_beam == blank || m_beam == gpu.DisplayStart())) {
        RunSound();
        m_maker->VBlank(m_beam == blank);
        if (controlsLate) {
            m_said.push_back({0, 0, m_beam == blank ? 1u : 0u, kBlankSaid});
        }
    }
    if (m_beam == blank) {
        gpu.VBlank();
        if (m_timer[1].waiting) {
            m_timer[1].waiting = false;
            m_timer[1].from = Tick(1);
            SetTimer(1);
        }
        Raise(kIrqVBlank);
        m_frameDone = true;
    }
}

void Board::Raise(int irq) {
    m_irqStatus |= 1u << irq;
    UpdateIrq();
}

// --- Timers: 0 counts dots or clocks, 1 lines or clocks, 2 clocks or an eighth of them ---

int64_t Board::Tick(int n) const {
    const uint32_t source = m_timer[n].mode >> 8 & 3;
    const int64_t clock = cpuHz == kSystemHz ? cpu.clock : static_cast<int64_t>(static_cast<Wide>(cpu.clock) * kSystemHz / cpuHz);
    if (n == 0 && (source & 1)) {
        return static_cast<int64_t>(static_cast<Wide>(cpu.clock) * kGpuHz / (static_cast<Wide>(cpuHz) * gpu.DotDivider()));
    }
    if (n == 1 && (source & 1)) {
        return static_cast<int64_t>(static_cast<Wide>(cpu.clock) * kGpuHz / (static_cast<Wide>(cpuHz) * kLineClocks));
    }
    return n == 2 && (source & 2) ? clock / 8 : clock;
}

uint32_t Board::TimerValue(int n) {
    Timer &t = m_timer[n];
    if (n == 2 && (t.mode & 1) && ((t.mode >> 1 & 3) == 0 || (t.mode >> 1 & 3) == 3)) {
        return t.base; // (stopped)
    }
    if (t.waiting) {
        return t.base;
    }
    const int64_t now = Tick(n);
    int64_t value = t.base + (now - t.from);
    const int64_t wrap = (t.mode & 8) && t.base <= t.target ? static_cast<int64_t>(t.target) + 1 : 0x10000;
    if (t.target && value >= t.target) {
        t.mode |= 0x800;
    }
    if (value >= wrap) {
        if (wrap == 0x10000) {
            t.mode |= 0x1000;
        }
        value %= wrap;
    }
    t.base = static_cast<uint16_t>(value);
    t.from = now;
    return t.base;
}

// When the timer next has an interrupt to give
void Board::SetTimer(int n) {
    Timer &t = m_timer[n];
    m_at[kTimer0 + n] = kNever;
    if (t.waiting || !(t.mode & 0x30) || (!(t.mode & 0x40) && t.fired)) {
        return;
    }
    const int64_t value = TimerValue(n);
    int64_t ticks = kNever;
    if (t.mode & 0x10) {
        const int64_t period = t.mode & 8 ? static_cast<int64_t>(t.target) + 1 : 0x10000;
        ticks = value < t.target ? t.target - value : t.target - value + period;
        ticks = std::max<int64_t>(ticks, 1);
    }
    if ((t.mode & 0x20) && !((t.mode & 8) && value <= t.target)) {
        ticks = std::min<int64_t>(ticks, 0x10000 - value);
    }
    if (ticks == kNever) {
        return;
    }
    const uint32_t source = t.mode >> 8 & 3;
    Wide clocks = static_cast<Wide>(ticks);
    if (n == 0 && (source & 1)) {
        clocks = clocks * cpuHz * gpu.DotDivider() / kGpuHz + 1;
    } else if (n == 1 && (source & 1)) {
        clocks = static_cast<Wide>(LineClock(Tick(1) + ticks) - cpu.clock) + 1;
    } else {
        clocks = clocks * (n == 2 && (source & 2) ? 8 : 1) * cpuHz / kSystemHz;
    }
    Schedule(kTimer0 + n, cpu.clock + std::max<int64_t>(1, static_cast<int64_t>(clocks)));
}

void Board::TimerEvent(int n) {
    Timer &t = m_timer[n];
    TimerValue(n);
    t.fired = true;
    if (t.mode & 0x80) {
        t.mode ^= 0x400;
        if (!(t.mode & 0x400)) {
            Raise(kIrqTimer0 + n);
        }
    } else {
        Raise(kIrqTimer0 + n);
    }
    SetTimer(n);
}

// --- DMA ---

void Board::UpdateDmaIrq() {
    const bool was = m_dicr >> 31;
    const bool on = (m_dicr & 0x8000) || ((m_dicr & 0x800000) && (m_dicr >> 24 & m_dicr >> 16 & 0x7F));
    m_dicr = (m_dicr & 0x7FFFFFFF) | static_cast<uint32_t>(on) << 31;
    if (on && !was) {
        Raise(kIrqDma);
    }
}

// What was just drawn keeps the GPU busy after what it had already
void Board::DrawCost() {
    const int64_t clocks = gpu.TakeCost();
    if (m_drawFree) {
        return;
    }
    if (m_gpuBusy + System(256) < cpu.clock) {
        gpu.Waited();
    }
    if (clocks) {
        int64_t take = m_config.zn2 ? AtRate(clocks) : System(clocks); // (the later chip: at the CPU's 50 MHz)
        if (cpuHz != m_baseHz) { // (Slowdown: Off: what is drawn after a frame's first 4 ms takes no time)
            take = std::min(take, std::max<int64_t>(0, static_cast<int64_t>(cpuHz) * kOffDrawMs / 1000 - m_drawn));
            m_drawn += take;
        }
        m_gpuBusy = std::max(m_gpuBusy, cpu.clock) + take;
    }
    if (gpu.TakeInterrupt()) {
        Raise(kIrqGpu);
    }
}

void Board::StartDma(int channel) {
    Dma &d = m_dma[channel];
    if (!(d.control & 1u << 24) || !(m_dpcr >> (channel * 4 + 3) & 1)) {
        return;
    }
    const int sync = d.control >> 9 & 3;
    const bool asked = channel == 5 && m_config.cart == Cart::kNamco12; // (System 12's ROMs ask for it themselves)
    if (sync == 0 && !(d.control & 1u << 28) && !asked) {
        return;
    }
    const bool fromRam = d.control & 1;
    const uint32_t step = d.control & 2 ? ~3u : 4, mask = cpu.ramMask & ~3u;
    uint32_t at = d.address & 0xFFFFFC;
    auto word = [&](uint32_t address) {
        uint32_t v;
        memcpy(&v, &ram[address & mask], 4);
        return v;
    };
    int64_t clocks = 0;
    if (!fromRam && channel != 6) {
        cpu.CodeChanged();
    }

    if (channel == 2 && sync == 2) {
        // A list of drawing commands: walked as fast as the GPU draws, the CPU going on meanwhile
        m_listAt = d.address;
        KeepList();
        WalkList(true);
        return;
    }

    uint32_t words = d.block & 0xFFFF, blocks = 1;
    if (sync == 0) {
        words = words ? words : 0x10000;
    } else {
        blocks = d.block >> 16 ? d.block >> 16 : 0x10000;
        words = (words ? words : 0x10000) * blocks;
    }
    if (channel == 1) { // (pictures: once they are decoded)
        MovieOut();
        return;
    }
    for (uint32_t i = 0; i < words; i++, at += step) {
        uint32_t value = 0;
        if (fromRam) {
            value = word(at);
            if (channel == 2) {
                gpu.Command(value);
            } else if (channel == 4) {
                spu.DmaWrite(value);
            } else if (channel == 0) {
                m_mdec.Command(value);
            }
        } else {
            if (channel == 6) {
                value = i + 1 == words ? 0xFFFFFF : (at - 4) & 0xFFFFFF;
            } else if (channel == 2) {
                value = gpu.ReadData();
            } else if (channel == 4) {
                value = spu.DmaRead();
            } else if (channel == 5 && m_config.cart == Cart::kNamco12) {
                // (from the program's ROM or the others: by the top bit of where, or by where the program put that window)
                const uint32_t start = m_key.takes ? m_key.dma : m_romDma;
                const bool program = start >> 31 || m_memory[0] == 0x1F300000;
                const std::vector<uint8_t> &rom = program ? m_roms.bios : m_roms.banked;
                const size_t from = (start & (program ? 0xFFFFFFu : 0x7FFFFFFFu)) + size_t{i} * 4;
                if (from + 4 <= rom.size()) {
                    memcpy(&value, &rom[from], 4);
                }
            }
            memcpy(&ram[at & mask], &value, 4);
        }
    }
    m_key.takes = channel == 5 ? 0 : m_key.takes;
    if (logUnknown && (channel == 3 || channel == 5)) {
        fprintf(stderr, "[zn] dma %d: %u words, control %08x at pc %08x\n", channel, words, d.control, cpu.pc);
    }
    DrawCost();
    // How long it has the bus (a console's times: tools/reference/zn-cpu). At once: seven clocks to start and one a word, four
    // or five more for each kilobyte's page of RAM and five for each 128 words. In blocks: eight more for each, with the bus free between
    const uint32_t from = d.address & 0xFFFFFC, block = sync == 1 ? words / std::max<uint32_t>(blocks, 1) : words;
    auto pages = [&](uint32_t n) { return std::abs(static_cast<int>((from + (step == 4 ? 4 : -4) * static_cast<int64_t>(n - 1)) >> 10) - static_cast<int>(from >> 10)); };
    clocks = 7 + words + (fromRam ? 4 : 5) * static_cast<int64_t>(pages(words)) + words / 128 * 5;
    int64_t held = clocks, period = clocks;
    if (channel == 4) { // (the sound chip's half words, at the speed the program set)
        const uint32_t set = m_memory[5];
        const int delay = static_cast<int>(set & 1u << 29 ? set >> 24 & 15 : fromRam ? set & 15 : set >> 4 & 15);
        const int64_t word4 = 2 * (delay + 2);
        clocks = held = period = 7 + words * word4 + (fromRam ? 2 : -1);
        if (sync == 1) {
            held = block * word4 + 7;
            period = held + 1;
            clocks = period * blocks - 1;
        }
    } else if (channel == 5) { // (the ROMs' half words, at the speed the program set for this)
        const uint32_t set = m_memory[2];
        const int delay = static_cast<int>(set & 1u << 29 ? set >> 24 & 15 : set >> 4 & 15);
        clocks = held = period = 7 + int64_t{words} * 2 * (delay + 2);
    } else if (sync == 1) {
        held = block + 7;
        period = block + 8;
        clocks = period * blocks - 1;
        if (channel == 2) { // (a picture sent or read back: as fast as the GPU takes it, 1.71 clocks a word or 2.21)
            clocks = std::max(clocks, int64_t{words} * (fromRam ? 171 : 221) / 100);
            period = std::max(period, clocks / blocks);
        }
    }
    const int64_t end = cpu.clock + System(clocks);
    cpu.TakeBus(end, std::max<int64_t>(System(period), 1), System(held));
    if (sync == 1) {
        d.address = at & 0xFFFFFF;
        d.block &= 0xFFFF;
    }
    if (channel == 0) { // (the decoder takes the data as it works through it)
        m_mdecIn = std::max(end, std::max(m_mdecIn, cpu.clock + AtRate(kFirstBlock)) + AtRate(int64_t{m_mdec.TakePieces()} * m_mdec.BlocksAPiece() * kBlockClocks));
        Schedule(kDma0, m_mdecIn);
        MovieOut();
        return;
    }
    Schedule(kDma0 + channel, end);
}

// The movie decoder's pictures to RAM, if as many are decoded as the program has asked for; if not, as more data comes
void Board::MovieOut() {
    Dma &d = m_dma[1];
    if (!(d.control & 1u << 24) || !(m_dpcr >> 7 & 1) || m_at[kDma0 + 1] != kNever) {
        return;
    }
    const uint32_t words = ((d.block & 0xFFFF) ? d.block & 0xFFFF : 0x10000) * (d.block >> 16 ? d.block >> 16 : 0x10000);
    if (m_mdec.Waiting() < words) {
        return;
    }
    const uint32_t mask = cpu.ramMask & ~3u;
    for (uint32_t i = 0; i < words; i++) {
        const uint32_t value = m_mdec.Read();
        memcpy(&ram[(d.address + i * 4) & mask], &value, 4);
    }
    d.address = (d.address + words * 4) & 0xFFFFFF;
    d.block &= 0xFFFF;
    m_mdecFree = std::max(m_mdecFree, cpu.clock + AtRate(kFirstBlock)) + AtRate(int64_t{words} * m_mdec.BlocksAPiece() * kBlockClocks / m_mdec.WordsAPiece());
    // (the bus is taken for a block of the program's at a time, as they are decoded)
    const int64_t block = std::min<uint32_t>((d.block & 0xFFFF) ? d.block & 0xFFFF : 0x10000, words);
    cpu.TakeBus(m_mdecFree, std::max<int64_t>((m_mdecFree - cpu.clock) * block / words, 1), System(block + 7));
    Schedule(kDma0 + 1, m_mdecFree);
}

// What of the list just started is on the tasks' stacks
void Board::KeepList() {
    m_kept.clear();
    if (!keepsLists || !m_config.stacksSize) {
        return;
    }
    const uint32_t mask = cpu.ramMask & ~3u;
    uint32_t at = m_listAt;
    for (int n = 0; n < 0x10000 && !(at & 0x800000); n++) { // (a list may be a ring for a moment)
        uint32_t header;
        memcpy(&header, &ram[at & mask], 4);
        if ((at & mask) - m_config.stacks < m_config.stacksSize && !Kept(at & mask)) {
            m_kept.push_back(at & mask);
            for (uint32_t i = 0; i <= header >> 24; i++) {
                uint32_t v;
                memcpy(&v, &ram[(at + i * 4) & mask], 4);
                m_kept.push_back(v);
            }
        }
        at = header & 0xFFFFFF;
    }
}

// The header and the words of the one kept from there (none: null)
const uint32_t *Board::Kept(uint32_t at) const {
    for (size_t i = 0; i + 1 < m_kept.size(); i += 2 + (m_kept[i + 1] >> 24)) {
        if (m_kept[i] == at) {
            return &m_kept[i + 1];
        }
    }
    return nullptr;
}

// Some of the list, up to where the GPU has enough to do for a while. A game may join its list into a ring for a moment
// (Sonic Wings Limited does) and undo it before the walk comes round, so it cannot be walked all at once.
void Board::WalkList(bool first) {
    const uint32_t mask = cpu.ramMask & ~3u;
    const int64_t slice = cpu.clock + System(kListSlice);
    int64_t now = cpu.clock - (first ? System(2) : 0);
    m_listDone = false;
    int64_t nodes = 0, taken = 0;
    while (std::max(now, m_gpuBusy) < slice) {
        uint32_t header;
        memcpy(&header, &ram[m_listAt & mask], 4);
        const uint32_t *const kept = m_kept.empty() ? nullptr : Kept(m_listAt & mask);
        if (kept) {
            keptDrawn += header != *kept;
            header = *kept;
        }
        listsAstray += !(m_listAt & mask);
        const uint32_t count = header >> 24;
        for (uint32_t i = 1; i <= count; i++) {
            uint32_t v;
            memcpy(&v, &ram[(m_listAt + i * 4) & mask], 4);
            if (kept) {
                keptDrawn += v != kept[i];
                v = kept[i];
            }
            gpu.Command(v);
        }
        now += System(count ? 13 + count : 10); // (measured: tools/reference/zn-cpu)
        nodes++;
        taken += 6 + count;
        if (count) {
            DrawCost();
        }
        m_listAt = header & 0xFFFFFF;
        if (m_listAt & 0x800000) {
            m_listDone = true;
            m_kept.clear();
            break;
        }
    }
    m_dma[2].address = m_listAt;
    const int64_t end = std::max(now, m_gpuBusy) + (m_listDone ? 0 : 1);
    // (it has the bus a little for every piece of the list: here as if they were all alike and evenly spaced)
    cpu.TakeBus(end, std::max<int64_t>((end - cpu.clock + System(first ? 2 : 0)) / nodes, 1), System(taken / nodes));
    Schedule(kDma0 + 2, end);
}

void Board::FinishDma(int channel) {
    if (channel == 2 && (m_dma[2].control >> 9 & 3) == 2 && !m_listDone) {
        if (m_dma[2].control & 1u << 24) { // (or the program stopped it)
            WalkList();
        }
        return;
    }
    m_dma[channel].control &= ~(1u << 24 | 1u << 28);
    if (m_dicr >> (16 + channel) & 1) {
        m_dicr |= 1u << (24 + channel);
    }
    UpdateDmaIrq();
}

// --- The serial port: the security chips and the microcontroller ---

void Board::SerialIrq() {
    m_sioStatus |= kSioIrq;
    Raise(kIrqSerial);
}

void Board::SerialTick() {
    m_at[kSerial] = kNever;
    if (m_sioTxBits == 0 && (m_sioControl & 1) && !(m_sioStatus & kTxEmpty)) {
        m_sioTxBits = m_sioRxBits = 8;
        m_sioTxShift = m_sioTx;
        m_sioRxShift = 0;
        m_sioStatus |= kTxEmpty | kTxReady;
    }
    if (m_sioTxBits) {
        auto clock = [this](int level) {
            m_security[0].Clock(level);
            m_security[1].Clock(level);
            if (mcu.Clock(level)) {
                m_at[kMcu] = cpu.clock + cpuHz / 20000;
            }
        };
        clock(0);
        m_security[0].DataIn(m_sioTxShift & 1);
        m_security[1].DataIn(m_sioTxShift & 1);
        const int in = m_security[0].Out() & m_security[1].Out() & mcu.Out();
        m_sioTxShift >>= 1;
        clock(1);
        m_sioRxShift = static_cast<uint8_t>(m_sioRxShift >> 1 | in << 7);
        if (--m_sioTxBits == 0) {
            if (m_sioStatus & kRxReady) {
                m_sioStatus |= kOverrun;
            } else {
                m_sioRx = m_sioRxShift;
                m_sioStatus |= kRxReady;
            }
            if (m_sioControl & 0xC00) {
                SerialIrq();
            }
        }
    }
    if (m_sioTxBits || !(m_sioStatus & kTxEmpty)) {
        static constexpr int kScale[4] = {1, 1, 16, 64};
        m_at[kSerial] = cpu.clock + System(std::max(1, m_sioBaud * kScale[m_sioMode & 3]));
    }
}

void Board::SerialWrite(uint32_t offset, uint32_t value, int size) {
    switch (offset & 0xE) {
    case 0x0: {
        m_sioTx = static_cast<uint8_t>(value);
        m_sioStatus &= ~(kTxReady | kTxEmpty);
        static constexpr int kScale[4] = {1, 1, 16, 64};
        if (m_at[kSerial] == kNever) {
            Schedule(kSerial, cpu.clock + System(std::max(1, m_sioBaud * kScale[m_sioMode & 3])));
        }
        break;
    }
    case 0x8:
        m_sioMode = static_cast<uint16_t>(value);
        if (size == 4) {
            SerialWrite(0xA, value >> 16, 2);
        }
        break;
    case 0xA:
        m_sioControl = static_cast<uint16_t>(value);
        if (m_sioControl & 0x40) {
            m_sioStatus |= kTxReady | kTxEmpty;
            m_sioStatus &= ~(kRxReady | kOverrun | kSioIrq);
            m_sioTxBits = 0;
            m_at[kSerial] = kNever;
        }
        if (m_sioControl & 0x10) {
            m_sioStatus &= ~(kSioIrq | kOverrun);
            m_sioControl &= ~0x10;
        }
        break;
    case 0xE:
        m_sioBaud = static_cast<uint16_t>(value);
        break;
    default:
        break;
    }
}

uint32_t Board::SerialRead(uint32_t offset) {
    switch (offset & 0xE) {
    case 0x0: {
        const uint32_t v = m_sioRx;
        m_sioStatus &= ~kRxReady;
        m_sioRx = 0xFF;
        return v;
    }
    case 0x4: return m_sioStatus;
    case 0x8: return m_sioMode | static_cast<uint32_t>(m_sioControl) << 16;
    case 0xA: return m_sioControl;
    case 0xE: return m_sioBaud;
    default: return 0;
    }
}

// --- The memory map ---

const uint8_t *Board::RomAt(uint32_t address, uint32_t &room) const {
    const std::vector<uint8_t> *rom = nullptr;
    uint32_t at = 0;
    if (address >= 0x1FC00000 && address < 0x20000000) {
        rom = &m_roms.bios;
        at = address & (m_config.cart == Cart::kNamco12 || m_config.cart == Cart::kNamco11 ? 0x3FFFFF : 0x7FFFF);
    } else if (m_config.cart == Cart::kNamco11) { // (eight windows of 1 MB)
        if (address >= 0x1F000000 && address < 0x1F800000) {
            rom = &m_roms.banked;
            at = static_cast<uint32_t>(m_eleven.window[address >> 20 & 7]) << 20 | (address & 0xFFFFF);
        }
    } else if (m_config.cart == Cart::kNamco12) { // (2 MB at a time)
        if (address >= 0x1FA00000) {
            rom = &m_roms.banked;
            at = m_bank * 0x200000 + (address & 0x1FFFFF);
        }
    } else if (m_config.cart == Cart::kCapcom) {
        if (address >= 0x1FB80000 && address < 0x1FC00000) {
            rom = &m_roms.country;
            at = address & 0x7FFFF;
        } else if (address >= 0x1F000000 && address < 0x1F400000) {
            rom = &m_roms.banked;
            at = address & 0x3FFFFF;
        } else if (address >= 0x1F400000 && address < 0x1F800000) {
            rom = &m_roms.banked;
            at = 0x400000 + (m_bank & 15) * 0x400000 + (address & 0x3FFFFF);
        }
    } else if (m_gnet) {
        return address >= 0x1F000000 && address < 0x1F800000 ? m_gnet->At(address & 0x7FFFFF, room) : nullptr;
    } else if (m_config.cart != Cart::kVideoSystem) { // (Tecmo's, Raizing's and Taito's: 8 MB at a time)
        if (address >= 0x1F000000 && address < 0x1F800000) {
            rom = &m_roms.banked;
            at = m_bank * 0x800000 + (address & 0x7FFFFF);
        }
    } else if (address >= 0x1FB00000 && address < 0x1FC00000) {
        rom = &m_roms.banked;
        at = m_bank * 0x100000 + (address & 0xFFFFF);
    } else if (address >= 0x1F000000 && address < 0x1F800000) {
        rom = &m_roms.fixed;
        at = address & 0x7FFFFF;
    }
    if (!rom || at >= rom->size()) {
        return nullptr;
    }
    room = static_cast<uint32_t>(rom->size()) - at;
    return rom->data() + at;
}

uint32_t Board::Fetch(uint32_t address) {
    uint32_t room = 0, value = 0;
    const uint8_t *p = RomAt(address, room);
    if (!p || room < 4) {
        cpu.BusError();
        return 0;
    }
    memcpy(&value, p, 4);
    return value;
}

// How long the parts outside the PlayStation's chip take, at the speeds the program set (a console's, measured with his own
// settings: tools/reference/zn-cpu). In the CPU's clocks. A ZN-2's ROMs answer sooner than that rule says: footage of a real one
// starting Street Fighter EX 2 has its loads take what they do here only if the banked ROM is read 16 bits at a time, though the
// game sets 8, with the waits counted in the CPU's own 50 MHz clocks. Rival Schools' then agree as well (docs/ZN.md).
bool Board::Outside(uint32_t address, int size, bool write, External &time) const {
    int part;
    if (address >= 0x1F802000 && address < 0x1F804000) {
        part = 7;
    } else if (address >= 0x1F801C00 && address < 0x1F802000) {
        part = 5;
    } else if (address >= 0x1F801800 && address < 0x1F801810) {
        part = 6;
    } else if (address >= 0x1FC00000 && address < 0x20000000) {
        part = 4;
    } else if (address >= 0x1FA00000 && address < 0x1FC00000) {
        part = 3;
    } else if (address >= 0x1F000000 && address < 0x1F800000) {
        part = 2;
    } else {
        return false;
    }
    const uint32_t set = m_memory[part];
    auto com = [&](int n) { return static_cast<int>(m_memory[8] >> (n * 4) & 15); };
    const bool recovers = set & 0x100, holds = set & 0x200, floats = set & 0x400, strobes = set & 0x800;
    const bool zn2 = m_config.zn2 && part >= 2 && part <= 4;
    const auto clocks = [&](int n) { return zn2 ? n : static_cast<int>(System(n)); };
    const int units = std::max(1, size / (set & 0x1000 || (zn2 && part == 2) ? 2 : 1));
    int access, unit, recovery = 0;
    if (write) {
        access = static_cast<int>(set & 15);
        if (strobes) {
            access = std::max(access, com(3));
        }
        access += holds ? com(1) : 0;
        recovery = recovers ? com(0) + (strobes ? 1 : 0) - 1 : 0;
        time.turn = clocks(recovers ? std::max(com(0) - 2, -1) : -1);
        unit = access + (recovers ? com(0) + 1 : 2);
        access += 2 + unit * (units - 1);
    } else {
        access = static_cast<int>(set >> 4 & 15);
        unit = access + 2 + (recovers ? std::max(com(0) - 1, 0) : 0) + (floats ? com(2) : 0) + (recovers && floats ? 1 : 0);
        if (strobes) {
            unit += recovers ? std::max(com(3) - com(0), 0) : com(3);
            access = std::max(access, com(3));
        }
        recovery = (recovers ? com(0) : 0) + (floats ? com(2) + 1 : 0);
        access += 2 + unit * (units - 1);
    }
    time.access = clocks(access);
    time.recovery = clocks(recovery);
    return true;
}

// Every access to a register, for tools/reference/zn-board
static const bool kLogBus = getenv("MARE_BUS_LOG") != nullptr;

void Board::LogBus(char kind, uint32_t address, uint32_t value, int size) const {
    if (kLogBus) {
        fprintf(stderr, "bus %llu %c %07X %0*X\n", static_cast<unsigned long long>(cpu.clock), kind, address & 0xFFFFFFF, size * 2, value & (0xFFFFFFFFu >> (32 - size * 8)));
    }
}

// (the lines and fields it tells of change with an event of ours; that it has drawn all it was given does not)
bool Board::Steady(uint32_t address, uint32_t &value, int64_t &end) const {
    if (address != 0x1F801814) {
        return false;
    }
    const bool busy = cpu.clock < m_gpuBusy;
    value = gpu.Status(busy);
    if (busy) {
        end = m_gpuBusy;
    }
    return true;
}

uint32_t Board::Read(uint32_t address, int size) {
    if (address >= 0x1F801000 && address < 0x1F803000) {
        const uint32_t value = ReadRegister(address, size);
        LogBus('R', address, value, size);
        return value;
    }
    if (address >= 0x1F000000 && address < 0x20000000) {
        if (uint32_t value = 0; m_config.keyed && KeyRead(address, value, size)) {
            return value;
        }
        if (m_config.cart == Cart::kNamco12 && address < 0x1F800000) {
            uint32_t value = 0;
            if (address >= 0x1F140000 && address < 0x1F141000) { // (the EEPROM: a byte in each half word)
                for (int i = 0; i < size; i++) {
                    const uint32_t a = address + static_cast<uint32_t>(i), cell = a >> 1 & 0x7FF;
                    value |= (a & 1 ? 0 : cpu.clock < m_eepromBusy ? m_lastWrite ^ 0x80u : eeprom[cell]) << (i * 8);
                }
                return value;
            }
            RunSound();
            if (!m_maker->GameRead(address, value, size)) {
                value = 0xFFFFFFFFu >> (32 - size * 8);
                if (logUnknown) {
                    fprintf(stderr, "[zn] read%d %08x at pc %08x\n", size * 8, address, cpu.pc);
                }
            }
            return value;
        }
        if (m_config.cart == Cart::kNamco11 && address >= 0x1F800000 && address < 0x1FC00000) {
            const uint32_t value = Read11(address, size);
            LogBus('R', address, value, size);
            return value;
        }
        if (address >= 0x1FA00000 && address < 0x1FB00000 && m_config.cart != Cart::kNamco12) {
            uint32_t value = 0;
            for (int i = 0; i < size; i++) {
                value |= ReadZn(address + static_cast<uint32_t>(i)) << (i * 8);
            }
            LogBus('R', address, value, size);
            return value;
        }
        if (m_config.cart == Cart::kCapcom && address >= 0x1FB40010 && address < 0x1FB40024) {
            const uint32_t kicks = 0xFFFFFF00 | (address < 0x1FB40020 ? inputs.kick1 : inputs.kick2);
            return kicks >> ((address & 3) * 8) & (0xFFFFFFFFu >> (32 - size * 8));
        }
        uint32_t room = 0, value = 0;
        if (m_maker && address >= 0x1FB00000 && address < 0x1FC00000 && m_config.cart != Cart::kNamco12) {
            if (m_config.cart == Cart::kTaito && address < 0x1FB00400) { // (the FRAM: a byte in each half word)
                for (int i = 0; i < size; i++) {
                    const uint32_t a = address + static_cast<uint32_t>(i);
                    value |= static_cast<uint32_t>(a & 1 ? 0 : eeprom[kEepromSize + ((a & 0x3FF) >> 1)]) << (i * 8);
                }
                return value;
            }
            RunSound();
            if (m_maker->GameRead(address, value, size)) {
                return value;
            }
        }
        if (const uint8_t *p = RomAt(address, room)) {
            memcpy(&value, p, std::min<size_t>(static_cast<size_t>(size), room));
            return value;
        }
        if (m_gnet && address < 0x1F800000) { // (a flash that was told something, or the card's own registers)
            RunSound();
            m_gnet->GameRead(address, value, size);
            return value;
        }
        if (logUnknown) {
            fprintf(stderr, "[zn] read%d %08x at pc %08x\n", size * 8, address, cpu.pc);
        }
        return 0xFFFFFFFFu >> (32 - size * 8);
    }
    if (logUnknown) {
        fprintf(stderr, "[zn] bus error: read%d %08x at pc %08x\n", size * 8, address, cpu.pc);
    }
    cpu.BusError();
    return 0;
}

void Board::Write(uint32_t address, uint32_t value, int size) {
    if ((address >= 0x1F801000 && address < 0x1F803000) || (address >= 0x1FA00000 && address < 0x1FB00000)) {
        LogBus('W', address, value, size);
    }
    if (address >= 0x1F801000 && address < 0x1F803000) {
        WriteRegister(address, value, size);
    } else if (m_config.cart == Cart::kNamco12 && address >= 0x1F000000 && address < 0x20000000) {
        WriteNamco(address, value, size);
    } else if (m_config.cart == Cart::kNamco11 && address >= 0x1F000000 && address < 0x20000000) {
        Write11(address, value, size);
    } else if (address >= 0x1FA00000 && address < 0x1FC00000) {
        if (m_maker && address >= 0x1FB00000) {
            RunSound();
            if (m_maker->GameWrite(address, value, size)) {
                return;
            }
        }
        for (int i = 0; i < size; i++) {
            WriteZn(address + static_cast<uint32_t>(i), value >> (i * 8) & 0xFF);
        }
    } else if (m_gnet && address >= 0x1F000000 && address < 0x1F800000) {
        RunSound();
        m_gnet->GameWrite(address, value, size);
    } else if (address >= 0x1F000000 && address < 0x20000000) {
        if (logUnknown) {
            fprintf(stderr, "[zn] write%d %08x = %x at pc %08x\n", size * 8, address, value, cpu.pc);
        }
    } else {
        if (logUnknown) {
            fprintf(stderr, "[zn] bus error: write%d %08x = %x at pc %08x\n", size * 8, address, value, cpu.pc);
        }
        cpu.BusError();
    }
}

// System 12's connector: player 2, player 1, the coins and switches, and buttons 4 to 6 of both
const uint8_t *Board::NamcoControls() {
    auto player = [this](uint8_t port, int start) { // (the stick's four the other way round: up is the highest)
        return static_cast<uint8_t>((port & 0x70) | (port & 1) << 3 | (port & 2) << 1 | (port & 4) >> 1 | (port & 8) >> 3 | (inputs.system >> start & 1) << 7);
    };
    m_namco[0] = player(inputs.p2, 1);
    m_namco[1] = player(inputs.p1, 0);
    m_namco[2] = static_cast<uint8_t>((inputs.service >> 1 & 1) << 7 | (inputs.service & 1) << 6 | (inputs.system >> 4 & 1) << 5 | (inputs.system >> 5 & 1) << 4 | 0xF);
    m_namco[3] = static_cast<uint8_t>((inputs.kick2 & 7) << 5 | (inputs.kick1 & 7) << 1 | 0x11);
    return m_namco;
}

// Tekken Tag Tournament's key chip, in the ROMs' window: two words written to it are answered (what is known of the answers, from
// MAME's namcos12.cpp, is all the game asks), and it gives the ROM's DMA a second start
bool Board::KeyRead(uint32_t address, uint32_t &value, int size) {
    if ((address & ~0x800003u) == 0x1F700000) {
        m_key.takes = 1;
        value = 0;
        return true;
    }
    if ((address & ~0x80003u) != 0x1FB00000) {
        return false;
    }
    uint32_t whole = 0x8000; // (not busy)
    if (address & 0x80000) {
        const uint32_t a = m_key.asked[0], b = m_key.asked[1];
        whole = m_key.count != 2                          ? 0
                : a == 0x806D2C24 && b == 0xD5545715      ? 0x36E2
                : a == 0x804C2C84 && b == 0xD5545615      ? 0x2651
                : a == 0x2AABA8E6 && b == 0x00820040      ? 0x41860000
                : a == 0x2AABA592 && b == 0x01780544      ? 0x3C7D0000
                : (b >> 16 & 0xFF) == 0xA9                ? 0x552E552E
                                                          : 0;
        if (logUnknown) {
            fprintf(stderr, "[zn] key chip: %d words, %08x %08x -> %08x at pc %08x\n", m_key.count, a, b, whole, cpu.pc);
        }
    }
    value = whole >> ((address & 3) * 8) & (0xFFFFFFFFu >> (32 - size * 8));
    return true;
}

bool Board::KeyWrite(uint32_t address, uint32_t value, int size) {
    if ((address & ~0x80003u) != 0x1FB00000) {
        return false;
    }
    for (int i = 0; i < size; i += 2, value >>= 16) { // (a half word at a time)
        const bool high = (address + static_cast<uint32_t>(i)) & 2;
        const uint32_t half = value & 0xFFFF;
        if (address & 0x80000) {
            m_key.count = high ? m_key.count : 0;
        } else {
            m_key.dma = high ? m_key.dma | half << 16 : half;
            if (m_key.count != 2) {
                uint32_t &asked = m_key.asked[m_key.count];
                asked = high ? asked | half << 16 : half;
                m_key.count = static_cast<uint8_t>(m_key.count + (high ? 1 : 0));
            }
        }
    }
    return true;
}

// System 12's own: the bank, the RAM both halves see, the EEPROM, and where the ROM's DMA is to read from
void Board::WriteNamco(uint32_t address, uint32_t value, int size) {
    if (m_config.keyed && KeyWrite(address, value, size)) {
        return;
    }
    if (address >= 0x1F140000 && address < 0x1F141000) {
        for (int i = 0; i < size; i++) {
            const uint32_t a = address + static_cast<uint32_t>(i);
            uint8_t &cell = eeprom[a >> 1 & 0x7FF];
            const uint8_t v = static_cast<uint8_t>(value >> (i * 8));
            if (!(a & 1) && cpu.clock >= m_eepromBusy && cell != v) {
                cell = m_lastWrite = v;
                eepromChanged = true;
                m_eepromBusy = cpu.clock + cpuHz / 5000;
            }
        }
        return;
    }
    if (address >= 0x1F700000 && address < 0x1F710000) {
        m_romDma = (address & 0xFFFE) | value << 16;
        return;
    }
    if (address == 0x1F000000) {
        m_bank = value & 0xFFFF;
        return;
    }
    if (address == 0x1F018000) {
        if (m_config.watchdog > 0) {
            m_at[kWatchdog] = cpu.clock + static_cast<int64_t>(m_config.watchdog * static_cast<double>(cpuHz));
        }
        return;
    }
    RunSound();
    if (controlsLate) {
        m_said.push_back({0, address, value, size});
    }
    if (!m_maker->GameWrite(address, value, size) && logUnknown) {
        fprintf(stderr, "[zn] write%d %08x = %x at pc %08x\n", size * 8, address, value, cpu.pc);
    }
}

// --- System 11 ---

// Its connector as the C76 has it: buttons 1 to 3 on a player's own port, or with the rest on the converter (player 1's) and
// where a fourth player's stick would be (player 2's)
const Namco11Controls &Board::Controls11() {
    auto player = [this](uint8_t port, int start) {
        return static_cast<uint16_t>(0xFF00 | (port & 0x70) | (port & 1) << 3 | (port & 2) << 1 | (port & 4) >> 1 | (port & 8) >> 3 | (inputs.system >> start & 1) << 7);
    };
    m_controls11.port[2] = player(inputs.p1, 0);
    m_controls11.port[3] = player(inputs.p2, 1);
    m_controls11.port[1] = static_cast<uint16_t>(0xFF0F | (inputs.service >> 1 & 1) << 7 | (inputs.service & 1) << 6 | (inputs.system >> 4 & 1) << 5 | (inputs.system >> 5 & 1) << 4);
    m_controls11.port[0] = static_cast<uint16_t>(0xFFCF | (inputs.kick2 & 3) << 4);
    for (size_t i = 0; i < 2; i++) {
        if (const uint8_t pin = m_config.converter[i]) {
            m_controls11.analog[pin] = inputs.kick1 >> i & 1 ? 0xFF : 0x00;
        }
    }
    return m_controls11;
}

// The key chips of the ROM boards: what is known of them (MAME's ns11prot.cpp) is all these games ask
uint32_t Board::Keycus(uint32_t at) const {
    const uint16_t *k = m_eleven.key;
    if (m_config.keycus == 406 && at == 0 && k[1] == 0x1234 && k[2] == 0x5678 && k[3] == 0x000F) {
        return 0x3256;
    }
    if (m_config.keycus == 409 && at == 7) { // (two colours mixed)
        const uint32_t second = (k[1] - 1u) & 0x1F, third = (0x20u - k[1]) & 0x1F;
        uint32_t mixed = 0;
        for (int shift = 0; shift < 15; shift += 5) {
            mixed |= (((k[3] >> shift & 0x1F) * second + (k[7] >> shift & 0x1F) * third) / 0x1F & 0x1F) << shift;
        }
        return mixed;
    }
    if (logUnknown) {
        fprintf(stderr, "[zn] key chip read %u at pc %08x\n", at, cpu.pc);
    }
    return 0xFFFF;
}

uint32_t Board::Read11(uint32_t address, int size) {
    uint32_t value = 0;
    if (address >= 0x1FA20000 && address < 0x1FA20020) {
        for (int i = 0; i < size; i++) {
            const uint32_t a = address + static_cast<uint32_t>(i);
            value |= (Keycus(a >> 1 & 15) >> ((a & 1) * 8) & 0xFF) << (i * 8);
        }
        return value;
    }
    if (address >= 0x1FA30000 && address < 0x1FA31000) { // (the EEPROM: a byte in each half word)
        for (int i = 0; i < size; i++) {
            const uint32_t a = address + static_cast<uint32_t>(i);
            value |= (a & 1 ? 0 : cpu.clock < m_eepromBusy ? m_lastWrite ^ 0x80u : eeprom[a >> 1 & 0x7FF]) << (i * 8);
        }
        return value;
    }
    RunSound();
    if (m_maker->GameRead(address, value, size)) {
        return value;
    }
    if (logUnknown) {
        fprintf(stderr, "[zn] read%d %08x at pc %08x\n", size * 8, address, cpu.pc);
    }
    return 0xFFFFFFFFu >> (32 - size * 8);
}

void Board::Write11(uint32_t address, uint32_t value, int size) {
    if (address >= 0x1FA10020 && address < 0x1FA10030) {
        for (int i = 0; i < size; i += 2) {
            const uint32_t v = value >> (i * 8);
            m_eleven.window[(address + static_cast<uint32_t>(i)) >> 1 & 7] = static_cast<uint8_t>((v & 0xC0) >> 4 | (v & 3));
        }
        return;
    }
    if (address >= 0x1FA20000 && address < 0x1FA20020) {
        for (int i = 0; i < size; i += 2) {
            m_eleven.key[(address + static_cast<uint32_t>(i)) >> 1 & 15] = static_cast<uint16_t>(value >> (i * 8));
        }
        return;
    }
    if (address >= 0x1FA30000 && address < 0x1FA31000) {
        for (int i = 0; i < size; i++) {
            const uint32_t a = address + static_cast<uint32_t>(i);
            uint8_t &cell = eeprom[a >> 1 & 0x7FF];
            const uint8_t v = static_cast<uint8_t>(value >> (i * 8));
            if (!(a & 1) && cpu.clock >= m_eepromBusy && cell != v) {
                cell = m_lastWrite = v;
                eepromChanged = true;
                m_eepromBusy = cpu.clock + cpuHz / 5000;
            }
        }
        return;
    }
    RunSound();
    if (controlsLate) {
        m_said.push_back({0, address, value, size});
    }
    if (!m_maker->GameWrite(address, value, size) && logUnknown) {
        fprintf(stderr, "[zn] write%d %08x = %x at pc %08x\n", size * 8, address, value, cpu.pc);
    }
}

uint32_t Board::ReadZn(uint32_t address) {
    const uint32_t a = address & 0xFFFFF;
    if (a >= 0xF0000 && a < 0xF0800) {
        // While a byte is being burnt the chip gives it back with its top bit turned over
        return cpu.clock < m_eepromBusy ? m_lastWrite ^ 0x80u : eeprom[a & 0x7FF];
    }
    if (onInputs && (a <= 0x00300 || a == 0x10000 || a == 0x10100) && !(a & 0xFF)) { // (whichever is looked at first: RayStorm's is player 2's)
        onInputs(onInputsContext);
    }
    switch (a) {
    case 0x00000: return inputs.p1;
    case 0x00100: return inputs.p2;
    case 0x00200: return inputs.service;
    case 0x00300: return inputs.system;
    case 0x10000: return inputs.p3;
    case 0x10100: return inputs.p4;
    case 0x10200: return m_config.videoRam == 1 ? 0x61 : 0x69; // revision 1, 1 or 2 MB of video memory, 4 MB of RAM
    case 0x10300: return m_select;
    case 0x20000: return m_coin;
    case 0x60000: // (the ZN-2's program waits for this to change)
        m_zn2Toggle ^= 8;
        return m_zn2Toggle;
    default:
        return a < 0x10104 ? 0xFF : 0;
    }
}

void Board::WriteZn(uint32_t address, uint32_t value) {
    if (address >= 0x1FB00000) {
        if (m_config.cart == Cart::kTaito && address < 0x1FB00400) {
            uint8_t &cell = eeprom[kEepromSize + ((address & 0x3FF) >> 1)];
            if (!(address & 1) && cell != value) {
                cell = static_cast<uint8_t>(value);
                eepromChanged = true;
            }
            return;
        }
        // (the ROM's bank: Tecmo's and Taito's boards have it elsewhere, Raizing's in the security chips' select)
        const uint32_t bank = m_config.cart == Cart::kTecmo ? 0x1FB00006 : TaitoFx1() || m_gnet ? 0x1FB40000 : 0x1FB00000;
        if (address == bank && m_config.cart != Cart::kRaizing) {
            m_bank = TaitoFx1() ? value & 3 : value;
            if (TaitoFx1() || m_gnet) {
                if (m_watchdogLine && !(value & 0x20)) {
                    m_at[kWatchdog] = cpu.clock + kWatchdogSeconds * cpuHz;
                }
                m_watchdogLine = value & 0x20;
            }
        }
        return;
    }
    const uint32_t a = address & 0xFFFFF;
    if (a >= 0xF0000 && a < 0xF0800) {
        uint8_t &cell = eeprom[a & 0x7FF];
        if (cpu.clock >= m_eepromBusy && cell != value) {
            cell = m_lastWrite = static_cast<uint8_t>(value);
            eepromChanged = true;
            m_eepromBusy = cpu.clock + cpuHz / 5000;
        }
        return;
    }
    if (a == 0x10300) {
        m_select = static_cast<uint8_t>(value);
        if (m_config.cart == Cart::kRaizing) {
            m_bank = value & 3;
        }
        m_security[0].Select(value >> 2 & 1);
        m_security[1].Select(value >> 3 & 1);
        mcu.analog = value >> 4 & 1;
        mcu.trackball = value >> 5 & 1;
        const bool high = (value & 0x8C) != 0x8C;
        if (mcu.Select(high)) {
            Schedule(kMcu, cpu.clock + cpuHz / 20000);
        } else if (high) {
            m_at[kMcu] = m_at[kMcuAck] = kNever;
            m_sioStatus &= ~kDsr;
        }
    } else if (a == 0x20000) {
        m_coin = static_cast<uint8_t>(value);
    }
}

uint32_t Board::ReadRegister(uint32_t address, int size) {
    if (m_config.cart == Cart::kNamco11 && address >= 0x1F802020 && address < 0x1F802040) { // (a serial port only makers had: nothing pulls its lines down)
        return 0xFFFFFFFFu >> (32 - size * 8);
    }
    if (address >= 0x1F801070 && address < 0x1F801100) { // (the CPU waited for the bus: what ended meanwhile has ended)
        for (int i = kDma0; i <= kDmaLast; i++) {
            if (m_at[i] <= cpu.clock) {
                Service(i);
            }
        }
    }
    const uint32_t a = address & 0x1FFF;
    if (a >= 0x1C00 && a < 0x2000) {
        uint32_t v = spu.Read(a & 0x3FE);
        if (size == 4) {
            v |= static_cast<uint32_t>(spu.Read((a & 0x3FE) + 2)) << 16;
        }
        return size == 1 && (a & 1) ? v >> 8 : v;
    }
    const uint32_t shift = (a & 3) * 8;
    if (a >= 0x1040 && a < 0x1050) {
        const uint32_t v = SerialRead(a & 0xE);
        return a & 1 ? v >> 8 : v;
    }
    if (a >= 0x1080 && a < 0x1100) {
        const int n = static_cast<int>(a >> 4 & 7), reg = static_cast<int>(a >> 2 & 3);
        if (n == 7) {
            return (reg == 0 ? m_dpcr : reg == 1 ? m_dicr : 0) >> shift;
        }
        return (reg == 0 ? m_dma[n].address : reg == 1 ? m_dma[n].block : m_dma[n].control) >> shift;
    }
    if (a >= 0x1100 && a < 0x1130) {
        const int n = static_cast<int>(a >> 4 & 3);
        switch (a & 0xC) {
        case 0: return TimerValue(n);
        case 4: {
            TimerValue(n);
            const uint32_t mode = m_timer[n].mode;
            m_timer[n].mode &= ~0x1800u;
            return mode;
        }
        default: return m_timer[n].target;
        }
    }
    switch (a & ~3u) {
    case 0x1060: return m_ramSize >> shift;
    case 0x1070: return m_irqStatus >> shift;
    case 0x1074: return m_irqMask >> shift;
    case 0x1810: return gpu.ReadData();
    case 0x1814: return gpu.Status(cpu.clock < m_gpuBusy) >> shift;
    case 0x1820: return m_mdec.Read();
    case 0x1824: return (m_mdec.Status() | static_cast<uint32_t>(cpu.clock < m_mdecFree) << 29) >> shift; // (busy)
    default: break;
    }
    if (a >= 0x1000 && a < 0x1024) {
        return m_memory[(a - 0x1000) / 4] >> shift;
    }
    if (logUnknown) {
        fprintf(stderr, "[zn] register read%d %08x at pc %08x\n", size * 8, address, cpu.pc);
    }
    return 0;
}

void Board::WriteRegister(uint32_t address, uint32_t value, int size) {
    const uint32_t a = address & 0x1FFF;
    if (a >= 0x1C00 && a < 0x2000) {
        spu.Write(a & 0x3FE, static_cast<uint16_t>(value));
        if (size == 4) {
            spu.Write((a & 0x3FE) + 2, static_cast<uint16_t>(value >> 16));
        }
        return;
    }
    if (a >= 0x1040 && a < 0x1050) {
        SerialWrite(a & 0xE, value, size);
        return;
    }
    const uint32_t shift = (a & 3) * 8, whole = value << shift;
    // (the interrupt and DMA registers take all the CPU's register, however much of it was to be written: a console does)
    const uint32_t mask = size == 4 || (a >= 0x1070 && a < 0x1100) ? 0xFFFFFFFF : ((1u << (size * 8)) - 1) << shift;
    if (a >= 0x1080 && a < 0x1100) {
        const int n = static_cast<int>(a >> 4 & 7), reg = static_cast<int>(a >> 2 & 3);
        if (n < 7) {
            uint32_t &r = reg == 0 ? m_dma[n].address : reg == 1 ? m_dma[n].block : m_dma[n].control;
            r = (r & ~mask) | (whole & mask);
            if (reg == 0) {
                r &= 0xFFFFFF;
            } else if (reg >= 2) {
                if (n == 6) {
                    r = (r & 0x51000000) | 2;
                }
                if (!(r & 1u << 24)) {
                    m_at[kDma0 + n] = kNever; // (stopped)
                }
                StartDma(n);
            }
        } else if (reg == 0) {
            m_dpcr = (m_dpcr & ~mask) | (whole & mask);
            for (int i = 0; i < 7; i++) {
                if (m_at[kDma0 + i] == kNever) {
                    StartDma(i);
                }
            }
        } else if (reg == 1) {
            // Bits 24-30 are cleared by writing a 1
            const uint32_t keep = m_dicr & ~mask, flags = m_dicr & 0x7F000000 & ~(whole & mask);
            m_dicr = (m_dicr & 0x80000000) | flags | ((keep | (whole & mask)) & 0xFF803F);
            UpdateDmaIrq();
        }
        return;
    }
    if (a >= 0x1100 && a < 0x1130) {
        const int n = static_cast<int>(a >> 4 & 3);
        Timer &t = m_timer[n];
        TimerValue(n);
        switch (a & 0xC) {
        case 0:
            t.base = static_cast<uint16_t>(value);
            break;
        case 4:
            t.mode = (value & 0x3FF) | 0x400 | (t.mode & 0x1800);
            t.base = 0;
            t.fired = false;
            t.waiting = n == 1 && (value & 7) == 7;
            break;
        default:
            t.target = static_cast<uint16_t>(value);
            break;
        }
        t.from = Tick(n);
        SetTimer(n);
        return;
    }
    switch (a & ~3u) {
    case 0x1060:
        m_ramSize = value;
        cpu.SetRefresh(256 + 64 * (value >> 4 & 3));
        switch (value >> 8 & 15) { // how much of the address space the RAM answers to
        case 0x8: cpu.ramWindow = 0x200000; break;
        case 0xC: cpu.ramWindow = 0x400000; break;
        case 0x3: case 0xB: cpu.ramWindow = 0x800000; break;
        case 0xF: cpu.ramWindow = 0x1000000; break;
        default: break;
        }
        return;
    case 0x1070:
        m_irqStatus &= whole | ~mask;
        UpdateIrq();
        return;
    case 0x1074:
        m_irqMask = (m_irqMask & ~mask) | (whole & mask);
        UpdateIrq();
        return;
    case 0x1810:
        gpu.Command(value);
        DrawCost();
        return;
    case 0x1820:
        m_mdec.Command(value);
        MovieOut();
        return;
    case 0x1824:
        m_mdec.Control(value);
        return;
    case 0x1814:
        gpu.Control(value);
        if (value >> 24 < 2) {
            cutShort += m_gpuBusy > cpu.clock || !m_listDone ? 1 : 0;
            m_gpuBusy = cpu.clock;
        }
        return;
    default:
        break;
    }
    if (a >= 0x1000 && a < 0x1024) {
        uint32_t &r = m_memory[(a - 0x1000) / 4];
        r = (r & ~mask) | (whole & mask);
        return;
    }
    if (logUnknown) {
        fprintf(stderr, "[zn] register write%d %08x = %x at pc %08x\n", size * 8, address, value, cpu.pc);
    }
}

} // namespace mare::zn
