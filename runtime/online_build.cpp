// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "online_build.h"

namespace mare {

uint32_t OnlineBuild() {
    return
#include "online_build.inc"
        ;
}

} // namespace mare
