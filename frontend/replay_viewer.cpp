// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE; from naomicomp's port/match_replay.cpp.
// The replay viewer (replay_viewer.h): the states it goes back to, its controls, and the bar.
#include "replay_viewer.h"
#include "log_later.h"
#include "overlay_font.h"
#include "packed_state.h"

#include "../recomp-common/text.h"

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <thread>

namespace port {

struct ReplayViewer::Keeper {
    static constexpr int kBuffers = 3;

    explicit Keeper(std::shared_ptr<const std::vector<uint8_t>> first) : base(std::move(first)), thread([this] { Run(); }) {
    }
    ~Keeper() {
        {
            std::lock_guard lock(mutex);
            stop = true;
        }
        changed.notify_all();
        thread.join();
    }
    // A state for `frame` (made by `fill`) unless there is one: `must` waits for a buffer, else none is kept while the
    // thread is behind
    void Offer(uint32_t frame, bool must, const std::function<void(std::vector<uint8_t> &)> &fill) {
        std::vector<uint8_t> raw;
        {
            std::unique_lock lock(mutex);
            if (asked.count(frame)) {
                return;
            }
            if (spare.empty() && buffers >= kBuffers) {
                if (!must) {
                    return;
                }
                changed.wait(lock, [this] { return !spare.empty(); });
            }
            if (!spare.empty()) {
                raw = std::move(spare.back());
                spare.pop_back();
            } else {
                buffers++;
            }
            asked.insert(frame);
        }
        fill(raw);
        {
            std::lock_guard lock(mutex);
            jobs.push_back({frame, std::move(raw), nullptr});
        }
        changed.notify_all();
    }
    // One made whole on the thread, by what `begin` gives once it has copied what it needs. Waits until the last is done
    void OfferSoon(uint32_t frame, const std::function<std::function<void(std::vector<uint8_t> &)>()> &begin) {
        std::vector<uint8_t> raw;
        {
            std::unique_lock lock(mutex);
            if (asked.count(frame)) {
                return;
            }
            changed.wait(lock, [this] { return jobs.empty() && !working; });
            if (!spare.empty()) {
                raw = std::move(spare.back());
                spare.pop_back();
            }
            asked.insert(frame);
        }
        auto write = begin();
        {
            std::lock_guard lock(mutex);
            jobs.push_back({frame, std::move(raw), std::move(write)});
        }
        changed.notify_all();
    }
    // The latest state made at or before `most` (false: none)
    bool Nearest(uint32_t most, uint32_t &frame) {
        std::lock_guard lock(mutex);
        auto it = done.upper_bound(most);
        if (it == done.begin()) {
            return false;
        }
        frame = std::prev(it)->first;
        return true;
    }
    // ... made whole again, into `out`
    bool Unpack(uint32_t frame, std::vector<uint8_t> &out) {
        std::lock_guard lock(mutex);
        const auto it = done.find(frame);
        if (it == done.end()) {
            return false;
        }
        it->second.Unpack(*base, out);
        return true;
    }
    size_t Count() {
        std::lock_guard lock(mutex);
        return done.size();
    }

private:
    struct Job {
        uint32_t frame;
        std::vector<uint8_t> raw;
        std::function<void(std::vector<uint8_t> &)> write; // (none: `raw` is made already)
    };
    void Run() {
        for (;;) {
            Job job;
            {
                std::unique_lock lock(mutex);
                changed.wait(lock, [this] { return stop || !jobs.empty(); });
                if (stop) {
                    return;
                }
                job = std::move(jobs.front());
                jobs.pop_front();
                working = true;
            }
            if (job.write) {
                job.write(job.raw);
            }
            PackedState p(*base, job.raw);
            {
                std::lock_guard lock(mutex);
                working = false;
                spare.push_back(std::move(job.raw));
                if (job.frame % kKeepEvery != 0) {
                    dense.push_back(job.frame);
                    denseBytes += p.Bytes();
                }
                done[job.frame] = std::move(p);
                while (denseBytes > kDenseBytes && !dense.empty()) {
                    const auto it = done.find(dense.front());
                    if (it != done.end()) {
                        denseBytes -= it->second.Bytes();
                        done.erase(it);
                    }
                    asked.erase(dense.front());
                    dense.pop_front();
                }
            }
            changed.notify_all();
        }
    }

