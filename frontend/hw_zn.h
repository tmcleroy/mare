// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp.
// What the game program (frontend/main.cpp) does in the way of its board (runtime/board.h): the picture (the software model's, shown by
// the GPU), the training tools' memory of the game (runtime/moments.h: the whole board), and the EEPROM, or the
// memory with a battery, which has the game's settings and scores, as its save.
#pragma once

#include "../runtime/board.h"
#include "../runtime/board_settings.h"
#include "../runtime/game.h"
#include "../runtime/moments.h"
#include "../runtime/romset.h"
#include "../runtime/state.h"
#include "gpu_picture.h"
#include "hud.h"
#include "png_write.h"
#include "scene.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace port {

using namespace mare;

struct Hw {
    static constexpr int kWidth = Board::kWidth, kHeight = Board::kHeight;
    // How many frames after its code ran a frame's picture is shown (the game draws a picture out of sight and
    // shows it at the blank after): hit boxes are drawn that late
    static constexpr uint64_t kPictureLag = 0;
    // (One frame less: the finished picture shown without waiting for the blank it is put on show in, Cabinet::PictureAhead)
    static constexpr bool kHasOneFrameLess = Board::kHasOneFrameLess;
    void SetOneFrameLess(int frames) { m_oneFrameLess = frames; } // (2: Draw at once)
    // (Newest controls, and how Cabinet::PictureAhead has this game's pictures: only this board's cabinet has them)
    void SetControlsWait(int frames) {
        [&](auto &cabinet) {
            if constexpr (requires { cabinet.controlsWait; }) {
                cabinet.controlsWait = frames;
            }
            if constexpr (requires { cabinet.drawLines; }) {
                cabinet.drawLines = ThisGame().drawLines;
                cabinet.onePicture = ThisGame().onePicture;
            }
        }(*board);
    }
    void SetSharp(int scale) {
#ifdef MARE_BOARD_ZN
        board->SetSharp(useGpu ? scale : 1, useGpu && scale > 1 && gpu.CanDrawSharp());
#elif defined(MARE_BOARD_MODEL2)
        board->SetSharp(useGpu ? scale : 1, useGpu && scale > 1 && gpu.CanDrawModel2());
#else
        board->SetSharp(useGpu ? scale : 1);
#endif
    }
    void SetFreePlay(bool on) { board->freePlay = on; }
    void SetSlowdownOff(bool on) { board->slowdownOff = on; }
    int OneFrameLess() const { return m_oneFrameLess; }
    // (its frame is run as one of run-ahead's, which can be kept as the game's next: the board's own picture is taken, of that frame)
    void SetLessByAhead(bool on) { m_lessByAhead = on; }
    uint64_t earlyNs = 0; // (the time those took, the picture's own in it: frontend/auto_early.h)
    // How many frames sooner than the board's the picture last taken is (what is drawn over it is then as much newer)
    int ShownEarly() const { return m_shownEarly; }
    void TakePicture(uint32_t *out, bool shown = true) {
        const auto from = std::chrono::steady_clock::now();
        const int less = m_lessByAhead ? 0 : m_oneFrameLess;
        m_shownEarly = less ? board->PictureAhead(out, less > 1) : 0;
        if (less && shown) {
            earlyNs += static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - from).count());
        }
        if (!less) {
            board->Picture(out);
        }
        // (debugging aid, MARE_SHOWN_LOG=FILE: a line for each picture taken to be shown: the frame and a hash of it)
        static FILE *const log = getenv("MARE_SHOWN_LOG") ? fopen(getenv("MARE_SHOWN_LOG"), "w") : nullptr;
        if (log && shown) {
            uint64_t h = 0xCBF29CE484222325;
            for (int i = 0; i < kWidth * kHeight; i++) {
                h = (h ^ out[i]) * 0x100000001B3;
            }
            // (One frame less's own frame ahead: a picture shown for the frame before it)
            fprintf(log, "%llu %016llx\n", static_cast<unsigned long long>(board->frame - m_lessByAhead), static_cast<unsigned long long>(h));
        }
    }
    static constexpr std::chrono::nanoseconds kFrameTime{static_cast<int64_t>(1e9 / Board::kFrameRate + 0.5)};
    std::chrono::nanoseconds FrameTime() const {
        return std::chrono::nanoseconds(static_cast<int64_t>(1e9 / board->FrameRate() + 0.5));
    }
    static constexpr int kNetMostAhead = 8;
    static constexpr const char *kStateHeader = Board::kStateHeader;

    std::unique_ptr<Board> &board; // (the program's: made anew at a reset)
    GpuPicture gpu{Board::kWidth, Board::kHeight};
    bool useGpu = false, checkVideo = false;
    uint64_t renderedFrame = ~0ull;

    explicit Hw(std::unique_ptr<Board> &board)
        : board(board) {
        Board::playersClock = true;
#ifdef MARE_BOARD_ZN
        // (the ZN games that draw on the picture they show: the other boards' games all turn the page)
        countWrites = GameConfigValue("picture_writes") == "every";
        const std::string counter = GameConfigValue("picture_counter");
        if (!counter.empty()) {
            pictureCounter = static_cast<int64_t>(strtoull(counter.c_str(), nullptr, 0) & ~3ull);
        }
#endif
    }
    // game.cfg's picture_counter: where in the RAM the game counts the pictures it makes, for one that draws on the picture
    // it shows (DOA++ always, Bloody Roar 2 in a fight): a frame it moved in, or the place shown changed in, has a new
    // one. -1: none
    int64_t pictureCounter = -1;
    bool countWrites = false; // (game.cfg's picture_writes = every: each write of the place shown a picture)
    uint32_t counterBefore = 0;
    uint32_t Counter() const {
#ifndef MARE_BOARD_ZN
        return 0;
#else
        const std::vector<uint8_t> &ram = board->Ram();
        if (pictureCounter < 0 || static_cast<size_t>(pictureCounter) + 4 > ram.size()) {
            return 0;
        }
        uint32_t v;
        memcpy(&v, ram.data() + pictureCounter, 4);
        return v;
#endif
    }

    static void StartCpu(Board &b) {
        if (ThisGame().start) {
            ThisGame().start(b);
        }
    }
    // Where the game keeps its settings (runtime/board_settings.h) and its scores: the EEPROM, kept in the saves folder
    SettingsStore Store() {
        SettingsStore store;
        store.bytes = board->Eeprom().data();
        store.byteCount = board->Eeprom().size();
        return store;
    }
    uint8_t *Saved(size_t &size) {
        size = board->Eeprom().size();
        return board->Eeprom().data();
    }
    bool &SavedChanged() {
        return board->EepromChanged();
    }
    void CarryOver(Board &fresh) {
        fresh.Eeprom() = board->Eeprom();
        fresh.EepromChanged() = board->EepromChanged();
        fresh.PutCard(board->Card());
    }
    static constexpr const char *kFlashFile = "card.bin"; // (what a G-Net's game has written to its card)
    std::vector<uint8_t> Flash() const {
        return board->Card();
    }
    bool PutFlash(const std::vector<uint8_t> &kept) {
        return board->PutCard(kept);
    }
    // (no score table put back from outside: the EEPROM has the scores)
    uint8_t *ScoreRam(uint32_t &) {
        return nullptr;
    }
    uint32_t SampleRate() const {
        return Board::kSoundHz;
    }
    std::vector<int16_t> &Sound() {
        return board->soundOut;
    }

    bool Init(SDL_Window *window, bool softwareOnly, bool check) {
        checkVideo = check;
        useGpu = !softwareOnly && gpu.Init(window);
        return useGpu;
    }
    void Attach() {
        renderedFrame = ~0ull;
        if (useGpu) {
            Render(true);
        }
    }
    void SelfTest() {}
    bool SetWindow(SDL_Window *window) {
        return !useGpu || gpu.SetWindow(window);
    }
    void OutputSize(int &width, int &height) const {
        gpu.OutputSize(width, height);
    }
    void PresentPicture(const uint32_t *pixels, int width, int height, const SDL_FRect &to) {
        gpu.PresentPicture(pixels, width, height, to);
    }
    bool VramArt(const std::string &, int, std::vector<uint32_t> &, int &, int &) {
        return false;
    }
    bool LayerArt(const std::string &, std::vector<uint32_t> &) {
        return false;
    }
    void ReadScreen(uint32_t *out) {
        TakePicture(out);
    }
    static constexpr int kShadeReads = 3;
    void StartShadeRead(int which) {
        static_assert(kShadeReads == GpuPicture::kShadeReads);
        gpu.StartScreenRead(gpu.kShadeRead + which);
    }
    bool EndShadeRead(int which, uint32_t *out) {
        return gpu.EndScreenRead(gpu.kShadeRead + which, out);
    }
    // The board's picture to the GPU (once a frame; not for frames run unseen)
    void Render(bool always = false) {
        if (!useGpu || (!always && (board->noPicture || board->frame == renderedFrame))) {
            return;
        }
        renderedFrame = board->frame;
        m_pixels.resize(static_cast<size_t>(kWidth) * kHeight);
        if (m_looking) { // (only compared, or the picture there was put back: the larger one there is stays)
            TakePicture(m_pixels.data());
            gpu.Render(m_pixels.data());
            return;
        }
        board->sharpWanted = true;
        TakePicture(m_pixels.data());
        board->sharpWanted = false;
        gpu.Render(m_pixels.data());
#ifdef MARE_BOARD_ZN
        if (board->sharpList) {
            if (!gpu.DrawSharp(*board->sharpList)) {
                board->SetSharp(board->sharpList->scale, false);
            }
            return;
        }
#elif defined(MARE_BOARD_MODEL2)
        if (const auto *list = board->CardList()) {
            if (!gpu.DrawModel2(*list)) {
                board->SetSharp(list->scale, false);
            }
            return;
        }
#endif
        gpu.RenderSharp(board->sharpPicture.empty() ? nullptr : board->sharpPicture.data(), board->sharpWidth, board->sharpHeight);
    }
    // (the scene export takes the picture apart: not yet for this board)
    bool TakeScene(Scene &, int) {
        return false;
    }

    // ---- The training tools: the practice point and rewind, each moment the whole board ----
    void MakeTools() {}
    void PointSet() {
        Keep(m_point);
        m_pointSet = true;
    }
    void PointBack() {
        Put(m_point);
        moments.Clear();
    }
    // A state the game itself kept (Game::jump)
    void JumpTo(const std::vector<uint8_t> &state) {
        m_now = state;
        Put(m_now);
        moments.Clear();
    }
    void ToolsLost() {
        moments.Clear();
    }
    void TimelineKeep() {
        Keep(m_now);
        moments.Keep(m_now);
    }
    // (the same from a moment kept already: NetKeep's)
    void TimelineKeepFrom(int which) {
        moments.Keep(board->KeptMoment(which));
    }
    bool TimelineStepBack() {
        const std::vector<uint8_t> *then = moments.StepBack();
        if (then) {
            m_now = *then;
            Put(m_now);
        }
        return then != nullptr;
    }
    struct PointView {
        Hw &hw;
        bool IsSet() const { return hw.m_pointSet; }
        void Clear() { hw.m_pointSet = false; }
    } point{*this};
    struct TimelineView {
        Hw &hw;
        bool Begun() const { return hw.moments.Begun(); }
        void Clear() { hw.moments.Clear(); }
        void Note() { hw.moments.Note(); } // (a frame of the game's was run)
        uint32_t Frames() const { return hw.moments.Frames(); }
        size_t Moments() const { return hw.moments.Count(); }
        size_t Bytes() const { return hw.moments.Bytes(); }
    } timeline{*this};
    Moments moments;

    void BeforeSave() {}
    void AfterLoad() {
        Render(true);
    }

    // ---- A frame ----
    void BeforeFrame() {
#ifdef MARE_BOARD_ZN
        board->CountWrites(countWrites); // (the board is made anew at a reset)
#endif
        picturesBefore = board->Pictures();
        counterBefore = Counter();
    }
    // True: the game put no new picture on show this frame (it was late). `picture`: false for a frame nobody sees, whose
    // picture is not made (Render makes it after all)
    bool AfterFrame(bool rewindOn, bool picture = true) {
        if (rewindOn) {
            moments.Note();
        }
        if (picture) {
            Render();
        }
        return board->Pictures() == picturesBefore && (pictureCounter < 0 || Counter() == counterBefore);
    }
    void CheckFrame(uint64_t) {}
    void SetOverlay(const Hud &hud) {
        if (useGpu) {
            gpu.SetOverlay(hud.Any() ? hud.pixels.data() : nullptr, hud.width, hud.height);
        }
    }
    static constexpr int kAheadSlot = 2, kEarlySlot = 3;
    void BeginAhead() {
        board->KeepNow(kAheadSlot);
        if (useGpu) {
            gpu.AheadWork(true);
        }
    }
    void AheadFrame(bool shown = true) {
        board->noPicture = !shown;
        board->RunFrame();
        Render();
        board->noPicture = false;
    }
    void EndAhead() {
        if (useGpu) {
            gpu.AheadWork(false);
        }
        board->PutBack(kAheadSlot);
    }
    void EarlyKeep() {
        board->KeepNow(kEarlySlot);
    }
    void EarlyBack() {
        board->PutBack(kEarlySlot);
        renderedFrame = ~0ull;
    }
    void EarlyDrop() {}
    // The input lag readout's looks (frontend/main.cpp)
    void LookKeep() {
        board->Save(m_looks[0]);
        m_lookCopy = true;
    }
    void LookIn(int which) {
        if (m_lookCopy) {
            m_looks[1] = m_looks[0];
            m_lookCopy = false;
        }
        Looking(true);
        Trade(m_looks[which]);
    }
    void LookFrame(int read) {
        board->RunFrame();
        Render(true);
        LookRead(read);
    }
    bool LookReady(int read) {
        return !useGpu || gpu.ReadDone(read);
    }
    bool LookScreen(int read, uint32_t *out) {
        if (useGpu) {
            return gpu.EndScreenRead(read, out);
        }
        std::memcpy(out, m_lookScreens[read].data(), m_lookScreens[read].size() * 4);
        return true;
    }
    std::vector<uint32_t> m_lookScreens[2];
    void LookRead(int read) {
        if (useGpu) {
            gpu.StartScreenRead(read);
        } else {
            m_lookScreens[read].resize(static_cast<size_t>(kWidth) * kHeight);
            TakePicture(m_lookScreens[read].data(), false); // (a trial's, only to be compared)
        }
    }
    void LookOut(int which) {
        Trade(m_looks[which]);
        Render(true);
        Looking(false);
    }
    void Looking(bool on) {
        m_looking = on;
#ifdef MARE_BOARD_ZN
        board->Look(on);
#endif
    }
    bool m_looking = false;
    void LookDrop() {
        m_looks[0] = {};
        m_looks[1] = {};
    }
    std::vector<uint8_t> m_looks[2];
    bool m_lookCopy = false;
    // Online play's rollback (frontend/netplay.h)
    void NetKeep(int which) {
        board->KeepNow(which);
    }
    void NetDrop(int) {}
    void NetBack(int which) {
        board->PutBack(which);
    }
    void NetFrame() {
        board->noPicture = true;
        board->RunFrame();
        board->noPicture = false;
    }
    void WindowShot(const std::string &path, int degrees, int w, int h) {
        std::vector<uint32_t> out;
        gpu.ScreenToPixels(degrees / 90, w, h, out);
        WritePng(path.c_str(), out.data(), static_cast<uint32_t>(w), static_cast<uint32_t>(h));
    }
    void PresentScreen(int degrees, const SDL_FRect &to) {
        gpu.PresentScreen(degrees / 90, to);
    }
    int Report() {
        if (getenv("MARE_REPORT_STATE")) {
            fprintf(stderr, "state: frame %llu hash %016llx vram %016llx\n", static_cast<unsigned long long>(board->frame),
                    static_cast<unsigned long long>(board->StateHash()), 0ull);
        }
        return 0;
    }

private:
    int m_oneFrameLess = 0, m_shownEarly = 0;
    bool m_lessByAhead = false;
    uint32_t picturesBefore = 0;
    bool m_pointSet = false;
    std::vector<uint8_t> m_point, m_now;
    std::vector<uint32_t> m_pixels;
    // The board and a kept one change places
    void Trade(std::vector<uint8_t> &with) {
        board->Save(m_traded);
        if (!with.empty()) {
            board->Load(with);
        }
        with.swap(m_traded);
    }
    std::vector<uint8_t> m_traded;
    void Keep(std::vector<uint8_t> &into) {
        board->Save(into);
    }
    void Put(std::vector<uint8_t> &from) {
        board->Load(from);
        Render(true);
        board->soundOut.clear();
    }
};

} // namespace port
