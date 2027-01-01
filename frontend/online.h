// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp; after cps2recomp's.
// What the game's window has of online play (frontend/netplay.h; docs/ONLINE.md): the command line's --host, --join
// and --net-* options, the wait for the other player, and over the match the two players' names, the ping, the
// chat and Esc's "Leave the match?". frontend/main.cpp runs the match's frames through Netplay.
#pragma once

#include "hud.h"
#include "netplay.h"
#include "pad_in_use.h"

#include "../recomp-common/i18n.h"
#include "../recomp-common/menu_sdl.h"

#include <SDL3/SDL.h>

#include <cstdint>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

namespace port {

// The game as online play asks for it (NetGame), from frontend/main.cpp's own parts
struct FnGame : NetGame {
    std::string id, title;
    uint32_t build = 0;
    double frameSeconds = 1 / 60.0;
    int mostAhead = Netplay::kMostAhead;
    std::function<void(std::vector<uint8_t> &)> keep;
    std::function<bool(const std::vector<uint8_t> &)> putBack;
    std::function<void()> coming, reset;
    std::function<void(int)> keepAt, back, drop;
    std::function<void()> keepEarly, backEarly, dropEarly;
    std::function<void(const uint16_t *, bool)> step;
    std::function<uint32_t()> hash;
    std::function<mare::Versus()> versus; // (none: no sets)
    std::function<bool()> wantsStart;
    std::function<void(int, uint64_t)> startKept;
    std::function<void(const uint16_t *)> confirmed;
    std::vector<int> *features = nullptr;

    std::string GameId() const override { return id; }
    std::string Title() const override { return title; }
    uint32_t Build() const override { return build; }
    void KeepState(std::vector<uint8_t> &out) override { keep(out); }
    bool PutBackState(const std::vector<uint8_t> &in) override { return putBack(in); }
    void MatchComing() override { coming(); }
    void Reset() override { reset(); }
    int Feature(size_t index) const override { return index < features->size() ? (*features)[index] : 0; }
    void SetFeatureForNow(size_t index, int value) override {
        if (index < features->size()) {
            (*features)[index] = value;
        }
    }
    void Keep(int which) override { keepAt(which); }
    void BackTo(int which) override { back(which); }
    void Drop(int which) override { drop(which); }
    void KeepEarly() override { if (keepEarly) keepEarly(); }
    void BackEarly() override { if (backEarly) backEarly(); }
    void DropEarly() override { if (dropEarly) dropEarly(); }
    void Step(const uint16_t players[2], bool shown) override { step(players, shown); }
    uint32_t StateHash() override { return hash(); }
    bool HasVersus() const override { return static_cast<bool>(versus); }
    mare::Versus Versus() override { return versus ? versus() : mare::Versus{}; }
    bool WantsStart() override { return wantsStart && wantsStart(); }
    void StartKept(int which, uint64_t back) override { startKept(which, back); }
    void Confirmed(const uint16_t players[2]) override { if (confirmed) confirmed(players); }
    double FrameSeconds() const override { return frameSeconds; }
    int MostAhead() const override { return mostAhead; }
};

struct OnlineOptions {
    bool wanted = false; // (--host or --join)
    Netplay::Settings net;
    std::string hashes;  // (--net-hashes FILE: each confirmed frame's hash, every second's: the sync tests)
    std::string say;     // (--net-say [FRAME:]TEXT: said in the chat at that frame of the match, for tests)
    uint64_t sayAt = 120;
    std::vector<std::pair<uint64_t, std::string>> presses; // (--net-press FRAME:kKEY or FRAME:bBUTTON, SDL's names: pressed then, for checks)
    bool rematch = false; // (--net-rematch: a rematch asked for as soon as a set is won, for tests)
    std::string log;     // (--net-log FILE: every confirmed frame's controls and hash, for finding where two games part)

