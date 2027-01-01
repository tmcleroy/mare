// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// frontend/perf_log.h: which frames a summary holds, when one closes, and how the time is split. With an argument, only the log itself
// (tools/perf_table.py is checked with it)
#include "../frontend/perf_log.h"

#include <cstring>
#include <thread>

namespace {
std::vector<std::string> lines;
int failed = 0;
void Expect(const char *what, bool is) {
    if (!is) {
        printf("FAILED: %s\n", what);
        failed++;
    }
}
bool Has(const std::string &line, const char *words) { return line.find(words) != std::string::npos; }
void Play(port::PerfLog &log, int frames, double ms, int each = 0, double late = 0) {
    for (int i = 1; i <= frames; i++) {
        log.Begin();
        log.Frame(static_cast<uint64_t>((each && i % each == 0 ? late : ms) * 1e6), 0);
    }
}
} // namespace

int main(int count, char **) {
    constexpr double kFrame = 1000.0 / 60;
    const auto write = [](const std::string &line) { lines.push_back(line); };
    {
        port::PerfLog log(kFrame, write);
        log.Options({1, 0}, [] { return std::string("Run-ahead=Off; Rewind=Off"); });
        Play(log, 30 + 1200, 8);
        Expect("20 seconds: the options, then a summary", lines.size() == 2 && lines[0] == "options: Run-ahead=Off; Rewind=Off\n" && Has(lines[1], "host: 1200 frames in 20 s"));
        Play(log, 1200, 8, 60, 17);
        Expect("the same options are not said again; one frame in sixty late: 60 a minute", lines.size() == 3 && Has(lines[2], "20 over it, 60 a minute"));
        Play(log, 300, 8);
        log.Options({2, 0}, [] { return std::string("Run-ahead=1 frame; Rewind=Off"); });
        Expect("a change closes the summary", lines.size() == 4 && Has(lines[3], "host: 300 frames in 5 s"));
        for (int i = 3; i < 50; i++) { // (gone through in the menu)
            log.Options({i, 0}, [] { return std::string("Run-ahead=?"); });
            log.Away();
        }
        log.Options({2, 1}, [] { return std::string("Run-ahead=1 frame; Rewind=On"); });
        Play(log, 30, 40);
        Play(log, 60, 9);
        log.Report(true);
        Expect("choices gone through write nothing, and the first frames after a change do not count",
               lines.size() == 6 && lines[4] == "options: Run-ahead=1 frame; Rewind=On\n" && Has(lines[5], "host: 60 frames in 1 s") && Has(lines[5], " 0 over it"));
        log.Report(true);
        Expect("nothing counted, nothing written", lines.size() == 6);
    }
    if (count > 1) {
        for (const std::string &line : lines) {
            fputs(line.c_str(), stdout);
        }
        return failed != 0;
    }
    { // (a part inside another, and one measured elsewhere)
        lines.clear();
        port::PerfLog log(kFrame, write);
        uint64_t larger = 0;
        log.inside = [&] { log.Move(port::PerfLog::kLarger, std::exchange(larger, 0)); };
        log.Options({0}, [] { return std::string("x"); });
        const auto wait = [](int ms) {
            const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
            while (std::chrono::steady_clock::now() < until) {
            }
        };
        for (int i = 0; i < 40; i++) {
            const auto from = std::chrono::steady_clock::now();
            log.Begin();
            {
                const auto board = log.In(port::PerfLog::kBoard);
                wait(4);
                larger = 1'000'000;
                const auto look = log.In(port::PerfLog::kReadout);
                wait(2);
            }
            wait(1);
            log.Frame(static_cast<uint64_t>((std::chrono::steady_clock::now() - from).count()), 0);
        }
        log.Report(true);
        double all = 0, part[7] = {};
        const char *at = strstr(lines.back().c_str(), "at the mean");
        const int read = at ? sscanf(at, "at the mean %lf: board %lf, larger picture %lf, frames ahead %lf, sooner picture %lf, lag readout %lf, rewind %lf, rest %lf", &all, part, part + 1,
                                     part + 2, part + 3, part + 4, part + 5, part + 6)
                            : 0;
        // (a busy machine makes any part longer, never shorter)
        Expect("each part has its own time", read == 8 && part[0] >= 2.9 && part[1] > 0.9 && part[1] < 1.1 && part[2] == 0 && part[3] == 0 && part[4] >= 1.9 && part[5] == 0 && part[6] >= 0.9);
        Expect("and together they are the frame's", read == 8 && std::abs(all - part[0] - part[1] - part[4] - part[6]) < 0.3);
    }
    { // (days of play)
        lines.clear();
        port::PerfLog log(kFrame, write);
        for (int i = 0; i < 3000; i++) {
            log.Options({i}, [] { return std::string("x"); });
            Play(log, 40, 8);
        }
        const size_t most = lines.size();
        Expect("the log is bounded", most <= port::PerfLog::kMostLines + 2);
        log.Report(true);
        Expect("but for the last summary", lines.size() > most && Has(lines.back(), "host: 10 frames"));
    }
    printf(failed ? "perf_log_test: %d failed\n" : "perf_log_test: ok\n", failed);
    return failed != 0;
}