    std::shared_ptr<const std::vector<uint8_t>> base;
    std::mutex mutex;
    std::condition_variable changed;
    bool stop = false, working = false;
    std::deque<Job> jobs;
    std::vector<std::vector<uint8_t>> spare;
    int buffers = 0;
    std::map<uint32_t, PackedState> done;
    std::set<uint32_t> asked;
    std::deque<uint32_t> dense;
    size_t denseBytes = 0;
    std::thread thread; // (last: it uses the rest)
};

ReplayViewer::ReplayViewer() = default;
ReplayViewer::~ReplayViewer() = default;

bool ReplayViewer::Open(std::vector<uint8_t> state, uint32_t frames, std::set<uint32_t> rounds, double rate, std::string label, bool headless) {
    Close();
    if (!host.putBack(state)) {
        return false;
    }
    m_base = std::make_shared<const std::vector<uint8_t>>(std::move(state));
    m_keeper = std::make_unique<Keeper>(m_base);
    m_frames = frames;
    m_rounds = std::move(rounds);
    m_rate = rate;
    m_label = std::move(label);
    for (char &c : m_label) {
        c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
    }
    m_headless = headless;
    m_open = true;
    m_toldDiffers = false;
    Seek(0, true);
    // (the first of each is all of the board: copied now, not in a frame's time)
    if (host.lately) {
        host.lately->Keep(0);
    }
    if (host.keepSoon) {
        host.keepSoon();
    }
    m_barUntil = m_tick + kBarTicks * 2;
    m_last = ~0u; // (what is held now is not a press)
    return true;
}

void ReplayViewer::Close() {
    m_open = false;
    m_keeper.reset();
    if (host.lately) {
        host.lately->Clear();
    }
    m_keepMs = 0;
    m_fasterOn = false;
    m_seeking = 0;
    m_seekAt = -1;
    m_base.reset();
    m_rounds.clear();
    for (std::vector<uint8_t> *memory : {&m_scratch, &m_takenState}) {
        memory->clear();
        memory->shrink_to_fit();
    }
    m_zones.clear();
    m_note.clear();
    m_noteUntil = m_mouseUntil = 0;
    m_jumpSince = {};
    m_at = m_frames = 0;
    m_takenBy[0] = m_takenBy[1] = -1;
    m_heldBack[0] = m_heldBack[1] = false;
    m_skip = 0;
    m_pendingSeek = m_dragTo = m_dragAt = m_loopFrom = m_loopTo = -1;
    m_pendingBack = m_pendingRun = 0;
    m_toRound = m_outOfStep = m_over = m_paused = m_fightingNow = m_fastHeld = m_rewindHeld = m_dragging = false;
    m_slow = 1;
    m_mouseHeld = m_mousePressed = 0;
}

std::string ReplayViewer::Length(uint32_t frames) const {
    const auto seconds = static_cast<unsigned>(static_cast<double>(frames) / m_rate);
    char text[24];
    snprintf(text, sizeof text, "%u:%02u", seconds / 60, seconds % 60);
    return text;
}

void ReplayViewer::Say(std::string words, uint64_t ticks) {
    m_note = std::move(words);
    m_noteUntil = m_tick + ticks;
}

// The rounds; in a game without, a mark a minute
std::set<uint32_t> ReplayViewer::Marks() const {
    if (host.fighting) {
        return m_rounds;
    }
    std::set<uint32_t> marks;
    const auto minute = static_cast<uint32_t>(std::lround(60 * m_rate));
    for (uint32_t at = minute; at < m_frames; at += minute) {
        marks.insert(at);
    }
    return marks;
}

void ReplayViewer::RunOne(bool drawn) {
    if (!AnyTaken()) {
        // A state now and then, to go back to from anywhere; and each frame's lately, for a frame back and rewind (not on
        // the way to a far place)
        const bool sparse = m_at > 0 && m_at % kKeepEvery == 0;
        const auto from = std::chrono::steady_clock::now();
        if (sparse && host.keepSoon) {
            m_keeper->OfferSoon(m_at, host.keepSoon);
        }
        const bool near = drawn || m_keepAll;
        if (near && host.lately) {
            host.lately->Keep(m_at);
        } else if ((sparse && !host.keepSoon) || (near && !host.lately)) {
            m_keeper->Offer(m_at, sparse || m_keepAll, host.keep);
        }
        m_keepMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
    }
    host.run(m_at, drawn);
    if (!drawn) {
        DropSound();
    }
    m_at++;
    const bool fighting = host.fighting && host.fighting();
    if (!AnyTaken()) {
        if (fighting && !m_fightingNow) {
            // (some rounds are found only as it plays; one known a frame or two away is the same)
            const auto near = m_rounds.lower_bound(m_at > 3 ? m_at - 3 : 0);
            if (near == m_rounds.end() || *near > m_at + 1) {
                m_rounds.insert(m_at - 1);
            }
            if (m_toRound && m_at - 1 > m_toRoundFrom) {
                m_toRound = false;
                m_skip = 0;
            }
        }
        if (!host.inStep(m_at)) {
            if (!m_outOfStep) {
                port::LogLine(stderr, "replay: out of step at frame %u\n", m_at);
            }
            m_outOfStep = true;
            if (!m_toldDiffers && host.differs) {
                host.differs();
            }
            m_toldDiffers = true; // (once: it goes on, and the bar says it for as long as it is so)
        }
        if (m_loopTo > m_loopFrom && m_at >= static_cast<uint32_t>(m_loopTo)) {
            m_pendingSeek = m_loopFrom; // (the loop: back to its start, at the next tick)
        } else if (m_at == m_frames && !m_over) {
            // (its last frame: stopped there, to go back or to play on from)
            m_over = true;
            m_skip = 0;
            m_toRound = m_fastHeld = false;
            m_paused = !m_headless;
            port::LogLine(stderr, "replay: over after %u frames%s\n", m_at, m_outOfStep ? ", out of step" : ", in step");
        }
    }
    m_fightingNow = fighting;
}

void ReplayViewer::Seek(int64_t to, bool afresh) {
    const auto target = static_cast<uint32_t>(std::clamp<int64_t>(to, 0, m_frames));
    m_takenBy[0] = m_takenBy[1] = -1;
    m_heldBack[0] = m_heldBack[1] = false;
    m_takenState.clear();
    m_over = m_toRound = false;
    m_pendingSeek = -1;
    // (from the nearest state kept at least two frames before it, so that the last two are drawn: a game shows what it
    // drew a frame before; on from here, when it is nearer)
    uint32_t from = 0;
    bool have = m_keeper->Nearest(target >= 2 ? target - 2 : 0, from);
    uint32_t recent = 0;
    const bool lately = host.lately && host.lately->Nearest(target >= 2 ? target - 2 : 0, recent) && (!have || recent >= from);
    if (lately) {
        from = recent;
        have = true;
    }
    if (!afresh && target >= m_at && from <= m_at) {
        m_skip = target - m_at;
        return;
    }
    if (!lately || !host.lately->PutBack(from)) {
        const std::vector<uint8_t> *state = m_base.get();
        if (have && m_keeper->Unpack(from, m_scratch)) {
            state = &m_scratch;
        } else {
            from = 0;
        }
        host.putBack(*state);
    }
    DropSound();
    m_at = from;
    m_fightingNow = from > 0 && host.fighting && host.fighting();
    m_skip = static_cast<int64_t>(target - from);
    if (from == 0) {
        m_outOfStep = false;
    }
}

void ReplayViewer::Settle() {
    while (m_skip > 0 && m_open) {
        m_skip--;
        RunOne(m_skip < 2);
        DropSound();
    }
}

bool ReplayViewer::Back(int frames) {
    if (m_at == 0) {
        return false;
    }
    Seek(m_at > static_cast<uint32_t>(frames) ? m_at - static_cast<uint32_t>(frames) : 0, true);
    // (past the moments lately, it comes from one up to kKeepEvery frames before: were those between not kept, each step of a
    // rewind from there on would run them all again. That run is a pause in a held rewind, about a second in CvS2, once for
    // every stretch of moments kept)
    m_keepAll = true;
    Settle();
    m_keepAll = false;
    return true;
}

int ReplayViewer::SeekBy(int frames) {
    if (m_seekAt < 0) {
        m_seekAt = m_at;
    }
    m_seekAt = std::clamp<int64_t>(m_seekAt + frames, 0, m_frames);
    // The latest place kept before it (run from two frames before, to be drawn: as Seek does)
    uint32_t kept = 0, recent = 0;
    const auto most = static_cast<uint32_t>(std::max<int64_t>(m_seekAt - 2, 0));
    if (!m_keeper->Nearest(most, kept)) {
        kept = 0;
    }
    if (host.lately && host.lately->Nearest(most, recent)) {
        kept = std::max(kept, recent);
    }
    const uint32_t place = m_seekAt == 0 ? 0 : std::min(kept + 2, m_frames);
    if (frames < 0) {
        if (place >= m_at) {
            return 0; // (not as far back as the next one yet)
        }
        Seek(place, true);
        Settle();
        return 1;
    }
    int ran = 0;
    if (place > m_at + 2) {
        Seek(place, true);
        Settle();
        ran = 2;
    }
    const auto began = std::chrono::steady_clock::now();
    const auto spent = [&began] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count(); };
    int draw = 2; // (the last two)
    for (int ran1 = 0; !m_over && draw > 0 && m_at < m_seekAt; ran1++, ran++) {
        const double each = ran1 ? spent() / ran1 : 0;
        if (draw < 2 || m_at + 2 >= m_seekAt || spent() + 3 * each > kSeekOnMs) {
            draw--;
        }
        RunOne(draw < 2);
    }
    DropSound();
    // (where nothing is kept yet it goes no faster than it runs; a little ahead, to come to the next place that is)
    m_seekAt = std::min<int64_t>(m_seekAt, static_cast<int64_t>(m_at) + kKeepEvery + kSeekFrames);
    return ran;
}

