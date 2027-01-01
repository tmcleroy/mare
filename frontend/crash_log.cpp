// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp; after cps2recomp's frontend/main.cpp.
//
// A crash leaves its log (crash_log.h). In a file of its own: windows.h's macros are kept out of frontend/main.cpp.
#include "crash_log.h"
#include "log_later.h"

#include <csignal>
#include <cstdio>
#include <cstdlib>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstring>

namespace {

// (an address as the program or library it is in, and how far into it: the same build's unstripped program
// turns that into a function: tools/release/crash_where.sh)
void SayWhere(DWORD64 address) {
    HMODULE module = nullptr;
    char path[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(address), &module) &&
        module) {
        GetModuleFileNameA(module, path, sizeof path);
    }
    const char *name = strrchr(path, '\\');
    fprintf(stderr, "  %016llx  %s+0x%llx\n", static_cast<unsigned long long>(address), name ? name + 1 : path,
            static_cast<unsigned long long>(module ? address - reinterpret_cast<DWORD64>(module) : 0));
}

// A crash (a bad memory access and the like): where it happened and the calls that led there, into the log, then
// Windows ends the program as before (the launcher shows its code)
LONG WINAPI SayCrash(EXCEPTION_POINTERS *e) {
    port::LogWaitInCrash(); // (what the game said before it: frontend/log_later.h)
    const EXCEPTION_RECORD *r = e->ExceptionRecord;
    char program[MAX_PATH] = "the game";
    if (GetModuleFileNameA(nullptr, program, sizeof program) == 0) {
        strcpy(program, "the game");
    }
    const char *name = strrchr(program, '\\');
    fprintf(stderr, "\n%s crashed: exception %08lX at %p", name ? name + 1 : program, r->ExceptionCode,
            r->ExceptionAddress);
    if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2) {
        const ULONG_PTR how = r->ExceptionInformation[0];
        fprintf(stderr, " (%s %p)", how == 0 ? "reading" : how == 1 ? "writing" : "executing",
                reinterpret_cast<void *>(r->ExceptionInformation[1]));
    }
    fprintf(stderr, ", thread %lu\ncalls, the crash first:\n", GetCurrentThreadId());
#if defined(_M_X64) || defined(__x86_64__)
    CONTEXT c = *e->ContextRecord;
    for (int i = 0; i < 40 && c.Rip; i++) {
        SayWhere(c.Rip);
        DWORD64 base = 0;
        RUNTIME_FUNCTION *f = RtlLookupFunctionEntry(c.Rip, &base, nullptr);
        if (!f) { // (a leaf function: its return address is on top of the stack)
            c.Rip = *reinterpret_cast<DWORD64 *>(c.Rsp);
            c.Rsp += 8;
            continue;
        }
        void *handler = nullptr;
        DWORD64 frame = 0;
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, f, &c, &handler, &frame, nullptr);
    }
#else
    SayWhere(reinterpret_cast<DWORD64>(r->ExceptionAddress));
#endif
    fflush(stderr);
    return EXCEPTION_CONTINUE_SEARCH;
}

} // namespace
#endif

namespace {

// Any other end (abort; on macOS and Linux every crash): the lines waiting are written, then it ends as it would have
void WaitAndEnd(int signal) {
    port::LogWaitInCrash();
#ifdef _WIN32
    (void)signal; // (abort goes on by itself)
#else
    struct sigaction usual {};
    usual.sa_handler = SIG_DFL;
    sigaction(signal, &usual, nullptr); // (returning runs into the crash again, now without this)
    if (signal == SIGABRT) {
        raise(signal);
    }
#endif
}

} // namespace

namespace port {

void KeepLogOnCrash() {
#ifdef _WIN32
    setvbuf(stdout, nullptr, _IONBF, 0);
    setvbuf(stderr, nullptr, _IONBF, 0);
    SetUnhandledExceptionFilter(SayCrash);
    std::signal(SIGABRT, WaitAndEnd);
#else
    setvbuf(stdout, nullptr, _IOLBF, 0);
    setvbuf(stderr, nullptr, _IONBF, 0);
    for (const int signal : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT}) {
        struct sigaction now {};
        if (sigaction(signal, nullptr, &now) == 0 && now.sa_handler == SIG_DFL) { // (Android's own, a sanitizer's: left)
            struct sigaction ours {};
            ours.sa_handler = WaitAndEnd;
            sigaction(signal, &ours, nullptr);
        }
    }
#endif
}

void TestCrashAt(unsigned long long frame) {
    static const unsigned long long at = [] {
        const char *v = std::getenv("SPELUNKOMP_TEST_CRASH_AT_FRAME");
        return v && *v ? std::strtoull(v, nullptr, 0) : 0ull;
    }();
    if (at && frame == at) {
        fprintf(stderr, "SPELUNKOMP_TEST_CRASH_AT_FRAME: crashing on purpose after frame %llu\n", frame);
        for (int i = 1; i <= 50; i++) { // (all of them must be in the log)
            LogLine(stderr, "crash test: line %d of 50 waiting\n", i);
        }
        if (std::getenv("SPELUNKOMP_TEST_CRASH_ABORT")) {
            std::abort();
        }
        *static_cast<volatile int *>(nullptr) = 1;
    }
}

} // namespace port
