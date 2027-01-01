// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#include "again.h"

#include "../machine/naomi.h"
#include "../runtime/carried.h"
#include "../runtime/game.h"
#include "../runtime/session.h"
#include "rollback.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <tuple>

namespace naomicomp {

namespace {
    bool BothIn(Naomi &naomi, const session::Description &d) {
        return ((d.playersInNow ? d.playersInNow(naomi) : naomi.ram[d.playersIn & (SH4::kRamSize - 1)]) & 3) == 3;
    }
} // namespace

bool Again::Has() {
    const session::Description *d = ThisGame().session;
    return d && d->choosing && d->selecting && d->chosen && d->fighting;
}

bool Again::Option(size_t feature) {
    const recomp::FeatureInfo &f = AllFeatures()[feature];
    if (f.category == session::kBoxPage) {
        return true;
    }
    if (f.category != session::kPage) {
        return false;
    }
    for (const char *own : {session::kStartOverAt, session::kStage, "training_clock", "join_two", "frame_log"}) {
        if (f.name == own) {
            return false;
        }
    }
    return true;
}

const std::vector<size_t> &Again::Options() {
    static const std::vector<size_t> options = [] {
        std::vector<size_t> list;
        for (size_t i = 0; Has() && i < AllFeatures().size() && list.size() < std::tuple_size_v<decltype(Now::values)>; i++) {
            if (Option(i)) {
                list.push_back(i);
            }
        }
        return list;
    }();
    return options;
}

int Again::Value(size_t option) const {
    if (!m_now.training) {
        return 0;
    }
    if (const int value = m_now.values[option]) {
        return value;
    }
    const std::vector<std::string> &always = ThisGame().session->alwaysOn;
    return std::find(always.begin(), always.end(), AllFeatures()[Options()[option]].name) != always.end() ? 1 : 0;
}

void Again::KeepBoard(Naomi &naomi, Boards &boards, uint64_t &at) {
    const uint64_t frame = naomi.frame;
    // (the same frame's again, or the one not in use)
    Board &board = boards[0].at == frame || (boards[1].at != frame && boards[0].at != at) ? boards[0] : boards[1];
    if (!board.data || board.data.use_count() > 1) {
        board.data = std::make_shared<std::vector<uint8_t>>();
    }
    rollback::Keep(naomi, *board.data);
    board.at = at = frame;
    if (static const bool log = getenv("NAOMICOMP_AGAIN_LOG") != nullptr; log) {
        fprintf(stderr, "online: again: the board kept after frame %llu\n", static_cast<unsigned long long>(frame)); // (checks)
    }
}

void Again::Before(Naomi &naomi, uint16_t players[2], std::vector<int> &features) {
    if (!Has()) {
        return;
    }
    const uint64_t frame = naomi.frame;
    auto &slot = m_before[frame % m_before.size()];
    if (m_any && frame != m_next && slot.first == frame) {
        m_now = slot.second; // (gone back to this frame. The ones run again after it go on from it: theirs were a wrong guess's)
    }
    slot = {frame, m_now};
    m_any = true;
    m_next = frame + 1;
    Ask asks[2] = {kNothing, kNothing};
    for (int k = 0; k < 2; k++) {
        if (IsAsk(players[k])) {
            asks[k] = static_cast<Ask>((players[k] >> 4) & 3);
            if (const uint8_t byte = ByteIn(players[k]); asks[k] == kNothing && k == host) {
                if (m_now.option < 0) {
                    m_now.option = byte;
                } else {
                    if (m_now.option == kTraining) {
                        m_now.training = byte != 0;
                    } else if (static_cast<size_t>(m_now.option) < Options().size()) {
                        m_now.values[static_cast<size_t>(m_now.option)] = byte;
                    }
                    if (static const bool log = getenv("NAOMICOMP_AGAIN_LOG") != nullptr; log) {
                        fprintf(stderr, "online: again: frame %llu, option %d is %u\n", static_cast<unsigned long long>(frame), m_now.option, byte);
                    }
                    m_now.option = -1;
                }
            }
            players[k] = 0;
        }
        if (asks[k] == kTakenBack || (m_now.asked[k] && frame - m_now.askedAt[k] > kAsksFor)) {
            m_now.asked[k] = kNothing;
        }
        if ((asks[k] == kRematch || asks[k] == kPick) && Ready(asks[k])) {
            m_now.asked[k] = asks[k];
            m_now.askedAt[k] = frame;
        }
    }
    for (size_t i = 0; i < Options().size(); i++) {
        if (Options()[i] < features.size()) {
            features[Options()[i]] = Value(i);
        }
    }
    if (m_now.training && (m_now.asked[0] == kRematch || m_now.asked[1] == kRematch)) {
        m_now.asked = {kRematch, kRematch}; // (the round started over: either's)
    }
    const Ask both = m_now.asked[0] == m_now.asked[1] ? Asked(0) : kNothing;
    if (both == kNothing) {
        for (int k = 0; k < 2; k++) {
            if (asks[k] && (asks[k] == kTakenBack || Asked(k) == asks[k]) && m_said.insert({frame, k}).second && said) {
                said(k, asks[k]);
            }
        }
        return;
    }
    const Boards &boards = both == kRematch ? m_round : m_pick;
    const uint64_t at = both == kRematch ? m_now.roundAt : m_now.pickAt;
    m_now.asked = {};
    for (const Board &board : boards) {
        if (board.at != at) {
            continue;
        }
        // (as Reset game: the memories the board keeps its settings in and the frame's number stay as they are)
        const std::vector<uint8_t> memories = rollback::BoardMemories(naomi);
        if (rollback::PutBack(naomi, *board.data)) {
            rollback::TakeBoardMemories(naomi, memories);
            naomi.frame = frame;
            m_putBack.insert(frame);
            if (m_said.insert({frame, -1}).second && said) {
                said(-1, both);
            }
        }
        break;
    }
}

namespace {
    void Put(std::vector<uint8_t> &out, uint64_t v) {
        for (int n = 0; n < 8; n++) {
            out.push_back(static_cast<uint8_t>(v >> (8 * n)));
        }
    }
    bool Get(const std::vector<uint8_t> &in, size_t &at, uint64_t &v) {
        if (in.size() - at < 8) {
            return false;
        }
        v = 0;
        for (int n = 0; n < 8; n++) {
            v |= static_cast<uint64_t>(in[at++]) << (8 * n);
        }
        return true;
    }
} // namespace

std::function<std::vector<uint8_t>(const std::vector<uint8_t> &)> Again::ForViewers(uint64_t at) const {
    const auto &slot = m_before[at % m_before.size()];
    const Now now = m_any && slot.first == at ? slot.second : m_now;
    std::array<std::shared_ptr<const std::vector<uint8_t>>, 2> kept;
    for (size_t n = 0; n < 2; n++) {
        for (const Board &board : n ? m_round : m_pick) {
            if (board.at != kNever && board.at == (n ? now.roundAt : now.pickAt)) {
                kept[n] = board.data;
            }
        }
    }
    // (and what the training options carry: how long since a hit, for the refills)
    const auto &take = training::TheCarried().take;
    return [now, kept, at, ours = static_cast<uint64_t>(host), carried = take ? take(at) : std::vector<uint8_t>()](const std::vector<uint8_t> &state) {
        std::vector<uint8_t> out;
        for (const uint64_t v : {ours, uint64_t(now.asked[0]), uint64_t(now.asked[1]), now.askedAt[0], now.askedAt[1], now.pickAt, now.roundAt,
                                 uint64_t(now.chose), uint64_t(now.training), uint64_t(now.option + 1), at}) {
            Put(out, v);
        }
        out.insert(out.end(), now.values.begin(), now.values.end());
        Put(out, carried.size());
        out.insert(out.end(), carried.begin(), carried.end());
        for (const auto &board : kept) {
            Put(out, board ? board->size() : 0);
            for (size_t n = 0; board && n < board->size(); n++) {
                out.push_back((*board)[n] ^ (n < state.size() ? state[n] : 0));
            }
        }
        return out;
    };
}

bool Again::AsViewer(const std::vector<uint8_t> &state, const std::vector<uint8_t> &more) {
    uint64_t v[11];
    size_t at = 0;
    for (uint64_t &value : v) {
        if (!Get(more, at, value)) {
            return false;
        }
    }
    Now now;
    if (more.size() - at < now.values.size() || v[0] > 1 || v[1] > 3 || v[2] > 3 || v[9] > 256) {
        return false;
    }
    now.asked = {static_cast<uint8_t>(v[1]), static_cast<uint8_t>(v[2])};
    now.askedAt = {v[3], v[4]};
    now.pickAt = v[5];
    now.roundAt = v[6];
    now.chose = v[7] != 0;
    now.training = v[8] != 0;
    now.option = static_cast<int>(v[9]) - 1;
    std::copy_n(more.begin() + static_cast<ptrdiff_t>(at), now.values.size(), now.values.begin());
    at += now.values.size();
    uint64_t carried = 0;
    if (!Get(more, at, carried) || carried > more.size() - at) {
        return false;
    }
    const auto from = more.begin() + static_cast<ptrdiff_t>(at);
    std::vector<uint8_t> given(from, from + static_cast<ptrdiff_t>(carried));
    at += carried;
    for (size_t n = 0; n < 2; n++) {
        uint64_t size = 0;
        if (!Get(more, at, size) || size > more.size() - at) {
            return false;
        }
        Boards &boards = n ? m_round : m_pick;
        boards = {};
        if (size) {
            boards[0].at = n ? now.roundAt : now.pickAt;
            boards[0].data = std::make_shared<std::vector<uint8_t>>(more.begin() + static_cast<ptrdiff_t>(at), more.begin() + static_cast<ptrdiff_t>(at + size));
            for (size_t k = 0; k < std::min<size_t>(size, state.size()); k++) {
                (*boards[0].data)[k] ^= state[k];
            }
        }
        at += size;
    }
    host = static_cast<int>(v[0]);
    m_now = now;
    m_any = false;
    training::TheCarried().given = std::move(given);
    training::TheCarried().givenAt = v[10];
    return at == more.size();
}

void Again::After(Naomi &naomi) {
    if (!Has()) {
        return;
    }
    const session::Description &d = *ThisGame().session;
    if (!BothIn(naomi, d)) {
        return;
    }
    const bool choosing = d.selecting(naomi) || d.choosing(naomi);
    if (choosing) {
        m_now.chose = true;
        // (once: after a match the screen comes back for the loser alone)
        if (m_now.pickAt == kNever && d.choosing(naomi) && !d.chosen(naomi, 0) && !d.chosen(naomi, 1)) {
            KeepBoard(naomi, m_pick, m_now.pickAt);
        }
    } else if (m_now.chose && d.fighting(naomi)) {
        m_now.chose = false;
        KeepBoard(naomi, m_round, m_now.roundAt);
    }
}

} // namespace naomicomp
