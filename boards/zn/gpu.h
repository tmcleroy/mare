// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The PlayStation's GPU as the ZN boards have it (CXD8561Q, CXD8654Q): the later chip, with 2 MB of video memory, 1024 x 1024
// 16-bit pixels, in place of the console's 1024 x 512. This is the software model, and the reference for any other
// renderer. After psx-spx; the addresses with 1024 rows after MAME's psx.cpp (BSD-3-Clause, smf).
#pragma once

#include <array>
#include <atomic>
#include <cstdlib>
#include <cstdint>
#include <memory>
#include <utility>
#include <cstdio>
#include <string>
#include <vector>

namespace mare::zn {

struct SharpHand;

// The words sent to a chip in a frame, for another thread to follow while they are being written: they stay where they are, and Count
// says how many are there
class WordTape {
public:
    void Clear() { m_count.store(0, std::memory_order_relaxed); }
    void Push(uint64_t word) {
        const size_t at = m_count.load(std::memory_order_relaxed);
        if (at >> kShift >= kBlocks) {
            return; // (4 million words: no frame has them)
        }
        auto &block = m_blocks[at >> kShift];
        if (!block) {
            block = std::make_unique<uint64_t[]>(size_t{1} << kShift);
        }
        block[at & ((1u << kShift) - 1)] = word;
        m_count.store(at + 1, std::memory_order_release);
    }
    size_t Count() const { return m_count.load(std::memory_order_acquire); }
    uint64_t operator[](size_t at) const { return m_blocks[at >> kShift][at & ((1u << kShift) - 1)]; }

private:
    static constexpr size_t kShift = 12, kBlocks = 1024;
    std::array<std::unique_ptr<uint64_t[]>, kBlocks> m_blocks;
    std::atomic<size_t> m_count{0};
};

class Gpu {
public:
    Gpu();
    void Reset();

    void Command(uint32_t word); // GP0
    void Control(uint32_t word); // GP1
    uint32_t ReadData();
    // The status register; `busy` while it is still drawing
    uint32_t Status(bool busy) const;

    // The picture's lines, as the beam goes. The two fields of an interlaced picture are as RobertPeip's
    // console has them (his TimingGPUSTAT_Vsync480i), the first after a change to it among them: Bloody Roar 2 hangs on the wrong one
    bool Interlaced() const {
        return m_status & 1u << 22;
    }
    int Lines() const { // (a field's: 262 and a half)
        return m_lines;
    }
    void Line(int beam) {
        m_beam = beam;
        if (beam == 0) {
            m_lines = m_status & 1u << 22 && m_field ? 262 : 263;
        } else if (beam == m_lines - 1) {
            m_field = m_status & 1u << 22 && !m_field;
        }
    }
    void VBlank() {
        m_shown = Tall() && !m_field;
    }
    // The status register's top bit: whether what is being shown is an odd line of the video memory; 0 in the vertical blank
    bool OddLine() const {
        if (m_beam < static_cast<int>(m_vertical & 0x3FF) || m_beam >= DisplayEnd()) {
            return false;
        }
        return (Tall() ? m_shown : (m_beam & 1) != 0) != ((m_display >> 10 & 1) != 0);
    }

    // The clocks (33.8688 MHz) that what was drawn since the last call takes. From a console's times: gpu.cpp.
    // The chip has nothing left to draw: the next shape has no other drawn while it is worked out
    void Waited() {
        m_drawing = 0;
    }
    int64_t TakeCost() {
        const int64_t c = m_cost >> 8;
        m_cost &= 255;
        return c;
    }
    bool TakeInterrupt() {
        const bool was = m_interrupt;
        m_interrupt = false;
        return was;
    }
    int DmaDirection() const {
        return m_status >> 29 & 3;
    }
    // The status register's top bit: whether what is being shown is an odd line of the video memory, 0 in the vertical blank (Bloody
    // Roar 2 waits for that change). In 480 lines the field says, which is one for a whole picture
    bool OddLine(int beam) const {
        if (beam < static_cast<int>(m_vertical & 0x3FF) || beam >= DisplayEnd()) {
            return false;
        }
        const bool fields = (m_status & (1u << 22 | 1u << 19)) == (1u << 22 | 1u << 19);
        return (fields ? (m_status >> 13 & 1) != 0 : (beam & 1) != 0) != ((m_display >> 10 & 1) != 0);
    }
    // The last line shown + 1, where the vertical blank begins
    int DisplayStart() const {
        return static_cast<int>(m_vertical & 0x3FF);
    }
    int DisplayEnd() const {
        return static_cast<int>(m_vertical >> 10 & 0x3FF);
    }
    int DotDivider() const; // GPU clocks a dot