    // An option of online play's at argv[i] (and its value, after it): taken, and true
    bool Take(int argc, char **argv, int &i) {
        const std::string a = argv[i];
        auto next = [&]() { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--host") {
            wanted = net.hosting = true;
            if (i + 1 < argc && argv[i + 1][0] >= '0' && argv[i + 1][0] <= '9') {
                net.port = atoi(next());
            }
        } else if (a == "--join") {
            wanted = true;
            net.address = next();
        } else if (a == "--watch") {
            wanted = net.watching = true; // (a viewer of a running match, by its code or the host's address: controls no one)
            net.address = next();
        } else if (a == "--net-spectators") {
            net.spectators = true; // (hosting: viewers may watch the match)
        } else if (a == "--net-list") {
            net.listed = true;
        } else if (a == "--net-name") {
            net.name = next();
        } else if (a == "--net-invite") {
            // (two waiting room ids: 12 hex digits each)
            const std::string v = next();
            const size_t colon = v.find(':');
            const auto id = [](const std::string &t) { return t.size() == 12 && t.find_first_not_of("0123456789abcdef") == std::string::npos; };
            if (colon != std::string::npos && id(v.substr(0, colon)) && id(v.substr(colon + 1))) {
                net.invite = v.substr(0, colon);
                net.from = v.substr(colon + 1);
            }
        } else if (a == "--net-invite-name") {
            net.inviteName = next();
        } else if (a == "--net-service") {
            net.service = next();
        } else if (a == "--net-relay") {
            // (on: the relay beside the direct ways, the last resort; only: every packet through it, to try it; off: none)
            const std::string how = next();
            net.relay = how == "only" ? 1 : how == "off" ? -1 : 0;
        } else if (a == "--net-lan") {
            net.lan = std::string(next()) != "off"; // (hosting: the match said on this network, for its launchers: on unless off)
        } else if (a == "--net-forward") {
            net.forward = std::string(next()) != "off"; // (the router asked to forward a port: on unless off)
        } else if (a == "--net-port") {
            net.port = atoi(next()); // (the UDP port hosting uses, --host's or the menu's Host a match)
        } else if (a == "--net-delay") {
            net.delay = atoi(next());
        } else if (a == "--net-fake") {
            // LAG[:JITTER[:LOSS]]: each packet sent LAG ms late, give or take JITTER, and LOSS in a hundred lost (tests)
            const std::string v = next();
            const size_t colon = v.find(':'), second = colon == std::string::npos ? colon : v.find(':', colon + 1);
            net.fakeLag = atoi(v.c_str());
            net.fakeJitter = colon == std::string::npos ? 0 : atoi(v.c_str() + colon + 1);
            net.fakeLoss = second == std::string::npos ? 0 : atoi(v.c_str() + second + 1);
        } else if (a == "--net-hashes") {
            hashes = next();
        } else if (a == "--net-rematch") {
            rematch = true;
        } else if (a == "--net-log") {
            log = next();
        } else if (a == "--net-press") {
            const std::string v = next();
            const size_t colon = v.find(':');
            if (colon != std::string::npos && v.size() > colon + 2) {
                presses.push_back({strtoull(v.c_str(), nullptr, 10), v.substr(colon + 1)});
            }
        } else if (a == "--net-say") {
            say = next();
            const size_t colon = say.find(':');
            if (colon != std::string::npos && colon > 0 && say.find_first_not_of("0123456789") == colon) {
                sayAt = strtoull(say.c_str(), nullptr, 10);
                say.erase(0, colon + 1);
            }
        } else {
            return false;
        }
        return true;
    }
    // The --net-press of this frame, as events
    void Press(uint64_t frame) {
        for (auto it = presses.begin(); it != presses.end();) {
            if (frame < it->first) {
                ++it;
                continue;
            }
            SDL_Event e{};
            if (it->second[0] == 'k') {
                e.type = SDL_EVENT_KEY_DOWN;
                e.key.scancode = SDL_GetScancodeFromName(it->second.c_str() + 1);
            } else {
                e.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
                e.gbutton.button = static_cast<Uint8>(SDL_GetGamepadButtonFromString(it->second.c_str() + 1));
                e.gbutton.which = 9999; // (a gamepad of no known kind)
            }
            SDL_PushEvent(&e);
            it = presses.erase(it);
        }
    }
};

class OnlineScreen {
public:
    static constexpr uint64_t kChatTicks = 6 * 60; // (how long a line of the chat stays)

