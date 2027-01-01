// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// A coin pressed on a gamepad's Select (Back), which with Start is also the menu's chord (recomp-common's MenuChord):
// the Select that is half of the chord is not a coin. A coin pressed while a pad's Select is down waits for it to be let
// go, and goes in then unless Start was pressed with it meanwhile (the chord: the menu opened or closed). A coin from
// anything else (a key, another button) goes in as it is pressed, as before.
//
// (Before, the chord's Select went in as a coin as it went down, a frame or so before Start made the chord: in a training
// session the Coin keys of the dummy took it as a tap and started a replay, or, with the Select that closed the menu
// again, two taps and a recording, as the player opened and closed the menu.)
#pragma once

namespace port {

class ChordCoin {
public:
    // Each reading of the controls: the coin bound held now, a gamepad's Select held now, and Start and Select held
    // together (now, or since the last reading: the menu's chord). True when a coin goes in.
    bool Step(bool coin, bool select, bool chord) {
        bool in = false;
        if (coin && !m_held) {
            if (select || chord) {
                m_waiting = true;
                m_spoilt = chord;
            } else {
                in = true;
            }
        }
        if (m_waiting && chord) {
            m_spoilt = true;
        }
        if (m_waiting && !coin) {
            in = !m_spoilt;
            m_waiting = m_spoilt = false;
        }
        m_held = coin;
        return in;
    }
    // (a coin waiting to go in: nothing yet)
    bool Waiting() const {
        return m_waiting;
    }

private:
    bool m_held = false, m_waiting = false, m_spoilt = false;
};

} // namespace port