    // Where in the video memory the picture shown is; and another put on the screen, as the program would
    uint32_t Display() const {
        return m_display;
    }
    void SetDisplay(uint32_t at) {
        m_display = at;
    }
    // Whether what is drawn now goes on the picture shown (a game with one picture, not two in turn)
    bool DrawsOnScreen() const;
    // The picture on the screen, 0xAABBGGRR
    void Show(std::vector<uint32_t> &pixels, int &width, int &height) const;

    // The older chip (CXD8538Q, on System 11's COH-100): its registers are laid out another way, and it can weave textures
    bool Old() const {
        return m_old;
    }
    void SetOld(bool old) {
        m_old = old;
    }
    // How many rows of video memory the board has: 1024, or 512 (1 MB)
    // A ZN-2's: what its drawing costs differs (gpu.cpp)
    void SetZn2(bool zn2) {
        m_zn2 = zn2;
    }
    int Rows() const { return m_rowMask + 1; }
    void SetRows(int rows) {
        m_rowMask = rows - 1;
    }

    // (checks: every word sent, 1 << 32 set on those to the control port; tools/reference/zn-gpu)
    std::vector<uint64_t> *record = nullptr;
    WordTape *tape = nullptr; // (the same, for the larger picture's thread: sharp.h)
    // Words that put a chip that was just reset where this one's registers are
    std::vector<uint64_t> Registers() const;

    // What of the video memory is on the screen, and where there
    struct Shown {
        int width, height, left, top, columns, lines;
        uint32_t fromX, fromY;
        bool on, deep;
    };
    Shown Where() const;

    // The Internal resolution setting's (sharp.h): set in its copies of the chip only, which then draw larger as well
    SharpHand *sharp = nullptr;
    void SharpBegin(const Gpu &start);
    void SharpDrew(int32_t left, int32_t top, int32_t right, int32_t bottom);
    void SharpReads(int32_t x, int32_t y, int32_t w, int32_t h);
    void SharpFill(int32_t y, uint32_t x0, uint32_t w, uint16_t value);
    bool SharpOther(int32_t y) const; // (a row another thread draws)
    void SharpShow(const Gpu &now, std::vector<uint32_t> &pixels) const;

    // Which run of the chip this is: another number after each state kept or put back, so that one who follows it knows where it left
    // off (not the board's)
    uint64_t run = NewRun();
    static uint64_t NewRun() {
        static std::atomic<uint64_t> last{0};
        return ++last;
    }
    std::vector<uint16_t> vram;
    uint32_t pictures = 0; // times the place shown changed (not the board's: a count for the front end)
    // Times the game put a finished picture on show, for the Speed readout (not the board's either): each change of the
    // place shown, or with countWrites each write of it, changed or not (game.cfg's picture_writes: Ehrgeiz and Rival
    // Schools keep one picture at 0,0 and write the place once a picture; Bloody Roar 2 writes it every frame, so not there)
    uint32_t shown = 0;
    bool countWrites = false;