    bool leaving = false; // (Esc in a match: "Leave the match?" over the game, which goes on)
    MatchNames names; // (what each button is called on what the player holds)
    bool resetAsked = false; // (... and R or a gamepad's X there: Reset game, taken by frontend/main.cpp, which asks Netplay::AskReset)

    // A key or button in a match: true if online play took it (the chat being typed, Esc's question). `leave` is set
    // when the player confirms leaving.
    bool Event(const SDL_Event &e, Netplay &net, SDL_Window *window, uint64_t tick, bool &leave) {
        if (e.type == SDL_EVENT_TEXT_INPUT && typing) {
            line += e.text.text;
            if (line.size() > Netplay::kChatMost) {
                line.resize(Netplay::kChatMost);
            }
            return true;
        }
        const bool key = e.type == SDL_EVENT_KEY_DOWN, button = e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        if (!key && !button) {
            return typing && (e.type == SDL_EVENT_KEY_UP);
        }
        const int code = key ? e.key.scancode : -1;
        const int pad = button ? e.gbutton.button : -1;
        if (typing) {
            if (code == SDL_SCANCODE_RETURN || code == SDL_SCANCODE_KP_ENTER) {
                Said(net, line, tick);
                line.clear();
                Stop(window);
            } else if (code == SDL_SCANCODE_ESCAPE || pad == SDL_GAMEPAD_BUTTON_RIGHT_STICK) {
                line.clear();
                Stop(window);
            } else if (code == SDL_SCANCODE_BACKSPACE && !line.empty()) {
                line.pop_back();
            }
            return key; // (the keyboard is the chat's while typing; a gamepad still plays)
        }
        if (leaving) {
            if (code == SDL_SCANCODE_RETURN || code == SDL_SCANCODE_KP_ENTER || pad == SDL_GAMEPAD_BUTTON_SOUTH) {
                leave = true;
                leaving = false;
                return true;
            }
            if (!net.Watching() && (code == SDL_SCANCODE_R || pad == SDL_GAMEPAD_BUTTON_WEST)) {
                resetAsked = true;
                leaving = false;
                return true;
            }
            if (!net.Watching() && net.Set().Winner() >= 0 && (code == SDL_SCANCODE_M || pad == SDL_GAMEPAD_BUTTON_NORTH)) {
                rematch = true;
                leaving = false;
                return true;
            }
            if (code == SDL_SCANCODE_ESCAPE || code == SDL_SCANCODE_BACKSPACE || pad == SDL_GAMEPAD_BUTTON_EAST ||
                pad == SDL_GAMEPAD_BUTTON_START) {
                leaving = false;
                return true;
            }
            return false;
        }
        // (a gamepad's: the in-game menu's buttons, as the player chose them on the launcher's Controllers page; Start and
        // Select together are frontend/main.cpp's, with the menu's)
        if ((key && !e.key.repeat && (code == SDL_SCANCODE_ESCAPE || code == SDL_SCANCODE_F1)) ||
            (button && recomp::sdl::MenuButton(static_cast<SDL_GamepadButton>(pad)))) {
            leaving = true;
            return true;
        }
        if (!net.Watching() && ((key && !e.key.repeat && code == SDL_SCANCODE_T) || pad == SDL_GAMEPAD_BUTTON_RIGHT_STICK)) {
            typing = true;
            line.clear();
            SDL_StartTextInput(window);
            return true;
        }
        return false;
    }
    bool Typing() const {
        return typing;
    }
    // What has come in the chat, taken into the lines shown
    void Hear(Netplay &net, uint64_t tick) {
        const std::string name = net.Name(1 - net.Local());
        for (const std::string &heard : net.TakeHeard()) {
            chat.push_back({(name.empty() ? "Player " + std::to_string(2 - net.Local()) : name) + ": " + heard, tick + kChatTicks, false});
        }
        while (chat.size() > 4) {
            chat.erase(chat.begin());
        }
    }
    // A line of the match itself in the chat's place ("Ann reset the game")
    void Told(const std::string &text, uint64_t tick) {
        chat.push_back({text, tick + kChatTicks, false});
        while (chat.size() > 4) {
            chat.erase(chat.begin());
        }
    }
    // This player has asked for a rematch, the set won: said with the controls until both have (kRematchBit)
    bool rematch = false;
    // (a match begun: none asked)
    void Began() {
        rematch = false;
        rematchesSeen = 0;
        spectatorsLast = 0;
        spectatorsUntil = 0;
    }
    // A line said (the chat, or --net-say)
    void Said(Netplay &net, const std::string &text, uint64_t tick) {
        if (text.empty()) {
            return;
        }
        net.Say(text);
        const std::string name = net.Name(net.Local());
        chat.push_back({(name.empty() ? "You" : name) + ": " + text.substr(0, Netplay::kChatMost), tick + kChatTicks, true});
        if (!hintShown) {
            hintShown = true;
        }
    }

