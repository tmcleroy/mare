// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// What this machine's time a frame goes to, in game.log, for every board (NAOMI's program too): an "options:" line with the options that
// cost time, then "host:" lines of 20 seconds of play each under them. When such an option changes, by the player or because it gave way,
// the summary closes and the next belongs to the new options. tools/perf_table.py makes a table of a log.
//
// Only frames at the board's pace are counted: not the menu, a stop, a rewind, fast forward or the way to the title (Away), nor the
// kSettle frames after one of those or a change, which make pictures and buffers anew. An options line is written with its first
// frame, so going through choices in the menu writes nothing. After kMostLines (over 20 hours) nothing more is, but the last.
//
// The time is split by what the port is doing (In): each part's own, without what runs inside it. What is none of them is the rest: the
// readouts, sound, giving the picture to the graphics card.
#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace port {

class PerfLog {
public:
    // The game's own frame (with a rollback's); the larger picture; run-ahead's frames, their states with them; the picture had sooner (One
    // frame less, Draw at once); the lag readout's looks; the moments rewind keeps (NAOMI's)
    enum Part { kBoard, kLarger, kAhead, kSooner, kReadout, kRewind, kRest, kParts };
    static constexpr double kEveryMs = 20000;
    static constexpr int kSettle = 30, kMostLines = 4000;

    PerfLog(double frameMs, void (*write)(const std::string &))
        : m_frameMs(frameMs), m_write(write) {}

    // The time until the end of the scope is this part's, but for what a part inside it takes
    class Scope {
    public:
        Scope(PerfLog &log, Part part)
            : m_log(log), m_was(log.To(part)) {}
        ~Scope() { m_log.To(m_was); }
        Scope(const Scope &) = delete;
        Scope &operator=(const Scope &) = delete;

    private:
        PerfLog &m_log;
        Part m_was;
    };
    Part Under() const { return m_part; }
    [[nodiscard]] Scope In(Part part) { return {*this, part}; }
    // Time measured elsewhere, inside the part under way: that one's instead
    void Move(Part part, uint64_t ns) {
        m_parts[part] += static_cast<int64_t>(ns);
        m_parts[m_part] -= static_cast<int64_t>(ns);
    }
    // A frame begins (what was done since the last one is none's)
    void Begin() {
        std::fill(m_parts, m_parts + kParts, 0);
        m_part = kRest;
        m_since = Now();
    }
    // The options now, `key` anything that changes with them (compared every frame) and `words` their line
    template <class Words>
    void Options(const std::vector<int> &key, Words &&words) {
        if (key != m_key || m_options.empty()) {
            Report();
            m_key = key;
            m_options = words();
            m_told = false;
            m_settle = kSettle;
        }
    }
    void Away() { m_settle = kSettle; }
    // What of this frame has gone to a part until now, in ms (MARE_PART_LOG)
    double PartMs(Part part) {
        To(m_part);
        return static_cast<double>(m_parts[part]) / 1e6;
    }
    // A frame shown at the board's pace: its work, and its wait for the display beside it
    void Frame(uint64_t ns, uint64_t waitedNs) {
        To(m_part);
        if (m_settle > 0) {
            m_settle--;
            return;
        }
        const double ms = static_cast<double>(ns) / 1e6;
        double parts = 0;
        for (int i = 0; i < kRest; i++) {
            const double part = std::max(0.0, static_cast<double>(m_parts[i]) / 1e6);
            m_sums[i] += part;
            parts += part;
        }
        m_sums[kRest] += std::max(0.0, ms - parts);
        m_times.push_back(static_cast<float>(ms));
        m_waits.push_back(static_cast<float>(static_cast<double>(waitedNs) / 1e6));
        m_over += ms > m_frameMs;
        m_playedMs += std::max(m_frameMs, ms);
        if (m_playedMs >= kEveryMs) {
            Report();
        }
    }
    // What was counted since the last line (at the end too: `last` is written however many there were)
    void Report(bool last = false) {
        if (m_times.empty()) {
            return;
        }
        const size_t n = m_times.size();
        if (m_lines < kMostLines || last) {
            if (!std::exchange(m_told, true)) {
                Write("options: " + m_options + "\n");
            }
            std::sort(m_times.begin(), m_times.end());
            std::sort(m_waits.begin(), m_waits.end());
            const auto at95 = std::min(n - 1, n * 95 / 100);
            double mean = 0;
            for (const double sum : m_sums) {
                mean += sum / static_cast<double>(n);
            }
            const auto part = [&](Part p) { return m_sums[p] / static_cast<double>(n); };
            char line[512];
            snprintf(line, sizeof line,
                     "host: %zu frames in %.0f s: the port's time a frame %.1f ms median, %.1f p95, %.1f most (the board's frame: %.1f ms; %d over it, "
                     "%.0f a minute); at the mean %.1f: board %.1f, larger picture %.1f, frames ahead %.1f, sooner picture %.1f, lag readout %.1f, rewind %.1f, rest %.1f; "
                     "and its waits for the display: %.1f median, %.1f p95, %.1f most\n",
                     n, m_playedMs / 1000, m_times[n / 2], m_times[at95], m_times[n - 1], m_frameMs, m_over, m_over * 60000 / m_playedMs, mean, part(kBoard),
                     part(kLarger), part(kAhead), part(kSooner), part(kReadout), part(kRewind), part(kRest), m_waits[n / 2], m_waits[at95], m_waits[n - 1]);
            Write(line);
            if (m_lines >= kMostLines && !last) {
                m_write("host: no more of these lines until the end\n");
            }
        }
        m_times.clear();
        m_waits.clear();
        std::fill(m_sums, m_sums + kParts, 0.0);
        m_playedMs = 0;
        m_over = 0;
    }

    // Asked before the part under way changes: it Moves what was measured elsewhere since it was asked last
    std::function<void()> inside;

private:
    static int64_t Now() {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    Part To(Part part) {
        if (inside) {
            inside();
        }
        const int64_t now = Now();
        m_parts[m_part] += now - m_since;
        m_since = now;
        return std::exchange(m_part, part);
    }
    void Write(const std::string &line) {
        m_lines++;
        m_write(line);
    }

    double m_frameMs;
    void (*m_write)(const std::string &);
    std::vector<int> m_key;
    std::string m_options;
    bool m_told = false;
    int m_settle = kSettle, m_lines = 0, m_over = 0;
    Part m_part = kRest;
    int64_t m_since = 0;
    int64_t m_parts[kParts] = {}; // (this frame's, ns)
    double m_sums[kParts] = {};   // (since the last line, ms)
    std::vector<float> m_times, m_waits;
    double m_playedMs = 0;
};

// The options line's words, "Title=choice; ...", of those of `names` the game has (`list` its features, `chosen` their choices)
template <class List, class Names>
std::string PerfWords(const List &list, const std::vector<int> &chosen, const Names &names) {
    std::string words;
    for (const char *name : names) {
        for (size_t i = 0; i < list.size() && i < chosen.size(); i++) {
            const auto &f = list[i];
            if (std::string(f.name) == name) {
                const auto at = static_cast<size_t>(std::max(0, chosen[i]));
                words += (words.empty() ? "" : "; ") + std::string(f.title) + "=" + (at < f.choices.size() ? std::string(f.choices[at]) : at ? "On" : "Off");
            }
        }
    }
    return words;
}

} // namespace port