    template <typename Ar>
    void Serialize(Ar &ar) {
        if (!ar.Saving()) {
            run = NewRun();
        }
        ar.Large(vram);
        ar.Pod(m_status);
        ar.Pod(m_fifo);
        ar.Pod(m_count);
        ar.Pod(m_need);
        ar.Pod(m_upX);
        ar.Pod(m_upY);
        ar.Pod(m_upW);
        ar.Pod(m_upH);
        ar.Pod(m_upAt);
        ar.Pod(m_uploading);
        ar.Pod(m_downloading);
        ar.Pod(m_poly);
        ar.Pod(m_lineAt);
        ar.Pod(m_lineColour);
        ar.Pod(m_lineNext);
        ar.Pod(m_haveColour);
        ar.Pod(m_left);
        ar.Pod(m_top);
        ar.Pod(m_right);
        ar.Pod(m_bottom);
        ar.Pod(m_offX);
        ar.Pod(m_offY);
        ar.Pod(m_window);
        ar.Pod(m_uAnd);
        ar.Pod(m_uOr);
        ar.Pod(m_vAnd);
        ar.Pod(m_vOr);
        ar.Pod(m_flipX);
        ar.Pod(m_flipY);
        ar.Pod(m_setMask);
        ar.Pod(m_checkMask);
        ar.Pod(m_display);
        ar.Pod(m_horizontal);
        ar.Pod(m_vertical);
        ar.Pod(m_latch);
        ar.Pod(m_cost);
        ar.Pod(m_beam);
        ar.Pod(m_lines);
        ar.Pod(m_field);
        ar.Pod(m_shown);
        ar.Pod(m_cache);
        ar.Pod(m_misses);
        ar.Pod(m_interrupt);
        if (m_old) {
            ar.Pod(m_page);
            ar.Pod(m_woven);
            ar.Pod(m_drawing);
            ar.Pod(m_clutHeld);
        }
    }

private:
    friend struct SharpList;
    int m_rowMask = 1023;
    struct Vertex {
        int32_t x = 0, y = 0, r = 0, g = 0, b = 0, u = 0, v = 0;
    };
    struct Mode {
        bool textured = false, raw = false, blend = false, dither = false, shaded = false, woven = false, rectangle = false;
        int abr = 0, depth = 0;
        uint32_t tx = 0, ty = 0, cx = 0, cy = 0;
    };

    void SharpReadsTexture(const Mode &m, int32_t u0, int32_t v0, int32_t u1, int32_t v1);
    static int Length(uint32_t command);
    void Execute();
    void Polygon();
    void Line(uint32_t from, uint32_t fromColour, uint32_t to, uint32_t toColour, uint32_t command);
    void Rectangle();
    void SpanCost(int64_t pixels, const Mode &m);
    // The older chip's: a shape worked out, while the one before is drawn; its colours read; its lines drawn
    void OldSetup(int64_t clocks);
    void OldDraws(int64_t cost);
    void OldClut(const Mode &m);
    template <int kHow>
    void Span(int32_t y, int32_t left, int32_t right, const Mode &m, const uint32_t (&start)[5], const uint32_t (&across)[5]);
    using SpanWay = void (Gpu::*)(int32_t, int32_t, int32_t, const Mode &, const uint32_t (&)[5], const uint32_t (&)[5]);
    template <int... kHow>
    static constexpr std::array<SpanWay, sizeof...(kHow)> SpanWays(std::integer_sequence<int, kHow...>);
    SpanWay Way(const Mode &m) const;
    // 480 lines, in two fields
    bool Tall() const {
        return (m_status & (1u << 22 | 1u << 19)) == (1u << 22 | 1u << 19);
    }
    // Drawn as it is shown, interlaced: only the lines of the field not on screen
    bool HalfLines() const {
        return (m_status & (1u << 22 | 1u << 19 | 1u << 10)) == (1u << 22 | 1u << 19);
    }
    void SharpBlock(int32_t x, int32_t y, uint16_t value);
    template <bool kTextured, bool kBlend, bool kShaded>
    void SharpSpan(uint32_t *line, int32_t left, int32_t right, const Mode &m, const int32_t (&start)[5], const int32_t (&across)[5], const int32_t (&least)[5], const int32_t (&most)[5]);
    using SharpWay = void (Gpu::*)(uint32_t *, int32_t, int32_t, const Mode &, const int32_t (&)[5], const int32_t (&)[5], const int32_t (&)[5], const int32_t (&)[5]);
    SharpWay SharpWayOf(const Mode &m) const;
    void SharpRectangle(int left, int top, int right, int bottom, const Mode &m, uint32_t c, uint32_t u, uint32_t v);
    void SharpRectangleRow(int32_t y, int32_t left, int32_t right, const Mode &m, const uint32_t (&first)[5], bool flipped);
    void SharpPixel(int32_t x, int32_t y, const Mode &m, int32_t r, int32_t g, int32_t b);
    void SharpTriangle(const Vertex &v0, const Vertex &v1, const Vertex &v2, const Mode &m, const int32_t (&least)[2], const int32_t (&most)[2]);
    void SharpCopy(uint32_t sx, uint32_t sy, uint32_t tx, uint32_t ty, uint32_t w, uint32_t h);
    static uint32_t Deep(const uint16_t *row, uint32_t fromX, uint32_t x) { // (a pixel of 24 bits)
        const uint32_t at = x * 3;
        const auto byte = [&](uint32_t n) { return static_cast<uint32_t>(row[(fromX + n / 2) & 1023] >> (n & 1) * 8 & 255); };
        return byte(at) | byte(at + 1) << 8 | byte(at + 2) << 16;
    }
    void Fill();
    void Copy();
    void SetPage(uint32_t page);
    void OldPage(uint32_t page);
    static void Weave(int depth, uint32_t &u, uint32_t &v);
    int RowShift() const { // (where a row is in a word with a column and a row)
        return m_old ? 12 : 10;
    }
    uint32_t Row(uint32_t word) const { // (such a word, as the newer chip has it)
        return (word & 1023) | (word >> RowShift() & 1023) << 10;
    }
    void PageMode(Mode &m) const;
    static void Clut(Mode &m, uint32_t clut) {
        m.cx = (clut & 0x3F) << 4;
        m.cy = clut >> 6 & 0x3FF;
    }
    // A four-cornered shape's texture, across and down, for its larger pixels: by its corners, and what the board's own pixels take of
    // it, both triangles together. A last column or row none of them takes is only where the texture ends, and the larger ones take
    // none of it either: text drawn larger had pieces of the next letters under it (Bloody Roar 2's title)
    struct TextureEnds {
        int32_t first[2] = {INT32_MAX, INT32_MAX}, last[2] = {INT32_MIN, INT32_MIN}, low[2] = {INT32_MAX, INT32_MAX}, high[2] = {INT32_MIN, INT32_MIN};
        bool looking = false; // (nothing drawn: `low` and `high` found)
    };
    void Triangle(const Vertex &a, const Vertex &b, const Vertex &c, const Mode &m, TextureEnds *ends = nullptr);
    uint16_t Texel(const Mode &m, uint32_t u, uint32_t v) const;
    void Plot(int32_t x, int32_t y, const Mode &m, int32_t r, int32_t g, int32_t b, uint32_t u, uint32_t v);
    Vertex Point(uint32_t xy) const;