void ReplayViewer::Restart() {
    if (AnyTaken()) {
        Watch();
    }
    Seek(0);
    m_paused = false;
}

void ReplayViewer::GoOn() {
    if (AnyTaken()) {
        Watch();
    }
    m_paused = m_over;
}

size_t ReplayViewer::KeptStates() const {
    return (m_keeper ? m_keeper->Count() : 0) + (host.lately ? host.lately->Count() : 0);
}

void ReplayViewer::Retry() {
    if (!m_open || m_takenState.empty()) {
        return;
    }
    host.putBack(m_takenState);
    DropSound();
    m_at = m_takenAt;
    m_skip = 0;
    m_retries++;
    Say("TRY " + std::to_string(m_retries + 1), 120);
    m_paused = false;
}

void ReplayViewer::Watch() {
    if (!m_open || !AnyTaken()) {
        return;
    }
    const uint32_t from = m_takenAt;
    Seek(from, true); // (the replay again from where the side was taken; Seek gives the sides back)
    m_retries = 0;
    m_paused = true; // (stopped there, to look at it)
    Say("BACK TO THE REPLAY", 120);
    m_barUntil = m_tick + kBarTicks;
    m_last = ~0u;
}

void ReplayViewer::Take(int side, int by) {
    if (m_takenBy[side] >= 0) {
        return;
    }
    if (const char *why = host.refuses ? host.refuses(side) : nullptr) {
        Say(why, 150);
        return;
    }
    if (!AnyTaken()) {
        Settle();
        host.keep(m_takenState);
        m_takenAt = m_at;
        m_retries = 0;
    }
    m_takenBy[side] = by;
    m_heldBack[side] = true;
    m_over = m_fastHeld = m_rewindHeld = m_toRound = m_paused = false;
    m_skip = 0;
    m_slow = 1;
    Say(side == 0 ? "PLAYING AS P1" : "PLAYING AS P2", 150);
}

void ReplayViewer::PlayOrStop() {
    if (m_over) {
        Seek(0);
        m_paused = false;
    } else {
        m_paused = !m_paused;
    }
    m_barUntil = m_tick + kBarTicks;
}

void ReplayViewer::Toggle(Readout readout, const char *what) {
    if (!host.has || !host.has(readout)) {
        Say(std::string("NO ") + what + " IN THIS GAME", 120);
    } else {
        const bool on = !host.on(readout);
        host.set(readout, on);
        Say(std::string(what) + (on ? " ON" : " OFF"), 120);
    }
    if (m_paused && m_at >= 2) {
        // (stopped: the frame drawn again with it, from two before)
        Back(2);
        m_pendingRun += 2;
    }
}

void ReplayViewer::Controls(uint32_t held) {
    const uint32_t pressed = (held & ~m_last) | m_mousePressed;
    m_last = held;
    const uint32_t all = held | m_mouseHeld | m_mousePressed;
    m_mousePressed = 0;
    // A side taken over; the same button again, or the other of the player playing, gives it back
    constexpr uint32_t kTakes = kTake1 | kTake2 | kTake1By2 | kTake2By2;
    for (int side = 0; side < 2; side++) {
        m_heldBack[side] = m_heldBack[side] && (held & kTakes);
    }
    if (pressed & kTakes) {
        const int by = (pressed & (kTake1 | kTake2)) ? 0 : 1;
        if (m_takenBy[0] == by || m_takenBy[1] == by) {
            (pressed & (kTake1 | kTake2By2)) ? Watch() : Retry();
            return;
        }
        const int side = (pressed & (kTake1 | kTake1By2)) ? 0 : 1;
        Take(side, by);
    }
    if (AnyTaken()) {
        m_fastHeld = m_rewindHeld = false;
        m_seeking = 0;
        m_seekAt = -1;
        if (pressed & kRetry) {
            Retry();
        }
        return; // (the controls are the game's now)
    }
    if (pressed || (all & (kBack | kOn))) {
        m_barUntil = m_tick + kBarTicks;
    }
    if (pressed & kPlay) {
        PlayOrStop();
    }
    if (pressed & kSlow) {
        m_slow = m_slow == 1 ? 2 : m_slow == 2 ? 4 : 1;
        Say(m_slow == 1 ? "NORMAL SPEED" : m_slow == 2 ? "1/2 SPEED" : "1/4 SPEED", 120);
    }
    // Back and on: stopped, a frame (held, frame after frame); playing, rewind and fast forward while held
    for (int way = 0; way < 2; way++) {
        m_heldTicks[way] = (all & (way == 0 ? kBack : kOn)) ? m_heldTicks[way] + 1 : 0;
    }
    const bool faster = (all & kFaster) || m_fasterOn;
    m_seeking = !faster || !(all & (kBack | kOn)) || (all & kBack && all & kOn) ? 0 : (all & kBack) ? -1 : 1;
    if (!m_seeking) {
        m_seekAt = -1;
    }
    if (m_seeking) {
        m_heldTicks[0] = m_heldTicks[1] = 2; // (let go of the other first, it is not a step)
        m_rewindHeld = m_seeking < 0;
        m_fastHeld = m_seeking > 0 && !m_over;
        m_skip = 0;
        m_toRound = false;
    } else if (m_paused) {
        m_fastHeld = m_rewindHeld = false;
        for (int way = 0; way < 2; way++) {
            const int ticks = m_heldTicks[way];
            if (ticks == 1 || (ticks > kHoldTicks && ticks % 2 == 0)) {
                (way == 0 ? m_pendingBack : m_pendingRun)++;
            }
        }
    } else {
        m_rewindHeld = (all & kBack) && !(all & kOn);
        m_fastHeld = (all & kOn) && !(all & kBack) && !m_over;
    }
    if ((pressed & kPrevious) && host.fighting) {
        // (the latest beginning before now, by more than a second: pressed early in a round, the round before)
        uint32_t to = 0;
        for (const uint32_t mark : Marks()) {
            if (mark + 60 < m_at) {
                to = mark;
            }
        }
        Seek(to);
        Say(to == 0 ? "START" : "ROUND START", 90);
    }
    if ((pressed & kNext) && host.fighting) {
        const std::set<uint32_t> marks = Marks();
        const auto next = marks.upper_bound(m_at + 1);
        if (next != marks.end()) {
            Say("NEXT ROUND", 90);
            Seek(*next);
        } else if (m_at < m_frames) {
            // (no later round known yet, as for an online match's: on until one begins, or to the end)
            m_skip = m_frames - m_at;
            m_toRound = true;
            m_toRoundFrom = m_at;
            Say("NEXT ROUND", 90);
        }
    }
    if (pressed & kLoop) {
        if (m_loopFrom < 0) {
            m_loopFrom = m_at;
            Say("LOOP START SET", 150);
        } else if (m_loopTo < 0 && m_at > static_cast<uint32_t>(m_loopFrom) + 10) {
            m_loopTo = m_at;
            Say("LOOP ON", 150);
            Seek(m_loopFrom);
        } else {
            m_loopFrom = m_loopTo = -1;
            Say("LOOP OFF", 150);
        }
    }
    if (pressed & kBoxes) {
        Toggle(Readout::Boxes, "HIT BOXES");
    }
    if (pressed & kInputs) {
        Toggle(Readout::Inputs, "INPUTS");
    }
    if ((pressed & kData) && host.fighting) {
        Toggle(Readout::Data, "FRAME DATA");
    }
}

