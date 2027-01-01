// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#pragma once

#include <filesystem>
#include <functional>
#include <string>

class App;

namespace mare {

// Under the window's head, until it is dismissed: that no backup could be made and why, or how a restore went. `strip` draws
// one, with a button that calls what it is given, and says how tall it is; 0 when there is nothing to say
float backup_strip(App &app, float width, const std::function<float(const std::string &, const std::string &, const std::function<void()> &)> &strip);

// A file's SHA-256 ("": it can't be read), in a build without the updater too
std::string sum_of_file(const std::filesystem::path &file);
} // namespace mare
