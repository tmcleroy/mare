// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// The program's own code read into memory as it starts. The system reads a piece of a program from the disk only when it
// first runs, and a translated game is 40 to 170 MB of code, much of it first run in the middle of play. Where the file is no
// longer in memory, each such piece is a wait for the disk, in a frame: beside something that writes hard (a build, a big
// copy), 450 of them in a minute of play and frames of up to 4 seconds (Radiant Silvergun on a Steam Machine, 29 December
// 2026). A thread of the lowest priority has them all read in instead, from the very start; nothing waits for it, and nothing is
// held in memory by force. Only this program's code and constants, no library's and no game's files. Linux alone.
#pragma once

#if defined(__linux__) && !defined(__ANDROID__)

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <fcntl.h>
#include <link.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace port {

struct ProgramPart {
    uintptr_t at = 0;  // in memory, from a page's start
    size_t size = 0;
    uint64_t file = 0; // where it is in the program's file
};

// The parts of this program that are read and never written
inline std::vector<ProgramPart> ProgramParts() {
    std::vector<ProgramPart> parts;
    dl_iterate_phdr([](dl_phdr_info *info, size_t, void *to) {
        const uintptr_t page = static_cast<uintptr_t>(sysconf(_SC_PAGESIZE));
        for (int i = 0; i < info->dlpi_phnum; i++) {
            const auto &h = info->dlpi_phdr[i];
            if (h.p_type == PT_LOAD && !(h.p_flags & PF_W) && h.p_filesz) {
                const uintptr_t from = info->dlpi_addr + h.p_vaddr, first = from / page * page;
                static_cast<std::vector<ProgramPart> *>(to)->push_back({first, static_cast<size_t>(from - first + h.p_filesz), h.p_offset - (from - first)});
            }
        }
        return 1; // (the first is the program itself: no more)
    }, &parts);
    return parts;
}

inline void WarmProgram() {
    std::thread([] {
        const auto from = std::chrono::steady_clock::now();
        setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), 19); // (this thread's alone, on Linux)
        constexpr int kPopulateRead = 22;       // (MADV_POPULATE_READ, Linux 5.14: older headers have no name for it)
        constexpr size_t kPiece = size_t{1} << 20; // (a piece at a time: what else changes the program's memory waits for one)
        size_t bytes = 0;
        int file = -1;
        std::vector<char> room;
        for (const ProgramPart &part : ProgramParts()) {
            for (size_t at = 0; at < part.size; at += kPiece) {
                const size_t size = std::min(kPiece, part.size - at);
                if (file < 0 && madvise(reinterpret_cast<void *>(part.at + at), size, kPopulateRead) != 0) {
                    file = open("/proc/self/exe", O_RDONLY | O_CLOEXEC); // (not there: the file read through, which keeps it in memory too)
                    if (file < 0) {
                        return;
                    }
                    room.resize(kPiece);
                }
                if (file >= 0 && pread(file, room.data(), size, static_cast<off_t>(part.file + at)) < 0) {
                    close(file);
                    return;
                }
                bytes += size;
            }
        }
        if (file >= 0) {
            close(file);
        }
        rusage used{};
        getrusage(RUSAGE_THREAD, &used);
        fprintf(stderr, "program: its %.0f MB of code in memory after %.0f ms, %.0f MB of it from the disk\n", static_cast<double>(bytes) / 1e6,
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count(), static_cast<double>(used.ru_inblock) * 512 / 1e6);
    }).detach();
}

} // namespace port

#else

namespace port {
inline void WarmProgram() {}
} // namespace port

#endif