int ReplayViewer::Jumping() const {
    if (!m_open || AnyTaken() || m_skip <= 0 || m_jumpSince == std::chrono::steady_clock::time_point{}) {
        return 0;
    }
    return std::chrono::steady_clock::now() - m_jumpSince > std::chrono::milliseconds(200) ? 2 : 1;
}

int ReplayViewer::Tick(uint32_t held) {
    m_tick++;
    m_keepMs = 0;
    Controls(held);
    if (!m_open) {
        return 0;
    }
    if (AnyTaken()) {
        RunOne(true);
        return 1;
    }
    if (m_dragTo >= 0 && (m_dragTo >= m_at || m_skip <= 0 || m_skip > static_cast<int64_t>(kKeepEvery))) {
        // (the timeline clicked or dragged: not while it is still on its way back to the last place asked for, or a drag
        // would never show one)
        const int64_t to = m_dragTo;
        m_dragTo = -1;
        if (m_loopTo >= 0 && (to < m_loopFrom || to >= m_loopTo)) {
            m_loopFrom = m_loopTo = -1; // (out of the loop: it is over)
            Say("LOOP OFF", 90);
        }
        if (to != m_at) {
            Seek(to);
        }
    }
    if (m_pendingSeek >= 0) {
        Seek(m_pendingSeek);
        m_seekAt = -1;
    }
    // (a jump under way, for the loading screen: Jumping. Not while the timeline is held: there the places gone by are
    // what the drag is felt by)
    if (m_skip <= 0 || m_dragging) {
        m_jumpSince = {};
    } else if (m_jumpSince == std::chrono::steady_clock::time_point{}) {
        m_jumpSince = std::chrono::steady_clock::now();
    }
    if (m_skip > 0) {
        // (on the way to a place: unheard, as many frames as a tick has time for; drawn, a tick's first, to see it go by,
        // and the last two)
        const auto began = std::chrono::steady_clock::now();
        const auto spent = [&began] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count(); };
        bool first = true;
        int ran = 0;
        while (m_skip > 0 && (spent() < kSeekMs || m_skip <= 2)) {
            m_skip--;
            RunOne(first || m_skip < 2 || m_toRound);
            ran++;
            first = false;
            DropSound();
        }
        if (m_skip == 0) {
            m_toRound = false;
        }
        return ran;
    }
    if (m_seeking) {
        if (m_seeking < 0 && m_at == 0) {
            Say("START", 60);
            return 0;
        }
        // (as time goes, however long the ticks are)
        const auto now = std::chrono::steady_clock::now();
        const double since = std::chrono::duration<double>(now - m_seekTick).count();
        m_seekTick = now;
        const int frames = m_seekAt < 0 ? kSeekFrames : static_cast<int>(std::lround(std::clamp(since * m_rate, 0.0, 6.0) * kSeekFrames));
        const uint32_t was = m_at;
        const int ran = SeekBy(m_seeking * frames);
        if (static const bool times = getenv("MARE_TOOL_TIMES") != nullptr; times) {
            port::LogLine(stderr, "replay seek: %u to %u, %d run, %.1f ms, %.1f since\n", was, m_at, ran,
                          std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - now).count(), since * 1000);
        }
        return ran;
    }
    if (m_pendingBack > 0) {
        m_pendingBack--;
        return Back(1) ? 1 : 0;
    }
    if (m_rewindHeld) {
        if (!Back(kRewindFrames)) {
            Say("START", 60);
        }
        return 1;
    }
    if (m_paused) {
        if (m_pendingRun > 0) {
            m_pendingRun--;
            if (m_at < m_frames) {
                RunOne(true);
                return 1;
            }
        }
        return 0;
    }
    if (m_fastHeld) {
        int ran = 0;
        for (; ran < kFastForward && !m_over; ran++) {
            RunOne(ran >= kFastForward - 2);
        }
        DropSound();
        return ran;
    }
    if (m_slow > 1 && m_tick % static_cast<uint64_t>(m_slow) != 0) {
        return 0;
    }
    RunOne(true);
    return 1;
}

// ---------------------------------------------------------------------------------------------------------------
// The bar at the bottom: where it is, what each control does and its name on what the player holds; and the mouse on it.
// Drawn in the picture's own pixels, in the overlay's letters (Type), smaller only where the controls would not fit

namespace {
    using recomp::text::Color;
    constexpr Color kWhite{255, 255, 255, 255}, kDim{170, 176, 190, 255}, kLit{255, 214, 64, 255}, kRed{235, 64, 64, 255},
        kPanel{12, 14, 22, 200}, kKeyInk{110, 200, 255, 255}, kUnder{110, 200, 255, 70};
    uint32_t Pixel(Color c) {
        return static_cast<uint32_t>(c.a) << 24 | static_cast<uint32_t>(c.b) << 16 | static_cast<uint32_t>(c.g) << 8 | c.r;
    }

