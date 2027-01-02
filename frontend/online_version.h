// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// The version MARE's launcher and games say online, in place of the release's: every release since has the same one, and what two
// copies must really have the same of is the game's online build (tools/online_build.py). A release before it says its own version,
// and is turned away with this one's name. CMakeLists.txt reads it for the launcher too. docs/ONLINE.md says when to change it.
#pragma once

namespace port {

inline constexpr char kOnlineVersion[] = "0.1.0-alpha.2 or later";

} // namespace port
