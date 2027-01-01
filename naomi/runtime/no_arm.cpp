// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// A build without a translated sound driver (the ARM's interpreter runs the game's, where the C++ driver does not)
#include "arm7.h"

namespace naomicomp {

const ArmProgram *ArmPrograms(size_t &count) {
    count = 0;
    return nullptr;
}

} // namespace naomicomp