    // The transport's little pictures, and the PlayStation's signs
    enum class Icon { None, Start, Back, Rewind, Play, Pause, Forward, Step, Next, Cross, Circle, Square, Triangle };
    float IconWidth(Icon icon) { // (of its height)
        switch (icon) {
        case Icon::None: return 0;
        case Icon::Start: case Icon::Next: return 1.3f;
        case Icon::Rewind: case Icon::Forward: return 1.15f;
        case Icon::Back: case Icon::Step: return 0.8f;
        case Icon::Play: return 0.6f;
        case Icon::Pause: return 0.7f;
        default: return 1.0f;
        }
    }
    bool InIcon(Icon icon, float u, float v) {
        const auto right = [&](float at) { return u >= at && u - at < 0.58f * (1 - std::abs(2 * v - 1)); };
        const auto left = [&](float at) { return u < at + 0.58f && at + 0.58f - u < 0.58f * (1 - std::abs(2 * v - 1)); };
        const auto post = [&](float at, float wide) { return u >= at && u < at + wide; };
        const float dx = std::abs(u - 0.5f), dy = std::abs(v - 0.5f);
        switch (icon) {
        case Icon::None: return false;
        case Icon::Start: return post(0, 0.14f) || left(0.14f) || left(0.72f);
        case Icon::Back: return left(0) || post(0.66f, 0.14f);
        case Icon::Rewind: return left(0) || left(0.57f);
        case Icon::Play: return right(0);
        case Icon::Pause: return post(0, 0.25f) || post(0.45f, 0.25f);
        case Icon::Forward: return right(0) || right(0.57f);
        case Icon::Step: return right(0) || post(0.66f, 0.14f);
        case Icon::Next: return right(0) || right(0.58f) || post(1.16f, 0.14f);
        case Icon::Cross: return std::abs(dx - dy) < 0.11f && dx < 0.45f;
        case Icon::Circle: return std::abs(std::sqrt(dx * dx + dy * dy) - 0.4f) < 0.085f;
        case Icon::Square: return std::max(dx, dy) < 0.45f && std::max(dx, dy) > 0.29f;
        case Icon::Triangle: {
            const auto in = [&](float top, float foot, float half) { return v >= top && v < foot && dx < half * (v - top) / (foot - top); };
            return in(0.02f, 0.94f, 0.5f) && !in(0.3f, 0.79f, 0.26f);
        }
        }
        return false;
    }
    Icon SignOf(const std::string &name) {
        return name == "cross" ? Icon::Cross : name == "circle" ? Icon::Circle : name == "square" ? Icon::Square : name == "triangle" ? Icon::Triangle : Icon::None;
    }
    std::string Upper(std::string text) {
        for (char &c : text) {
            c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
        }
        return text;
    }

    // The letters, at one size
    struct Letters {
        ReplayViewer::Type type;
        float Dot() const { // (Retro's: how large one of its dots is)
            return std::max(1.0f, std::round(type.capital / 10));
        }
        float Width(const std::string &words) const {
            return TheOverlayFont().Width(words, type.capital);
        }
        float Tall() const {
            return TheOverlayFont().Tall(type.capital);
        }
        float KeyWidth(const std::string &key) const {
            return SignOf(key) != Icon::None ? type.capital : Width(Upper(key));
        }
    };

    // One of the bar's pictures, drawn on in the whole picture's pixels
    struct Paint {
        ReplayViewer::Picture &to;
        const Letters &letters;
        void Dot(int x, int y, Color c, uint32_t a) const {
            x -= to.x;
            y -= to.y;
            if (x < 0 || y < 0 || x >= to.width || y >= to.height || !a) {
                return;
            }
            uint32_t &p = to.pixels[static_cast<size_t>(y) * to.width + x];
            const uint32_t under = (p >> 24) * (255 - a) / 255, all = a + under;
            const auto mix = [&](uint32_t ink, int shift) { return (ink * a + ((p >> shift) & 0xFF) * under) / all << shift; };
            p = all << 24 | mix(c.b, 16) | mix(c.g, 8) | mix(c.r, 0);
        }
        void Fill(float x, float y, float w, float h, Color c) const {
            const int x0 = std::max(static_cast<int>(std::lround(x)), to.x), x1 = std::min(static_cast<int>(std::lround(x + w)), to.x + to.width);
            const int y0 = std::max(static_cast<int>(std::lround(y)), to.y), y1 = std::min(static_cast<int>(std::lround(y + h)), to.y + to.height);
            for (int py = y0; py < y1; py++) {
                for (int px = x0; px < x1; px++) {
                    Dot(px, py, c, c.a);
                }
            }
        }
        void Text(float x, float y, Color c, const std::string &words) const {
            x = std::round(x) - static_cast<float>(to.x);
            y = std::round(y) - static_cast<float>(to.y);
            TheOverlayFont().Draw(to.pixels.data(), to.width, to.height, x, y, letters.type.capital, Pixel(c), words);
        }
        // (as tall as the capitals; in square dots where the letters are)
        void Draw(float x, float y, Icon icon, Color c) const {
            const float tall = letters.type.capital;
            const bool dots = letters.type.retro;
            const float dot = letters.Dot();
            const int left = static_cast<int>(std::lround(x)), top = static_cast<int>(std::lround(y));
            const int w = static_cast<int>(std::ceil(tall * IconWidth(icon))), h = static_cast<int>(std::ceil(tall));
            for (int py = 0; py < h; py++) {
                for (int px = 0; px < w; px++) {
                    int in = 0;
                    if (dots) {
                        const auto middle = [dot](int at) { return (std::floor(static_cast<float>(at) / dot) + 0.5f) * dot; };
                        in = InIcon(icon, middle(px) / tall, middle(py) / tall) ? 9 : 0;
                    } else {
                        for (int n = 0; n < 9; n++) {
                            in += InIcon(icon, (static_cast<float>(px) + (static_cast<float>(n % 3) + 0.5f) / 3) / tall,
                                         (static_cast<float>(py) + (static_cast<float>(n / 3) + 0.5f) / 3) / tall);
                        }
                    }
                    Dot(left + px, top + py, c, static_cast<uint32_t>(c.a * in / 9));
                }
            }
        }
        void Key(float x, float y, const std::string &key) const {
            if (const Icon sign = SignOf(key); sign != Icon::None) {
                Draw(x, y, sign, kKeyInk);
            } else {
                Text(x, y, kKeyInk, Upper(key));
            }
        }
    };
} // namespace

