// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// The player's saves (EEPROM, card, score table, bests) written off the game's thread. The port looks at them every five
// seconds in play, and one that has changed is written beside its place and then put there. Putting a file over another
// waits for the disk (ext4 writes the new one out first), 15 ms on a quiet Steam Machine and far more beside something that
// writes, and the frame waited with it. The game's thread now only hands the bytes over. Of several for one file the newest
// is written, and nothing is when the file has these bytes already. OnDisk says whether it does: what has changed counts as
// saved only when a look finds that, so a write that failed (a full disk) is tried again at the next look. What is given is
// always written: at the end of the run too (Flush, or the destructor).
#pragma once

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace port {

class SaveWriter {
public:
    using Bytes = std::vector<uint8_t>;
    // (`write` puts a whole file in its place, over the one there, or says it could not: called on the writer's thread)
    explicit SaveWriter(std::function<bool(const std::string &path, const Bytes &data)> write) : m_write(std::move(write)) {}
    SaveWriter(const SaveWriter &) = delete;
    SaveWriter &operator=(const SaveWriter &) = delete;

    // What the file has, as the port read it at the start
    void Read(const std::string &path, Bytes data) {
        std::lock_guard<std::mutex> hold(m_mutex);
        m_disk[path] = std::move(data);
    }
    // These bytes are the file's now, as far as it is known
    bool OnDisk(const std::string &path, const Bytes &data) {
        std::lock_guard<std::mutex> hold(m_mutex);
        return !Coming(path) && Has(path, data);
    }
    // The file's new bytes, written soon
    void Keep(const std::string &path, Bytes data) {
        std::lock_guard<std::mutex> hold(m_mutex);
        for (auto &[at, waiting] : m_waiting) {
            if (at == path) {
                waiting = std::move(data);
                return;
            }
        }
        if (m_writing && m_writingPath == path ? m_writingData == data : Has(path, data)) {
            return;
        }
        if (!m_thread.joinable()) {
            m_thread = std::thread([this] { Run(); });
        }
        m_waiting.emplace_back(path, std::move(data));
        m_wake.notify_one();
    }
    // Until all that was given is written, or could not be
    void Flush() {
        std::unique_lock<std::mutex> hold(m_mutex);
        m_done.wait(hold, [this] { return m_waiting.empty() && !m_writing; });
    }
    ~SaveWriter() {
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
    bool Has(const std::string &path, const Bytes &data) const {
        const auto it = m_disk.find(path);
        return it != m_disk.end() && it->second == data;
    }
    bool Coming(const std::string &path) const {
        for (const auto &[at, waiting] : m_waiting) {
            if (at == path) {
                return true;
            }
        }
        return m_writing && m_writingPath == path;
    }
    void Run() {
        std::unique_lock<std::mutex> hold(m_mutex);
        for (;;) {
            m_wake.wait(hold, [this] { return m_stop || !m_waiting.empty(); });
            if (m_waiting.empty()) {
                return; // (stopping, all written)
            }
            m_writingPath = std::move(m_waiting.front().first);
            m_writingData = std::move(m_waiting.front().second);
            m_waiting.pop_front();
            m_writing = true;
            hold.unlock();
            const bool wrote = m_write(m_writingPath, m_writingData); // (only read while m_writing)
            hold.lock();
            if (wrote) {
                m_disk[m_writingPath] = std::move(m_writingData);
            }
            m_writing = false;
            m_writingData.clear();
            m_done.notify_all();
        }
    }
    const std::function<bool(const std::string &, const Bytes &)> m_write;
    std::mutex m_mutex;
    std::condition_variable m_wake, m_done;
    std::deque<std::pair<std::string, Bytes>> m_waiting; // (one a file at most)
    std::map<std::string, Bytes> m_disk;                 // (what each file has, once read or written)
    std::string m_writingPath;                           // (the one being written, while m_writing)
    Bytes m_writingData;
    bool m_writing = false, m_stop = false;
    std::thread m_thread;
};

} // namespace port
