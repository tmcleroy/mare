// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The saves' writer (frontend/save_writer.h): the game's thread never waits for the disk, the newest bytes win, a write that
// fails is known, nothing is written twice, and all that was given is written at the end.
#include "../frontend/save_writer.h"

#include <atomic>
#include <chrono>
#include <cstdio>

int main() {
    using Bytes = port::SaveWriter::Bytes;
    int failed = 0;
    const auto check = [&](bool good, const char *what) {
        printf("  %s   %s\n", good ? "ok" : "FAILED", what);
        failed += !good;
    };
    std::atomic<int> writes{0};
    std::atomic<bool> full{false};
    std::map<std::string, Bytes> disk; // (read only after Flush)
    const auto slow = [&](const std::string &path, const Bytes &data) {
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
        writes++;
        if (full) {
            return false;
        }
        disk[path] = data;
        return true;
    };
    {
        port::SaveWriter w(slow);
        w.Read("a", {1});
        check(w.OnDisk("a", {1}) && !w.OnDisk("a", {2}) && !w.OnDisk("b", {}), "what was read is on the disk, nothing else");
        w.Keep("a", {1});
        w.Flush();
        check(writes == 0, "the bytes that are there already: not written");
        const auto from = std::chrono::steady_clock::now();
        for (uint8_t i = 2; i < 200; i++) {
            w.Keep("a", {i});
        }
        w.Keep("b", {7});
        const bool early = w.OnDisk("a", {199});
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
        check(ms < 30, "giving 199 does not wait for the disk");
        check(!early, "not on the disk before it is");
        w.Flush();
        check(disk["a"] == Bytes{199} && disk["b"] == Bytes{7} && writes <= 3, "the newest is written, those before it are not");
        check(w.OnDisk("a", {199}) && w.OnDisk("b", {7}), "and known to be there");
        // (given one, then the one before it again while the first is being written: the last given wins)
        w.Keep("a", {5});
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        w.Keep("a", {199});
        w.Flush();
        check(disk["a"] == Bytes{199} && w.OnDisk("a", {199}), "back to what it was while the other was being written");
        full = true;
        w.Keep("a", {9});
        w.Flush();
        check(!w.OnDisk("a", {9}) && w.OnDisk("a", {199}), "a write that failed: not taken as done");
        full = false;
        w.Keep("a", {9});
        w.Flush();
        check(w.OnDisk("a", {9}) && disk["a"] == Bytes{9}, "given again, written");
        w.Keep("a", {10});
        w.Keep("b", {11});
    }
    check(disk["a"] == Bytes{10} && disk["b"] == Bytes{11}, "all that was given is written at the end");
    printf(failed ? "%d FAILED\n" : "save writer: all passed\n", failed);
    return failed != 0;
}
