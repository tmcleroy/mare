// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// The sound chip on a thread of its own (naomi.cpp: Naomi::RunAica, SyncAica). A header with the chip left open, so
// tests/sound_beside_test.cpp can hand it back and on many thousand times a second with one that only counts.
#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <thread>
#ifdef __APPLE__
#include <pthread/qos.h>
#endif

namespace naomicomp {

// On a thread beside the game's: the AICA run up to `target` (in samples) whenever it is behind it. Whoever holds
// `owner` runs it (the thread, or the game's thread when it needs it there and the thread is not at it); `done` is how
// far it has run.
template <class Chip>
struct SoundBesideOf {
    Chip &aica;
    std::atomic<uint64_t> target{0}, done{0};
    std::atomic<int> owner{0}; // (0 nobody, 1 the thread, 2 the game's thread)
    std::atomic<uint32_t> bell{0};
    std::atomic<bool> asleep{false}, over{false}, wanted{false};
    static constexpr uint64_t kPiece = 4;
    // (how many looks before it sleeps: some hundreds of microseconds. NAOMICOMP_SOUND_SPIN=n, to compare: the board is the same
    // with any number)
    const unsigned spin = getenv("NAOMICOMP_SOUND_SPIN") ? static_cast<unsigned>(atoi(getenv("NAOMICOMP_SOUND_SPIN"))) : 20000;
    std::thread thread;
    uint64_t waits = 0, here = 0, syncs = 0, behind = 0, waitedNs = 0; // (NAOMICOMP_SOUND_STATS)

    explicit SoundBesideOf(Chip &a) : aica(a) {
        target = done = uint64_t{aica.samples};
        thread = std::thread([this] {
#ifdef __APPLE__
            pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0); // (not an efficiency core: the game waits on it)
#endif
            Loop();
        });
    }
    ~SoundBesideOf() {
        over.store(true);
        bell.fetch_add(1);
        bell.notify_one();
        thread.join();
        if (getenv("NAOMICOMP_SOUND_STATS")) {
            fprintf(stderr, "sound beside: %llu waits for it (%llu samples behind, %.1f ms), %llu times run here, of %llu\n", static_cast<unsigned long long>(waits),
                    static_cast<unsigned long long>(behind), waitedNs / 1e6, static_cast<unsigned long long>(here), static_cast<unsigned long long>(syncs));
        }
    }
    static void Pause() {
#if defined(__x86_64__) || defined(__i386__)
        __builtin_ia32_pause();
#elif defined(__aarch64__)
        __asm__ volatile("yield");
#endif
    }
    void Loop() {
        unsigned idle = 0;
        while (!over.load(std::memory_order_acquire)) {
            if (target.load(std::memory_order_acquire) <= done.load(std::memory_order_relaxed)) {
                if (++idle < spin) { // (between frames it sleeps, within one it waits here)
                    Pause();
                    continue;
                }
                const uint32_t rung = bell.load(std::memory_order_acquire);
                asleep.store(true);
                if (target.load() <= done.load(std::memory_order_relaxed) && !over.load()) {
                    bell.wait(rung);
                }
                asleep.store(false, std::memory_order_relaxed);
                idle = 0;
                continue;
            }
            int nobody = 0;
            if (!owner.compare_exchange_strong(nobody, 1, std::memory_order_acquire)) {
                Pause();
                continue;
            }
            // (a few samples at a time: the game's thread, wanting the AICA, takes what is left)
            for (uint64_t t; !wanted.load(std::memory_order_relaxed) && (t = target.load(std::memory_order_acquire)) > done.load(std::memory_order_relaxed);) {
                t = std::min(t, done.load(std::memory_order_relaxed) + kPiece);
                aica.Run(t);
                done.store(t, std::memory_order_release);
            }
            owner.store(0, std::memory_order_release);
            idle = 0;
        }
    }
    // (the game's thread)
    void Post(uint64_t t) {
        target.store(t, std::memory_order_release);
        if (asleep.load()) {
            bell.fetch_add(1, std::memory_order_release);
            bell.notify_one();
        }
    }
    void Sync() {
        const uint64_t t = target.load(std::memory_order_relaxed);
        syncs++;
        if (done.load(std::memory_order_acquire) >= t) {
            return;
        }
        int nobody = 0;
        if (owner.compare_exchange_strong(nobody, 2, std::memory_order_acquire)) {
            if (done.load(std::memory_order_relaxed) < t) {
                here++;
                aica.Run(t);
                done.store(t, std::memory_order_relaxed);
            }
            owner.store(0, std::memory_order_release);
            return;
        }
        // (the thread at it: it stops at the end of its piece, and the rest is run here)
        waits++;
        behind += t - done.load();
        const auto from = std::chrono::steady_clock::now();
        wanted.store(true, std::memory_order_relaxed);
        for (;;) {
            if (done.load(std::memory_order_acquire) >= t) {
                break;
            }
            nobody = 0;
            if (owner.compare_exchange_weak(nobody, 2, std::memory_order_acquire)) {
                if (done.load(std::memory_order_relaxed) < t) {
                    here++;
                    aica.Run(t);
                    done.store(t, std::memory_order_relaxed);
                }
                owner.store(0, std::memory_order_release);
                break;
            }
            Pause();
        }
        wanted.store(false, std::memory_order_relaxed);
        waitedNs += std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - from).count();
    }
    // (after the AICA was set some other way: a state, a reset)
    void Restart() {
        const uint64_t now = aica.samples;
        if (now >= done.load(std::memory_order_relaxed)) {
            done.store(now); // (run on by the game's thread: `done` first, so the thread never sees a target past it)
            target.store(now);
            return;
        }
        // (back to an earlier moment: with `done` lowered before the target, or the thread between its looks at the two, it saw samples to
        // run that the board had not come to, and ran up to a piece of them: the sound chip ahead of the board, and those samples unheard)
        for (int nobody = 0; !owner.compare_exchange_weak(nobody, 2, std::memory_order_acquire); nobody = 0) {
            Pause();
        }
        target.store(now, std::memory_order_relaxed);
        done.store(now, std::memory_order_relaxed);
        owner.store(0, std::memory_order_release);
    }
};

} // namespace naomicomp
