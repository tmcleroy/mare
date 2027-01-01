// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// One piece of work done on a thread beside the caller's: Start gives it, Wait returns when it is done. The thread is
// made the first time and kept. What the work reads and writes is the caller's to leave alone until Wait
#pragma once

#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>

namespace naomicomp {

class Beside {
public:
    Beside() = default;
    Beside(const Beside &) = delete;
    Beside &operator=(const Beside &) = delete;
    ~Beside() {
        if (m_thread.joinable()) {
            {
                std::lock_guard lock(m_mutex);
                m_over = true;
            }
            m_changed.notify_all();
            m_thread.join();
        }
    }
    void Start(std::function<void()> work) {
        {
            std::lock_guard lock(m_mutex);
            m_work = std::move(work);
            m_busy = true;
        }
        if (!m_thread.joinable()) {
            m_thread = std::thread([this] { Run(); });
        }
        m_changed.notify_all();
    }
    void Wait() {
        std::unique_lock lock(m_mutex);
        m_changed.wait(lock, [this] { return !m_busy; });
    }

private:
    void Run() {
        std::unique_lock lock(m_mutex);
        while (true) {
            m_changed.wait(lock, [this] { return m_busy || m_over; });
            if (!m_busy) {
                return;
            }
            lock.unlock();
            m_work();
            lock.lock();
            m_busy = false;
            m_changed.notify_all();
        }
    }
    std::thread m_thread;
    std::mutex m_mutex;
    std::condition_variable m_changed;
    std::function<void()> m_work;
    bool m_busy = false, m_over = false;
};

} // namespace naomicomp
