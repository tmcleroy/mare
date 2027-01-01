// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Included first in naomi/launcher/src/description.cpp as the launcher compiles it (launcher/naomi.cmake): its names that this
// repository's own description has too, under others. Windows' headers come before, as they use the word `port` themselves.
#pragma once
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <windows.h>
#include <intrin.h>
#endif
#define port naomi_port
#define describe describe_naomi
#define describe_collection naomi_collection