    uint32_t m_status = 0;
    uint32_t m_fifo[16] = {};
    int m_count = 0, m_need = 0;
    // An upload or download in progress
    int m_upX = 0, m_upY = 0, m_upW = 0, m_upH = 0, m_upAt = 0;
    bool m_uploading = false, m_downloading = false;
    // A line that goes on until its end mark
    bool m_poly = false;
    uint32_t m_lineAt = 0, m_lineColour = 0, m_lineNext = 0;
    bool m_haveColour = false;

    int32_t m_left = 0, m_top = 0, m_right = 1023, m_bottom = 1023, m_offX = 0, m_offY = 0;
    uint32_t m_window = 0;
    uint32_t m_uAnd = 255, m_uOr = 0, m_vAnd = 255, m_vOr = 0;
    bool m_flipX = false, m_flipY = false, m_setMask = false, m_checkMask = false;
    int m_beam = 0;       // the line the picture is at
    int m_lines = 263;
    bool m_field = false; // it changes at the picture's last line,
    bool m_shown = false; // and the one shown, at the vertical blank
    uint32_t m_display = 0, m_horizontal = 0, m_vertical = 0, m_latch = 0;
    int64_t m_cost = 0;
    std::array<uint32_t, 256> m_cache = {}; // what the texture cache holds: only for how long drawing takes
    int64_t m_misses = 0, m_clear = 0; // (within a line drawn)
    bool m_zn2 = false; // (the board's, not kept in a state)
    bool m_interrupt = false;
    bool m_old = false;                  // (the board's as well)
    uint32_t m_page = 0;                 // the older chip's, as it was sent (bits 0-12),
    bool m_woven = false;                // and the one after
    int64_t m_drawing = 0;               // what the older chip's last shape took to draw, in which the next is worked out,
    uint32_t m_clutHeld = ~0u;           // and the colours it holds: only for how long drawing takes
};

} // namespace mare::zn
