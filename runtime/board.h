// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The board the game this program is built for runs on (the build says which, from game.cfg's `board`): what the front end,
// the features and a game's own sources call Board.
#pragma once

#if defined(MARE_BOARD_ZN)
#include "../boards/zn/cabinet.h"
namespace mare {
using Board = zn::Cabinet;
}
#elif defined(MARE_BOARD_STV)
#include "../boards/stv/cabinet.h"
namespace mare {
using Board = stv::Cabinet;
}
#elif defined(MARE_BOARD_MODEL2)
#include "../boards/model2/cabinet.h"
namespace mare {
using Board = model2::Cabinet;
}
#elif defined(MARE_BOARD_KANEKO)
#include "../boards/kaneko/cabinet.h"
namespace mare {
using Board = kaneko::Cabinet;
}
#else
#error "no board chosen: CMakeLists.txt's mare_game"
#endif
