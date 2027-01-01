// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// Online, a match again (the match menu's Rematch and Pick characters again): each player asks, and once both have, the
// board is put back, on the same frame on both sides, to where that match's fighting began or to where both chose their
// characters. The score of the set stays.
//
// And training together: the host turns the training pages' options on and off for both, while the match goes on. There
// either player's Rematch starts the round over at once, for both.
//
// What a player asks goes to the other side as one frame of their controls that no player's can be: all four directions held,
// and a number where the buttons are (0: a byte of the host's training, the number of an option, then its value). So it is run again in a rollback as any frame is. The boards to go back to are kept as
// the match comes to them, on both sides in the same frame; a frame run again keeps them again.
//
// Where a game describes its training session (Game::session): that says where its choices are and when a round is fought.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <utility>
#include <vector>

namespace naomicomp {

class Naomi;

class Again {
public:
    enum Ask : uint8_t { kNothing, kRematch, kPick, kTakenBack };
    static constexpr uint16_t kAllWays = 0x3C00; // (JVS bits: up, down, left, right)
    static constexpr uint64_t kAsksFor = 1800;   // (frames one stays asked with no answer: 30 s)

    static constexpr bool IsAsk(uint16_t controls) {
        return (controls & kAllWays) == kAllWays;
    }
    static constexpr uint16_t Controls(Ask ask) {
        return static_cast<uint16_t>(kAllWays | (ask << 4));
    }
    // One of the two frames of the host's training option (`Option`'s number and value; kTraining: the training itself)
    static constexpr uint8_t kTraining = 0xFF;
    static constexpr uint16_t ByteOf(uint8_t v) {
        return static_cast<uint16_t>(kAllWays | (v & 0xC0) << 8 | (v & 0x3C) << 4 | (v & 0x03) << 2);
    }
    static constexpr uint8_t ByteIn(uint16_t controls) {
        return static_cast<uint8_t>((controls >> 8 & 0xC0) | (controls >> 4 & 0x3C) | (controls >> 2 & 0x03));
    }
    // Whether a feature is an option of the training together: the readouts, the boxes and what keeps the fight going, not the
    // dummy (player 2 is the other player) nor what only a session of one's own has
    static bool Option(size_t feature);
    // The options there are, by number (a byte): their places in AllFeatures()
    static const std::vector<size_t> &Options();
    // A player's controls as they can go to the match: never all four directions, which only asks
    static constexpr uint16_t Plain(uint16_t controls) {
        return IsAsk(controls) ? static_cast<uint16_t>(controls & ~kAllWays) : controls;
    }

    // What to say on the screen: once for each thing asked, and for a match begun again (player -1)
    std::function<void(int player, Ask ask)> said;

    // (the player whose machine is the host's: only theirs change the training)
    int host = 0;
    // Whether the training is on, and its options as they are now (by Options' numbers; those a session always has on, on)
    bool Training() const {
        return m_now.training;
    }
    int Value(size_t option) const;

    // Whether this game can (it says where its choices and its rounds are)
    static bool Has();
    // What a player has asked for and not been answered (as of the frame run last)
    Ask Asked(int player) const {
        return static_cast<Ask>(m_now.asked[player]);
    }
    // Whether there is a place to go back to yet
    bool Ready(Ask ask) const {
        return (ask == kRematch ? m_now.roundAt : m_now.pickAt) != kNever;
    }
    // Before a frame of the match, first or run again: what is asked in it taken out of both players' controls, the board put
    // back where both now ask the same, and the training's options put in `features`
    void Before(Naomi &naomi, uint16_t players[2], std::vector<int> &features);
    // After it: the boards kept
    void After(Naomi &naomi);
    // Whether the board was put back in this frame (a match kept as a replay ends there)
    bool PutBackAt(uint64_t frame) const {
        return m_putBack.count(frame) != 0;
    }

    // For a viewer who comes in at frame `at` (netplay.h, NetGame::forViewers): all of this as it was before that frame, the
    // boards as what differs from the state there. And taken by the viewer
    std::function<std::vector<uint8_t>(const std::vector<uint8_t> &state)> ForViewers(uint64_t at) const;
    bool AsViewer(const std::vector<uint8_t> &state, const std::vector<uint8_t> &more);

private:
    static constexpr uint64_t kNever = UINT64_MAX;
    struct Now {
        std::array<uint8_t, 2> asked{};
        std::array<uint64_t, 2> askedAt{};
        uint64_t pickAt = kNever, roundAt = kNever; // (the frame each board was kept after)
        bool chose = false;                         // (a choice screen since the last round kept)
        bool training = false;
        int option = -1;                            // (the number of the option whose value comes next)
        std::array<uint8_t, 64> values{};
    };
    // (two of each: the one in use, and one a frame run on a wrong guess may have kept)
    struct Board {
        uint64_t at = kNever;
        std::shared_ptr<std::vector<uint8_t>> data; // (shared with a viewer's start while it is packed)
    };
    using Boards = std::array<Board, 2>;
    static void KeepBoard(Naomi &naomi, Boards &boards, uint64_t &at);

    Now m_now;
    std::array<std::pair<uint64_t, Now>, 32> m_before; // (what each of the last frames began with: more than a rollback goes back)
    bool m_any = false;
    uint64_t m_next = 0; // (the frame that comes next, unless a rollback goes back)
    Boards m_pick, m_round;
    std::set<std::pair<uint64_t, int>> m_said;
    std::set<uint64_t> m_putBack;
};

} // namespace naomicomp
