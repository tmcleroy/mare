// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// tests/program_install_test.py's hand in launcher/src/program_install.cpp: one thing done as the launcher does it, and what came of it printed.
//   install HOME BESIDE VERSION EXE [BYTES]        a program installed; canceled once that many bytes are here
//   update HOME BESIDE VERSION GO EXES...          a look for a newer version, and with GO 1 the update
//   start HOME BESIDE VERSION                      the launcher's start
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

#include "../launcher/src/program_install.h"

using namespace mare::programs;

int main(int argc, char **argv) {
    const std::string what = argv[1], version = argv[4];
    begin(fs::u8path(argv[2]), fs::u8path(argv[3]), version);
    if (what == "start") {
        std::printf("folder %s\nbase %s\n", folder().u8string().c_str(), std::getenv("MARE_APP_BASE") ? std::getenv("MARE_APP_BASE") : "");
    } else if (what == "install") {
        List list;
        if (const std::string why = fetch_list("owner/name", version, list); !why.empty()) {
            std::printf("failed: %s\n", why.c_str());
            return 1;
        }
        const Entry *entry = list.find(argv[5]);
        if (!entry) {
            std::printf("failed: not in the list\n");
            return 1;
        }
        Progress progress;
        const uint64_t most = argc > 6 ? std::strtoull(argv[6], nullptr, 10) : 0;
        std::atomic<bool> done{false};
        std::thread stop([&] {
            while (most && !done) {
                if (progress.got >= most) {
                    progress.cancel = true;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        });
#ifdef _WIN32
        const std::string file = std::string(argv[5]) + ".exe";
#else
        const std::string file = argv[5];
#endif
        const Result result = install(list, *entry, folder() / fs::u8path(file), parts(), progress);
        done = true;
        stop.join();
        std::printf("%s\n", result.came == Came::Installed ? "installed" : result.came == Came::Canceled ? "canceled" : ("failed: " + result.why).c_str());
        return result.came != Came::Installed;
    } else if (what == "update") {
        launcher::Updater updater(fs::u8path(argv[3]), "mare-launcher", version, "owner/name");
        set_updater(updater, "owner/name", std::vector<std::string>(argv + 6, argv + argc));
        updater.before_replacing = before_update;
        const auto wait = [&] {
            while (updater.busy()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
        };
        updater.check();
        wait();
        using State = launcher::Updater::State;
        const char *const names[] = {"idle", "checking", "up to date", "available", "not installed", "installing", "installed", "failed", "downloaded"};
        std::printf("%s: %s\n", names[static_cast<int>(updater.status().state)], updater.status().message.c_str());
        if (argv[5][0] == '1' && updater.status().state == State::Available) {
            updater.install();
            wait();
            std::printf("%s: %s\n", names[static_cast<int>(updater.status().state)], updater.status().message.c_str());
        }
    }
    return 0;
}