bool ReplayViewer::Draw(std::vector<Picture> &out, int width, int height, Type type) const {
    m_zones.clear();
    out.clear();
    if (!m_open || width <= 0 || height <= 0) {
        return false;
    }
    TheOverlayFont().Retro(type.retro);
    const float wide = static_cast<float>(width), high240 = static_cast<float>(height) / 240;
    m_across = wide;
    m_down = static_cast<float>(height);
    const bool lit = m_tick < m_mouseUntil;
    Letters letters{type};
    out.reserve(3); // (the bar, the time under the mouse, the note: each a Paint's while it is drawn on)
    const auto picture = [&](float x, float y, float w, float h, Color ground) -> Picture & {
        Picture &p = out.emplace_back();
        p.x = std::clamp(static_cast<int>(std::floor(x)), 0, width - 1);
        p.y = std::clamp(static_cast<int>(std::floor(y)), 0, height - 1);
        p.width = std::clamp(static_cast<int>(std::ceil(x + w)) - p.x, 1, width - p.x);
        p.height = std::clamp(static_cast<int>(std::ceil(y + h)) - p.y, 1, height - p.y);
        p.pixels.assign(static_cast<size_t>(p.width) * p.height, Pixel(ground));
        return p;
    };
    std::vector<Zone> made;
    const auto zone = [&](const Paint &c, float x, float y, float w, float h, Click click) {
        made.push_back({x, y, w, h, click});
        if (lit && click != Click::Timeline && m_mouseX >= x && m_mouseX < x + w && m_mouseY >= y && m_mouseY < y + h) {
            c.Fill(x, y, w, h, kUnder);
        }
    };
    // What a readout's switch or a side to play is: its button, and the words beside it; in rows that fit, each centred
    struct Hint {
        std::string key, what;
        Click click;
        bool lit = false;
    };
    const auto C = [&letters] { return letters.type.capital; };
    const auto rowTall = [&] { return std::round(letters.Tall() + C() * 0.25f); };
    const auto hintWidth = [&](const Hint &hint) { return letters.KeyWidth(hint.key) + C() * 0.35f + letters.Width(hint.what); };
    const auto rowsOf = [&](const std::vector<Hint> &hints) {
        std::vector<std::vector<Hint>> rows(1);
        float x = 0;
        for (const Hint &hint : hints) {
            const float w = hintWidth(hint) + C() * 1.2f;
            if (x > 0 && x + w - C() * 1.2f > wide - C()) {
                rows.emplace_back();
                x = 0;
            }
            rows.back().push_back(hint);
            x += w;
        }
        return rows;
    };
    const auto drawHints = [&](const Paint &c, float y, const std::vector<std::vector<Hint>> &rows) {
        const float gap = C() * 1.2f;
        for (const std::vector<Hint> &row : rows) {
            float total = -gap;
            for (const Hint &hint : row) {
                total += hintWidth(hint) + gap;
            }
            float x = std::max(C() * 0.2f, std::round((wide - total) / 2));
            for (const Hint &hint : row) {
                const float w = hintWidth(hint);
                zone(c, x - gap / 2 + 1, y - C() * 0.12f, w + gap - 2, rowTall(), hint.click);
                c.Key(x, y, hint.key);
                c.Text(x + letters.KeyWidth(hint.key) + C() * 0.35f, y, hint.lit ? kLit : kDim, hint.what);
                x += w + gap;
            }
            y += rowTall();
        }
    };
    float noteY = high240 * 44; // (under a fight's clock and health)
    const auto finish = [&]() {
        if (m_tick < m_noteUntil && !m_note.empty()) {
            Letters own{type}; // (as large as was asked for, where it fits)
            while (own.type.CanShrink() && own.Width(m_note) + own.type.capital > wide) {
                own.type.capital = own.type.Smaller();
            }
            const float w = own.Width(m_note), pad = std::round(own.type.capital * 0.35f);
            const Paint c{picture((wide - w) / 2 - pad, noteY, w + 2 * pad, own.Tall() + 2 * pad, kPanel), own};
            c.Text((wide - w) / 2, noteY + pad, kLit, m_note);
        }
        m_zones = std::move(made);
        return !out.empty();
    };
    if (AnyTaken()) {
        // Playing on from the replay: who, and how to stop
        const bool both = m_takenBy[0] >= 0 && m_takenBy[1] >= 0;
        std::string line = both ? "PLAYING BOTH SIDES" : m_takenBy[0] >= 0 ? "PLAYING AS P1" : "PLAYING AS P2";
        line += "   FROM " + Length(m_takenAt);
        if (m_retries) {
            line += "   TRY " + std::to_string(m_retries + 1);
        }
        const std::vector<Hint> hints = {{names.take1, "BACK TO REPLAY", Click::StopPlaying}, {names.retry, "TRY AGAIN", Click::Retry}, {names.menu, "MENU", Click::Menu}};
        while (letters.type.CanShrink() && letters.Width(line) + 4 * C() > wide) {
            letters.type.capital = letters.type.Smaller();
        }
        const auto rows = rowsOf(hints);
        const float pad = std::round(C() * 0.4f), tall = 2 * pad + rowTall() * static_cast<float>(1 + rows.size());
        const float top = high ? std::round(high240 * 42) : static_cast<float>(height) - tall;
        const Paint c{picture(0, top, wide, tall, kPanel), letters};
        const float w = letters.Width(line), x = std::round((wide - w) / 2 + C() * 0.7f);
        c.Fill(x - C() * 1.4f, top + pad, C(), C(), kRed);
        c.Text(x, top + pad, kWhite, line);
        drawHints(c, top + pad + rowTall(), rows);
        noteY = high ? top + tall + high240 * 3 : noteY;
        return finish();
    }
    const auto xIn = [this](float left, float span, int64_t frame) {
        return left + span * (m_frames ? static_cast<float>(std::min<int64_t>(frame, m_frames)) / static_cast<float>(m_frames) : 0);
    };
    if (bar == Bar::Never || !(bar == Bar::Always || m_paused || m_tick < m_barUntil || m_skip > 0 || m_over)) {
        // (out of the way: a thin line of where it is, at the very bottom)
        if (bar != Bar::Never && m_frames) {
            const float thin = std::max(2.0f, std::round(high240 * 2)), y = high ? high240 * 40 : static_cast<float>(height) - thin;
            const Paint c{picture(0, y, wide, thin, Color{0, 0, 0, 120}), letters};
            c.Fill(0, y - 1, xIn(0, wide, m_at), thin + 2, Color{235, 64, 64, 200});
        }
        return finish();
    }
    // The controls: a picture and a word of what each does, its button under it; lit, what is going on. (`other`: its word
    // the other way, stopped or not, so that nothing moves aside)
    const bool stopped = m_paused || m_over;
    struct Button {
        Icon icon;
        std::string word, other;
        std::string key;
        bool lit;
        Click click;
    };
    std::vector<Button> buttons = {
        {Icon::Start, "ROUND", "", names.previous, false, Click::Previous},
        {stopped ? Icon::Back : Icon::Rewind, stopped ? "BACK" : "REWIND", stopped ? "REWIND" : "BACK", names.back, m_rewindHeld, Click::Back},
        {stopped ? Icon::Play : Icon::Pause, stopped ? "PLAY" : "PAUSE", stopped ? "PAUSE" : "PLAY", names.play, stopped, Click::Play},
        {stopped ? Icon::Step : Icon::Forward, stopped ? "STEP" : "FAST", stopped ? "FAST" : "STEP", names.on, m_fastHeld, Click::On},
        {Icon::Next, "ROUND", "", names.next, m_toRound, Click::Next},
        {Icon::None, m_slow == 2 ? "1/2" : m_slow == 4 ? "1/4" : "SLOW", "SLOW", names.slow, m_slow > 1, Click::Slow},
        {Icon::None, "LOOP", "", names.loop, m_loopFrom >= 0, Click::Loop},
    };
    if (!host.fighting) { // (no rounds to go to)
        std::erase_if(buttons, [](const Button &b) { return b.click == Click::Previous || b.click == Click::Next; });
    }
    const auto faceOf = [&](const Button &b, const std::string &word) {
        return (b.icon != Icon::None ? C() * (IconWidth(b.icon) + 0.3f) : 0) + letters.Width(word);
    };
    float apart = 0.8f; // (between two of them, of a capital's height: wider where there is room)
    const auto cellOf = [&](const Button &b) {
        return std::round(std::max({faceOf(b, b.word), b.icon != Icon::None ? C() * 1.45f + letters.Width(b.other) : letters.Width(b.other), letters.KeyWidth(b.key)}) + C() * apart);
    };
    const auto cellsOf = [&] {
        float all = 0;
        for (const Button &b : buttons) {
            all += cellOf(b);
        }
        return all;
    };
    // (as large as asked for, unless they are wider than the picture then)
    // (on an arcade monitor, where they can be no smaller: the pictures without their words)
    if (type.least > 0 && cellsOf() + C() * 0.4f > wide) {
        letters.type.capital = type.least;
        if (cellsOf() + C() * 0.4f > wide) {
            for (Button &b : buttons) {
                if (b.icon != Icon::None) {
                    b.word.clear();
                    b.other.clear();
                }
            }
        }
    }
    while (letters.type.CanShrink() && cellsOf() + C() * 0.4f > wide) {
        letters.type.capital = letters.type.Smaller();
    }
    apart = std::clamp(0.8f + (wide * 0.72f - cellsOf()) / (7 * C()), 0.8f, 1.6f);
    const auto on = [this](Readout readout) { return host.on && host.on(readout); };
    const auto has = [this](Readout readout) { return host.has && host.has(readout); };
    std::vector<Hint> hints;
    hints.push_back({names.faster, "SEEK FASTER", Click::Faster, m_fasterOn || m_seeking != 0});
    if (has(Readout::Boxes)) {
        hints.push_back({names.boxes, "HIT BOXES", Click::Boxes, on(Readout::Boxes)});
    }
    if (has(Readout::Inputs)) {
        hints.push_back({names.inputs, "INPUTS", Click::Inputs, on(Readout::Inputs)});
    }
    if (host.fighting && has(Readout::Data)) {
        hints.push_back({names.data, "FRAME DATA", Click::Data, on(Readout::Data)});
    }
    hints.push_back({names.take1, "PLAY AS P1", Click::Take1});
    hints.push_back({names.take2, "PLAY AS P2", Click::Take2});
    const auto rows = rowsOf(hints);
    std::string state = m_skip > 0 || m_seeking ? "SEEKING" : m_over ? "END" : m_paused ? "PAUSED" : m_rewindHeld ? "REWIND" : m_fastHeld ? "FAST" : "PLAYING";
    if (m_outOfStep) {
        state = "OUT OF STEP"; // (lit: the replay went another way than the play did)
    }
    const std::string frame = "FRAME " + std::to_string(m_at);
    const float cells = cellsOf(), edge = C() * 0.6f, row = rowTall(), pad = std::round(C() * 0.4f);
    float x = std::round((wide - cells) / 2);
    // (how it plays, and the frame: beside the controls, or on a line of their own where they have no room there)
    const bool ownLine = edge + std::max(letters.Width("OUT OF STEP"), letters.Width("FRAME " + std::to_string(m_frames))) > x;
    const std::set<uint32_t> marks = Marks();
    const float markRow = marks.empty() ? 0 : row, line = std::max(3.0f, std::round(C() * 0.4f)), timeline = markRow + std::max(row, line * 3) + C() * 0.25f;
    const float tall = pad + timeline + (ownLine ? row : 0) + row * 2 + C() * 0.3f + row * static_cast<float>(rows.size()) + pad / 2;
    const float top = high ? std::round(high240 * 42) : static_cast<float>(height) - std::round(tall);
    const Paint c{picture(0, top, wide, std::round(tall), kPanel), letters};
    noteY = high ? top + tall + high240 * 3 : noteY;
    // The timeline between where it is and how long it is: the marks, the loop shaded (dragged: where it is taken to)
    const int64_t now = m_dragging && m_dragAt >= 0 ? m_dragAt : m_at;
    const std::string where = Length(static_cast<uint32_t>(now)), whole = Length(m_frames);
    const float timeY = top + pad + markRow, lineY = std::round(timeY + (C() - line) / 2);
    c.Text(edge, timeY, kWhite, where);
    c.Text(wide - edge - letters.Width(whole), timeY, kDim, whole);
    const float left = std::round(edge + std::max(letters.Width(whole), letters.Width(where)) + C() * 0.6f), right = wide - left, span = right - left;
    c.Fill(left, lineY, span, line, Color{70, 74, 88, 255});
    if (m_loopFrom >= 0) {
        const float from = xIn(left, span, m_loopFrom), to = xIn(left, span, m_loopTo >= 0 ? m_loopTo : m_at);
        c.Fill(from, lineY - line * 0.6f, std::max(1.0f, to - from), line * 2.2f, Color{80, 150, 255, 140});
    }
    c.Fill(left, lineY, xIn(left, span, now) - left, line, kRed);
    const float tick = std::max(1.0f, std::round(line / 3));
    int number = 0;
    float free = 0; // (a mark's name only where the one before leaves it room)
    for (const uint32_t at : marks) {
        const float markX = xIn(left, span, at);
        const std::string name = (host.fighting ? "R" : "") + std::to_string(++number) + (host.fighting ? "" : ":00");
        c.Fill(markX, lineY - line, tick, line * 3, kWhite);
        if (markX >= free) {
            c.Text(markX, top + pad * 0.6f, kDim, name);
            free = markX + letters.Width(name) + C() * 0.5f;
        }
    }
    c.Fill(xIn(left, span, now) - tick * 1.5f, lineY - line, tick * 3, line * 3, kWhite);
    m_timelineLeft = left;
    m_timelineAcross = span;
    const float reach = pad + timeline;
    zone(c, left - C() / 2, top, span + C(), reach, Click::Timeline);
    // How it plays, the frame, and what it is of: at the ends of the controls, or on a line of their own
    float rowY = top + reach;
    c.Text(edge, rowY, m_over || m_outOfStep ? kLit : kWhite, state);
    if (ownLine) {
        c.Text(wide - edge - letters.Width(frame), rowY, kDim, frame);
        rowY += row;
    } else {
        c.Text(edge, rowY + row, kDim, frame);
        // (whom against, in two lines at most, where there is room)
        std::string label[2];
        int at = 0;
        for (size_t from = 0; from < m_label.size() && at < 2;) {
            const size_t end = std::min(m_label.find(' ', from), m_label.size());
            const std::string word = m_label.substr(from, end - from);
            if (!label[at].empty() && label[at].size() + 1 + word.size() > 12 && ++at == 2) {
                break;
            }
            label[at] += (label[at].empty() ? "" : " ") + word.substr(0, 12);
            from = end + 1;
        }
        if (edge + std::max(letters.Width(label[0]), letters.Width(label[1])) + C() * 0.3f <= x) {
            for (int n = 0; n < 2; n++) {
                c.Text(wide - edge - letters.Width(label[n]), rowY + row * static_cast<float>(n), kDim, label[n]);
            }
        }
    }
    for (const Button &b : buttons) {
        const float cell = cellOf(b);
        zone(c, x, rowY - C() * 0.15f, cell, row * 2, b.click);
        const Color ink = b.lit ? kLit : kWhite;
        float faceX = std::round(x + (cell - faceOf(b, b.word)) / 2);
        if (b.icon != Icon::None) {
            c.Draw(faceX, rowY, b.icon, ink);
            faceX += C() * (IconWidth(b.icon) + 0.3f);
        }
        c.Text(faceX, rowY, ink, b.word);
        c.Key(std::round(x + (cell - letters.KeyWidth(b.key)) / 2), rowY + row, b.key);
        x += cell;
    }
    drawHints(c, rowY + row * 2 + C() * 0.3f, rows);
    if (lit && (m_dragging || (m_mouseY >= top && m_mouseY < top + reach && m_mouseX >= left - C() / 2 && m_mouseX < right + C() / 2))) {
        // (the time the mouse is at, over it)
        const std::string time = Length(static_cast<uint32_t>(TimeAt(m_mouseX)));
        const float w = letters.Width(time), at = std::clamp(m_mouseX - w / 2, left, std::max(left, right - w)), h = letters.Tall() + pad;
        const float over = high ? top + tall : top - h;
        const Paint small{picture(at - pad, over, w + 2 * pad, h, kPanel), letters};
        small.Text(at, over + pad / 2, kWhite, time);
    }
    return finish();
}