    // Over the match: each player's name at the bottom, at their side; the ping (and the input delay) between them;
    // "PRESS START TO JOIN" until this side's player has; the chat at the left, above the names
    void Match(Hud &hud, Netplay &net, bool localIn, bool showPing, bool showDelay, bool showStats, bool hideNames, bool hideSpectators, uint64_t tick, uint64_t matchFrame) {
        if (!hideNames) {
            for (int side = 0; side < 2; side++) {
                std::string name = net.Name(side);
                name = "P" + std::to_string(side + 1) + " " + (name.empty() ? (side == net.Local() && !net.Watching() ? "YOU" : "") : name);
                if (net.Streak(side) >= 2) {
                    name += "  " + recomp::i18n::TrFormat("STREAK {}", {std::to_string(net.Streak(side))});
                }
                hud.Text(side ? 0.98f : 0.02f, 0.955f, side ? 1 : -1, name, side ? 0xFF40A0FFu : 0xFFFFA040u);
            }
        }
        char text[64] = "";
        if (net.Rematches() != rematchesSeen) {
            rematchesSeen = net.Rematches(); // (both asked: the set from 0-0 again, on both sides at the same frame)
            rematch = false;
            Told("Rematch: " + net.Set().Format() + " from 0-0", tick);
        }
        if (net.Set().Counting() && (net.Set().Target() || net.Set().Score(0) || net.Set().Score(1))) {
            hud.Text(0.5f, 0.915f, 0, std::to_string(net.Set().Score(0)) + "  " + (net.Set().Target() ? net.Set().Format() : std::string("-")) + "  " +
                                          std::to_string(net.Set().Score(1)), 0xFFFFFFFFu);
        }
        if (const int winner = net.Set().Winner(); winner >= 0) {
            const std::string name = net.Name(winner);
            hud.Text(0.5f, 0.28f, 0, recomp::i18n::TrFormat("{} WINS THE SET, {}", {name.empty() ? "PLAYER " + std::to_string(winner + 1) : name,
                                                           std::to_string(net.Set().Score(winner)) + "-" + std::to_string(net.Set().Score(1 - winner))}), 0xFF78E660u);
            if (!net.Watching()) {
                hud.Text(0.5f, 0.34f, 0, rematch ? std::string(recomp::i18n::Tr("WAITING FOR THE OTHER PLAYER'S REMATCH"))
                                                   : Named("REMATCH: {}, THEN {}", {names.menu, names.rematch}), 0xFF40FFFFu);
            }
        }
        if (net.Watching()) {
            hud.Text(0.5f, 0.955f, 0, recomp::i18n::Tr("SPECTATING"), 0xFFD0D0D0u);
            if (net.Silent() > 1000) {
                hud.Text(0.5f, 0.45f, 0, recomp::i18n::Tr("WAITING FOR THE MATCH"), 0xFF40FFFFu);
            }
            if (leaving) {
                hud.Text(0.5f, 0.40f, 0, recomp::i18n::Tr("STOP WATCHING?"), 0xFF40FFFFu);
                hud.Text(0.5f, 0.46f, 0, Named("{}: LEAVE    {}: STAY", {names.leave, names.stay}));
            }
            return;
        }
        // (the spectators, for five seconds as one comes or goes)
        if (const int watching = net.SpectatorCount(); watching != spectatorsLast) {
            spectatorsLast = watching;
            spectatorsUntil = tick + 300;
        }
        if (tick < spectatorsUntil && !hideSpectators) {
            hud.Text(0.5f, 0.875f, 0, !spectatorsLast ? std::string(recomp::i18n::Tr("NO SPECTATORS"))
                                                      : recomp::i18n::TrFormat(spectatorsLast == 1 ? "1 SPECTATOR" : "{} SPECTATORS", {std::to_string(spectatorsLast)}), 0xFFB0B0B0u);
        }
        if (net.Silent() > 1000) {
            hud.Text(0.5f, 0.45f, 0, recomp::i18n::Tr("WAITING FOR THE OTHER PLAYER"), 0xFF40FFFFu);
        }
        if (showStats) { // (as Fightcade has it: small, at the top right)
            int count = 0, most = 0;
            net.Rollbacks(count, most);
            float at = 0.03f;
            for (const std::string &l : {"PING " + std::to_string(net.Ping()) + " MS  JITTER " + std::to_string(net.Jitter()) + " MS" + (net.Relayed() ? "  RELAY" : ""),
                                         "DELAY " + std::to_string(net.Delay()), "ROLLBACK " + std::to_string(most) + "F  " + std::to_string(count) + "/S"}) {
                hud.Text(0.98f, at, 1, l, 0xFFFFFFFFu);
                at += 0.045f;
            }
        }
        if (showPing && showDelay) {
            snprintf(text, sizeof text, "PING %d MS  DELAY %d", net.Ping(), net.Delay());
        } else if (showPing) {
            snprintf(text, sizeof text, "PING %d MS", net.Ping());
        } else if (showDelay) {
            snprintf(text, sizeof text, "DELAY %d", net.Delay());
        }
        hud.Text(0.5f, 0.955f, 0, net.Relayed() ? std::string(text) + (*text ? "  RELAY" : "RELAY") : std::string(text)); // (through a relay: a little slower than directly)
        if (!localIn && !leaving) {
            hud.Text(0.5f, 0.55f, 0, recomp::i18n::Tr("PRESS START TO JOIN"), (tick / 30) % 2 ? 0xFFFFFFFFu : 0xFF40FFFFu);
        }
        if (leaving) {
            hud.Text(0.5f, 0.40f, 0, recomp::i18n::Tr("LEAVE THE MATCH?"), 0xFF40FFFFu);
            hud.Text(0.5f, 0.46f, 0, Named("{}: LEAVE    {}: STAY", {names.leave, names.stay}));
            hud.Text(0.5f, 0.52f, 0, Named("{}: RESET GAME (FOR BOTH)", {names.reset}));
            if (net.Set().Winner() >= 0 && !rematch) {
                hud.Text(0.5f, 0.58f, 0, Named("{}: REMATCH", {names.rematch}));
            }
        }
        // (the chat: its last lines for a few seconds each, and how to chat as the match begins, or how to send)
        float y = 0.90f;
        if (typing) {
            hud.Text(0.02f, y, -1, "SAY: " + line + ((tick / 20) % 2 ? "_" : " "), 0xFFFFFFFFu);
            y -= 0.045f;
            hud.Text(0.02f, y, -1, Named("ENTER: SEND    {}: CANCEL", {names.unsay}), 0xFFB0B0B0u);
            y -= 0.045f;
        } else if (matchFrame < 600) {
            hud.Text(0.02f, y, -1, Named("{}: CHAT", {names.chat}), 0xFFB0B0B0u);
            y -= 0.045f;
        }
        for (auto it = chat.rbegin(); it != chat.rend(); ++it) {
            if (it->until > tick) {
                hud.Text(0.02f, y, -1, it->text, it->mine ? 0xFFD0D0D0u : 0xFF80FFFFu);
                y -= 0.045f;
            }
        }
    }
    // While no match is on: what is being waited for, the match's code to give, or why the match ended
    void Wait(Hud &hud, Netplay *net, const std::string &ended, uint64_t tick) {
        static const char *const kDots[] = {"", ".", "..", "..."};
        if (!ended.empty()) {
            hud.Text(0.5f, 0.40f, 0, recomp::i18n::Tr(ended), 0xFF40FFFFu);
            hud.Text(0.5f, 0.50f, 0, Named("{}: QUIT", {names.quit}));
            return;
        }
        if (!net) {
            return;
        }
        hud.Text(0.5f, 0.40f, 0, recomp::i18n::Tr(net->waiting) + kDots[(tick / 30) % 4]);
        if (!net->code.empty()) {
            hud.Text(0.5f, 0.48f, 0, recomp::i18n::TrFormat("MATCH CODE {}", {net->code}), 0xFF78E660u);
            if (net->Listed()) {
                hud.Text(0.5f, 0.54f, 0, recomp::i18n::Tr("IN THE LOBBY"));
            }
            if (!net->Invited().empty()) {
                hud.Text(0.5f, 0.60f, 0,
                         net->Invitation() == "declined" ? recomp::i18n::TrFormat("{} declined", {net->Invited()})
                         : net->Invitation() == "away"   ? recomp::i18n::TrFormat("{} couldn't be invited", {net->Invited()})
                                                         : recomp::i18n::TrFormat("Invited {}", {net->Invited()}));
            }
        }
        hud.Text(0.5f, 0.70f, 0, Named("{}: GIVE UP", {names.quit}), 0xFFB0B0B0u);
    }

private:
    // A line with buttons' names in it, in capitals and in the player's language, as the rest are
    static std::string Named(const char *pattern, std::initializer_list<std::string> buttons) {
        const auto name = [](const std::string &button) {
            std::string upper = button;
            for (char &c : upper) {
                c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
            }
            if (const size_t both = upper.find(" AND "); both != std::string::npos) {
                return recomp::i18n::TrFormat("{} AND {}", {upper.substr(0, both), upper.substr(both + 5)});
            }
            return std::string(recomp::i18n::Tr(upper));
        };
        std::string line = recomp::i18n::Tr(pattern);
        size_t at = 0;
        for (const std::string &button : buttons) {
            at = line.find("{}", at);
            if (at == std::string::npos) {
                break;
            }
            const std::string said = name(button);
            line.replace(at, 2, said);
            at += said.size();
        }
        return line;
    }
    int rematchesSeen = 0;
    int spectatorsLast = 0; // (how many watch, as last said, and till when it is said)
    uint64_t spectatorsUntil = 0;
    struct ChatLine {
        std::string text;
        uint64_t until;
        bool mine;
    };
    std::vector<ChatLine> chat;
    bool typing = false, hintShown = false;
    std::string line;
    void Stop(SDL_Window *window) {
        typing = false;
        SDL_StopTextInput(window);
    }
};

} // namespace port
