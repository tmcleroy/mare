// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp.
//
// A copy of frontend/log_later.h.
// The output's lines written off the game's thread. What the port writes now and then in play (the host's time each
// minute, frontend/host_time.h; online play's report every ten seconds, frontend/netplay.cpp) goes to logs/game.log, or to a
// pipe the system's log reads: a write there can wait on the disk or the reader (issue #18: a frame of 40 to 70 ms
// once a run on a Steam Deck), and the frame would wait with it. LogLater hands the line, made already, to a thread
// of its own that writes it and flushes; the lines are the same and in the order given. LogFlush waits until all
// given are written (the end of a run, before the lines written straight after it).
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

namespace port {

class LogWriter {
public:
    static LogWriter &Get() {
        static LogWriter writer;
        return writer;
    }
    void Later(FILE *to, std::string line) {
        std::lock_guard<std::mutex> hold(m_mutex);
        if (!m_thread.joinable()) {
            m_thread = std::thread([this] { Run(); });
        }
        m_lines.emplace_back(to, std::move(line));
        waiting++;
        m_wake.notify_one();
    }
    void Flush() {
        std::unique_lock<std::mutex> hold(m_mutex);
        m_done.wait(hold, [this] { return m_lines.empty() && !m_writing; });
    }
    static inline std::atomic<int> waiting{0}; // lines given and not written yet
    ~LogWriter() {
        {
            std::lock_guard<std::mutex> hold(m_mutex);
            m_stop = true;
            m_wake.notify_one();
        }
        if (m_thread.joinable()) {
            m_thread.join(); // (what was given still written first)
        }
    }

private:
    void Run() {
        std::unique_lock<std::mutex> hold(m_mutex);
        for (;;) {
            m_wake.wait(hold, [this] { return m_stop || !m_lines.empty(); });
            if (m_lines.empty()) {
                return; // (stopping, all written)
            }
            std::pair<FILE *, std::string> line = std::move(m_lines.front());
            m_lines.pop_front();
            m_writing = true;
            hold.unlock();
            fputs(line.second.c_str(), line.first);
            fflush(line.first);
            waiting--;
            hold.lock();
            m_writing = false;
            if (m_lines.empty()) {
                m_done.notify_all();
            }
        }
    }
    std::mutex m_mutex;
    std::condition_variable m_wake, m_done;
    std::deque<std::pair<FILE *, std::string>> m_lines;
    bool m_writing = false, m_stop = false;
    std::thread m_thread;
};

// A line (with its \n) to `to`, written by the log's thread
inline void LogLater(FILE *to, std::string line) {
    LogWriter::Get().Later(to, std::move(line));
}

// The same, as fprintf makes it: for a line written while a game runs. On Windows one write to the log was measured at 25 to
// 50 ms (27 December 2026, an i7-7700K), so a line written straight away is a frame shown late
#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 2, 3)))
#endif
inline void LogLine(FILE *to, const char *format, ...) {
    char text[2048];
    va_list args;
    va_start(args, format);
    const int size = vsnprintf(text, sizeof text, format, args);
    va_end(args);
    if (size >= static_cast<int>(sizeof text)) {
        text[sizeof text - 2] = '\n'; // (cut: no line of ours is that long)
    }
    if (size > 0) {
        LogLater(to, text);
    }
}

// Until every line given to LogLater is written
inline void LogFlush() {
    LogWriter::Get().Flush();
}

// For a crash: the lines still waiting get up to half a second to be written, before the program ends. No lock is taken (the
// crash may be in the thread that holds it): only the count is looked at
inline void LogWaitInCrash() {
    for (int i = 0; i < 500 && LogWriter::waiting > 0; i++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

} // namespace port