ReplayViewer::Click ReplayViewer::Under(float x, float y) const {
    for (const Zone &zone : m_zones) {
        if (x >= zone.x && x < zone.x + zone.w && y >= zone.y && y < zone.y + zone.h) {
            return zone.click;
        }
    }
    return Click::None;
}

int64_t ReplayViewer::TimeAt(float x) const {
    if (m_timelineAcross <= 0) {
        return 0;
    }
    return std::lround(std::clamp((x - m_timelineLeft) / m_timelineAcross, 0.0f, 1.0f) * static_cast<float>(m_frames));
}

// A button of the bar does what its control does (held for rewind and fast forward); the timeline goes where it is
// clicked, and follows a drag; the picture itself stops and plays; the wheel steps a frame
bool ReplayViewer::MouseAt(Mouse what, float fx, float fy, int wheel) {
    if (!m_open) {
        return false;
    }
    if (what != Mouse::Up) {
        m_barUntil = m_mouseUntil = m_tick + kBarTicks;
    }
    m_mouseX = fx * m_across;
    m_mouseY = fy * m_down;
    switch (what) {
    case Mouse::Move:
        if (m_dragging) {
            m_dragTo = m_dragAt = TimeAt(m_mouseX);
        }
        return false;
    case Mouse::Up:
        m_mouseHeld = 0;
        if (m_dragging) {
            m_dragging = false;
            m_paused = m_dragPaused;
        }
        return false;
    case Mouse::Wheel:
        if (!AnyTaken()) {
            m_paused = true;
            int &count = wheel < 0 ? m_pendingRun : m_pendingBack;
            count = std::min(count + std::abs(wheel), 10);
        }
        return false;
    case Mouse::Down: break;
    }
    Click click = Under(m_mouseX, m_mouseY);
    if (click == Click::None && !AnyTaken()) {
        click = Click::Play; // (the picture)
    }
    uint32_t act = 0;
    switch (click) {
    case Click::None: break;
    case Click::Timeline:
        m_dragging = true;
        m_dragPaused = m_paused;
        m_dragTo = m_dragAt = TimeAt(m_mouseX);
        m_paused = true;
        break;
    case Click::Previous: act = kPrevious; break;
    case Click::Back: act = kBack; break;
    case Click::Play: act = kPlay; break;
    case Click::On: act = kOn; break;
    case Click::Next: act = kNext; break;
    case Click::Slow: act = kSlow; break;
    case Click::Loop: act = kLoop; break;
    case Click::Faster: // (the mouse has one button: on, for the bar's rewind and fast, until clicked again)
        m_fasterOn = !m_fasterOn;
        break;
    case Click::Boxes: act = kBoxes; break;
    case Click::Inputs: act = kInputs; break;
    case Click::Data: act = kData; break;
    // (a side taken with the mouse is played with the first player's controls)
    case Click::Take1: Take(0, 0); break;
    case Click::Take2: Take(1, 0); break;
    case Click::StopPlaying: Watch(); break;
    case Click::Retry: Retry(); break;
    case Click::Menu: return true;
    }
    m_mousePressed |= act; // (pressed and let go between two ticks, it is still a press)
    m_mouseHeld = act;
    return false;
}

} // namespace port
