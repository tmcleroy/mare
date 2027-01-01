// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "../frontend/side_art.h"
#include <chrono>

int main() {
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / ("mare-covers-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root / "covers/downloaded");
    const auto png = root / "covers/downloaded/test.png";
    const uint32_t red[] = {0xff0000ff, 0xff0000ff, 0xff0000ff, 0xff0000ff};
    if (!WritePng(png.string().c_str(), red, 2, 2)) {
        return 2;
    }
    SDL_setenv_unsafe("RECOMP_COVERS", png.string().c_str(), 1);
    port::SideArt art;
    art.Load(root.string());
    art.Choose(false, false, -1, false, -1, 0, 1);
    art.Frame({480, 0, 2880, 2160}, 3840, 2160, 600, 600);
    bool ok = art.HasCover() && !art.pixels.empty();
    // The chosen file went away, but the first picture is still there. Use the cover.
    std::ofstream(root / "side-art.txt") << "test\nblue.png 1\nmissing.png 1\n";
    const uint32_t blue[] = {0xffff0000, 0xffff0000, 0xffff0000, 0xffff0000};
    ok &= WritePng((root / "blue.png").string().c_str(), blue, 2, 2);
    art.Load(root.string());
    art.Choose(false, false, 1, false, -1);
    art.Frame({80, 0, 480, 360}, 640, 360);
    ok &= !art.pixels.empty() && art.pixels[180 * 640 + 40] == red[0] && art.pixels[180 * 640 + 600] == red[0];
    fs::remove_all(root);
    puts(ok ? "Side covers OK" : "Side covers: the cover given is not shown");
    return ok ? 0 : 1;
}
