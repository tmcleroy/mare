// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; its shape is sf3comp's runtime/soundtrack.h (from cps2recomp).
//
// A custom soundtrack: the game's music played from the player's own files (an arranged soundtrack, say) in place
// of the board's. This is the game's side of it; port/soundtrack.h plays the files.
//
// A NAOMI game asks the sound driver on the board's ARM for its music through sound memory; the game's sources say
// when it asks for a song (Asked, from a native call where the game sends the driver its commands) and which of the
// sound chip's voices play its music (Game::musicVoices). When the player has a file for the song, those voices are
// left out of what is heard (caique's AicaModel::silenced): they play on unheard, so the board's state is the same as
// without a soundtrack. What is playing (the song, how long since it started) is counted in the game's frames and kept
// with rollback's states and save states, so a state put back, run-ahead's frames taken back and rollback's frames
// all leave it where the game is.
#pragma once

#include <cstdint>
#include <vector>

namespace naomicomp {

// One of the game's pieces of music (the game's sources list them; shared with the front end's games, MARE)
struct Song {
    uint16_t number;   // as the game asks for it
    const char *name;  // the file's name: chapter_1
    const char *title; // what it is, for the list the player reads
    bool once = false; // the board plays it once (a fanfare): so is the file, unless the player says otherwise
};

// What a board's game last asked its sound driver for, kept with the board's state (the front end's boards, MARE): only
// what the game did, so the board is the same whatever the player's folder holds. Soundtrack::For makes the player's
// State of it
struct MusicAsk {
    int32_t song = -1;       // the song (-1: none, or its music stopped)
    uint32_t serial = 0;     // counts the asks: the same song asked for again starts again
    uint64_t startFrame = 0; // the board's frame it was asked for in
    uint32_t data = 0;       // what the song's data is, for a board whose songs are named by it (0: not known)
    uint32_t unused = 0;     // (no gap at its end: it is written into the state as it is, and two machines' must be alike)
};
static_assert(sizeof(MusicAsk) == 24);

class Soundtrack {
public:
    // The game's songs with their names (for the folder's files and songs.txt), which of a song's files plays now
    // (soundtrack.ini's file2, file3...: none, the first), and the program's frames a second, the game's time
    void SetSongs(std::vector<Song> songs, int (*variant)(uint16_t song), double framesPerSecond) {
        m_named = std::move(songs);
        m_variant = variant;
        m_framesPerSecond = framesPerSecond;
        std::vector<uint16_t> numbers;
        for (const Song &song : m_named) {
            numbers.push_back(song.number);
        }
        SetMusic(std::move(numbers));
    }
    const Song *Named(uint16_t number) const {
        for (const Song &song : m_named) {
            if (song.number == number) {
                return &song;
            }
        }
        return nullptr;
    }
    int Variant(uint16_t song) const {
        return m_variant ? m_variant(song) : 0;
    }
    bool HasVariants() const {
        return m_variant != nullptr;
    }
    double FramesPerSecond() const {
        return m_framesPerSecond;
    }
    // The numbers of the game's music (the game's sources set them; not kept with states)
    void SetMusic(std::vector<uint16_t> songs) {
        m_songs = std::move(songs);
    }
    const std::vector<uint16_t> &MusicSongs() const {
        return m_songs;
    }
    // The songs the player's files are for (the port sets it; empty: the board plays all its music)
    void Replace(std::vector<bool> songs) {
        m_replaced = std::move(songs);
    }
    bool Replaced(uint16_t song) const {
        return song < m_replaced.size() && m_replaced[song];
    }
    bool Any() const {
        return !m_replaced.empty();
    }

    static constexpr uint32_t kFull = 0x10000;
    struct State {
        int32_t song = -1;      // the song a file is playing for (-1: none; the board's music, if any, is heard)
        uint32_t serial = 0;    // counts the starts: the same song asked for again starts again
        uint32_t frames = 0;    // frames since it started (the program fills it from the board's frame: startFrame)
        uint64_t startFrame = 0; // the board's frame it started in
        uint32_t level = kFull; // its volume
        int32_t step = 0;
        uint32_t target = kFull;
        uint32_t allLevel = kFull;
        int32_t allStep = 0;
        int32_t board = -1; // the song the board's driver was last asked for (-1: none)
    };
    State state;

    // The game asked its driver for a song (-1: its music stopped), in the frame `frame`
    // (NAOMICOMP_SOUNDTRACK_LOG: each, to stderr)
    void Asked(int32_t song, uint64_t frame);
    // A file plays now in place of the board's music: the music's voices are left out of what is heard
    bool Playing() const {
        return state.song >= 0;
    }
    void Reset() {
        state = State{};
    }
    // The player's State for what the board says was asked for, at the board's frame `frame`: a file plays if the
    // player has one for the song
    State For(const MusicAsk &ask, uint64_t frame) const {
        State s;
        s.board = ask.song;
        s.serial = ask.serial;
        if (ask.song >= 0 && Replaced(static_cast<uint16_t>(ask.song))) {
            s.song = ask.song;
            s.startFrame = ask.startFrame;
            s.frames = static_cast<uint32_t>(frame - ask.startFrame);
        }
        return s;
    }

private:
    std::vector<uint16_t> m_songs;
    std::vector<Song> m_named;
    int (*m_variant)(uint16_t song) = nullptr;
    double m_framesPerSecond = 1e9 / 16683350.0; // (NAOMI's: port/main.cpp's kFrameNanoseconds)
    std::vector<bool> m_replaced;
};

// The one the program and the game's sources share
Soundtrack &TheSoundtrack();

} // namespace naomicomp
