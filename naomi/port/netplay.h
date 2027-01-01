// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; from cps2recomp.
//
// Online play: two copies of the game, one on each player's machine, each running the whole game with both players'
// controls. Each side sends the other its own player's controls, frame by frame, over UDP. A frame does not wait for
// the other side's: until they come they are guessed (as they last were), and when they come and a guess was wrong,
// the game is put back to that frame and the frames since are run again with the real ones (rollback: rollback.h,
// which naomi-headless --rollback-test checks). Neither side is ahead of the other's controls by more than kMostAhead
// frames: past that, it waits.
//
// --host [PORT] waits for the other player; --join ADDRESS[:PORT] or --join CODE goes to them. The host is player 1.
// Before the first frame the two make sure they are the same game, and the joining side takes the host's board
// memories (the BIOS's and the game's settings: the EEPROMs and the backup RAM, for this match only) and the
// features that change play (the Game or Arcade page's, the board's, and widescreen); training, its dummy and its readouts stay off. Both
// then start the board from its reset, alike. Every so often each sends the other a hash of the game as it was at a
// frame both have the real controls for; if the two differ, the games have come apart (a desync), and the match
// stops, saying so.
//
// The introduction service (../online/, MARE's own) gives a host a code to hand out and lists the matches hosts put
// in the lobby; its lobby and waiting room are kept apart by kLobbyProtocol (naomicomp's own range: 4000 and up).
//
// Connecting, as cps2recomp's: each side asks two STUN servers where the internet sees its socket (and says when the
// two saw different ports: a strict router), asks the home router to forward a port to it (UPnP or NAT-PMP,
// portmap.h), and asks the service for a relay (a TURN server's address of its own, turn_client.h); all of these and
// its home network's addresses are told to the other side, which sends to every one. Whatever answers first is used:
// directly (the internet's address, the router's forward, the home network's) wherever that works, and the relay only
// for a side that is heard through nothing else (RELAY by the ping then). The log says which way each side was reached.
//
// Sets, as cps2recomp's (first_to.h): in a game that says who won a match (Game::matchResult, Game::versus), the host's
// online_first_to is the match's: Casual, or first to 3, 5 or 10 games. Each frame's result is kept with the frame, run
// again in a rollback, and counted only once both sides have its real controls; once a side has the set, both say
// their score (kSetDone) until they agree, the winner is shown a moment, and the match is over.
// Spectators, as cps2recomp's: a host with --net-spectators lets viewers watch (--watch CODE, the lobby's Watch on a
// match going on; at most kMostViewers). The service tells the host each viewer's token and address; the host sends
// the viewer the game as it is at a frame both players have the real controls for, then every confirmed frame's
// controls, with a hash every kHashEvery frames that the viewer's game must have too. A viewer sends nothing but
// acknowledgements, which never change the players' own; it counts the set from the host's score as it came in.
#pragma once

#include "first_to.h"
#include "rollback.h"
#include "portmap.h"
#include "turn_client.h"

#include <functional>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <future>
#include <map>
#include <optional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace naomicomp {

// What online play runs (the game program's game, or the headless runner's for checks)
class NetGame {
public:
    virtual ~NetGame() = default;
    virtual uint64_t Frame() const = 0;                          // the frame about to run
    virtual void Keep(rollback::State &state) = 0;           // the game as it is (rollback.h: a page at a time)
    virtual void PutBack(const rollback::State &state) = 0;  // ... and back to it
    // One frame with both players' controls (the JVS bits; 0x0001 the coin). `drawing` false: a frame run again in
    // a rollback, not shown and not heard
    virtual void Step(const uint16_t players[2], bool drawing) = 0;
    virtual uint32_t StateHash() = 0;                            // rollback::Hash
    virtual size_t SoundHeld() const = 0;                        // the sound made and not yet played (samples)
    virtual void SoundCut(size_t samples) = 0;                   // ... back to this much (a rollback's frames unheard)
    // The board's memories the match is played with: the host's, sent; the joining side's taken in their place
    virtual std::vector<uint8_t> BoardMemories() = 0;
    virtual bool TakeBoardMemories(const std::vector<uint8_t> &memories) = 0;
    virtual std::string GameId() const = 0;   // "mvsc2"
    virtual std::string GameName() const = 0; // "Marvel vs. Capcom 2"
    virtual std::string SetName() const = 0;  // the ROM set's name
    virtual uint32_t BuildHash() const = 0;   // the game's data and translation: two copies must have the same
    // The features: each one's value now, and set for this run only (not written to settings.ini)
    virtual int Feature(const std::string &name) const = 0;
    virtual void SetFeatureForNow(const std::string &name, int value) = 0;
    // What a spectator needs beside the game as it was before frame `at` (again.h: the boards Rematch goes back to, the
    // training): made from that state's bytes on another thread. And taken by the spectator, with the state's bytes
    std::function<std::function<std::vector<uint8_t>(const std::vector<uint8_t> &)>(uint64_t at)> forViewers;
    std::function<bool(const std::vector<uint8_t> &state, const std::vector<uint8_t> &more)> asViewer;
    // Back to a state as rollback::Whole wrote it
    virtual bool PutBackWhole(const std::vector<uint8_t> &) {
        return false;
    }
    std::function<bool()> training; // (the host's training is on, again.h: games won don't count)
    bool asks = false; // (Again::Has: a player's frame of all four directions asks for something, again.h)
    FILE *hashFile = nullptr; // (--hash-log: each frame's hash once both players' controls for it are known)
    // Match replays (match_replay.h): whether the game before each frame to come is wanted (kept for every frame, not
    // only those run on guessed controls); and each frame once both players' controls for it are known, in order: the
    // controls, its hash after it (`hashed`: every kHashEvery frames), and the game before it (nullptr: not kept)
    virtual bool WantStates() {
        return false;
    }
    virtual void Confirmed(uint64_t at, const uint16_t players[2], bool hashed, uint32_t hash, const rollback::State *before) {
    }
    // Online sets (first_to.h): whether the game says who won a match (Game::matchResult), its result as a frame ends,
    // and whether both sides are people's as a frame begins (Game::versus)
    virtual bool CountsSets() const {
        return false;
    }
    virtual int MatchResult() {
        return -1;
    }
    virtual bool Versus() {
        return false;
    }
};

// The app's version, which two copies must have the same of to play: "0" until the program has read it (app_version.h; the
// runner with no window, whose copies are always the same, never does)
extern const char *kVersion;

// A UDP socket, IPv6 and IPv4 both; the other side's address
struct NetAddress {
    std::array<uint8_t, 128> storage{}; // (a sockaddr_storage)
    int length = 0;
    // (an IPv4 address: as IPv4 too, for a socket that has no IPv6)
    std::array<uint8_t, 16> four{};
    bool hasFour = false;
    bool operator==(const NetAddress &other) const {
        return length == other.length && storage == other.storage;
    }
};
class UdpSocket {
public:
    ~UdpSocket();
    bool Open(int port, std::string &error); // (0: any port)
    int LocalPort() const;
    static bool Resolve(const std::string &host, int port, NetAddress &address, std::string &error, bool fourOnly = false);
    // "ADDRESS", "ADDRESS:PORT", an IPv6 address, or "[IPv6]:PORT": the address and the port (`port` unless said)
    static void Split(const std::string &text, std::string &host, int &port);
    void Send(const NetAddress &to, const uint8_t *data, size_t size);
    // A packet that has come (its size), or -1 for none yet
    int Receive(uint8_t *data, size_t size, NetAddress &from);
    // When the packet last received came to this machine (NowMs's clock), not when the game read it: a frame reads what
    // came during the one before, so the ping would have up to a frame of waiting at each end in it
    uint64_t Arrived() const {
        return arrived;
    }
    bool Six() const {
        return six;
    }
    // (a name for the log: the first send the system refused is said, with why)
    const char *name = "the game's";

private:
    intptr_t handle = -1;
    bool six = false; // (IPv6, and IPv4 through it)
    bool sendRefusedSaid = false;
    // The packets as they come, each with its time: a thread of the socket's own takes them from the system (Receive
    // takes them too, so that none waits for the thread)
    struct Came {
        uint64_t at;
        NetAddress from;
        std::vector<uint8_t> data;
    };
    static constexpr size_t kCameMost = 4096;
    std::thread reader;
    std::atomic<bool> closing{false};
    std::mutex lock; // (came, and the order of the system's packets)
    std::deque<Came> came;
    uint64_t arrived = 0;
    int Read(uint8_t *data, size_t size, NetAddress &from); // (from the system: -1 for none)
    void Reader();
};

// The match's socket: a UdpSocket, and the relay when there is one (turn_client.h). Packets to the other side go to it
// directly, unless it was only ever heard through the relay (its packets came to the relayed address), or `only`
// (--net-relay only): then they go wrapped to the relay server. The server's own answers are kept here; a packet of the
// other side's that came through it is given out as from that side.
class RelaySocket {
    friend struct NetplayTest;

public:
    bool Open(int port, std::string &error) {
        return raw.Open(port, error);
    }
    int LocalPort() const {
        return raw.LocalPort();
    }
    bool Six() const {
        return raw.Six();
    }
    void Send(const NetAddress &to, const uint8_t *data, size_t size);
    // ... through the relay, though the other side was not heard through it (nothing, when it can't be reached that way)
    void SendRelayed(const NetAddress &to, const uint8_t *data, size_t size);
    // ... straight to it, never through the relay (nothing in `only`)
    void SendDirect(const NetAddress &to, const uint8_t *data, size_t size);
    int Receive(uint8_t *data, size_t size, NetAddress &from);
    uint64_t Arrived() const {
        return arrived; // (when it came: UdpSocket::Arrived)
    }
    // Whether the packet last received came through the relay; and the other side, heard both ways, kept on the relay, or
    // not: the way it answers by is one that reaches it, which a packet heard from it straight doesn't say
    bool CameRelayed() const {
        return cameRelayed;
    }
    void Keep(const NetAddress &peer, bool onRelay);
    // (the servers, as UdpSocket::Resolve gave them: the next tried when one says nothing for a moment (its port
    // blocked, say); the username and password; every packet through it, or not)
    void StartRelay(const std::vector<NetAddress> &servers, const std::string &user, const std::string &password, bool only);
    bool RelayStarted() const {
        return client.Started();
    }
    bool RelayReady() const {
        return client.Ready();
    }
    bool RelayFailed() const {
        return client.Failed();
    }
    const std::string &RelayWhy() const {
        return client.Why();
    }
    std::string RelayAddress() const;                 // ("IP:PORT", "" until it has one)
    void Permit(const NetAddress &peer);              // (an address: its IP let through the relay)
    bool Through(const NetAddress &peer) const;       // (whether a packet to it goes through the relay)
    bool HeardThrough(const NetAddress &peer) const;  // (whether its packets came through the relay)
    bool HeardDirectly(const NetAddress &peer) const; // (... or straight to the game's socket)

private:
    UdpSocket raw;
    UdpSocket toServer; // (the relay's own socket, a new port each time: the host's is the same port each match, and a
                        // TURN server refuses a new allocation from the port of one still alive, 437)
    turn::Client client;
    NetAddress server;
    std::vector<NetAddress> servers; // (all of them; `server` the one asked now, servers[next - 1])
    size_t next = 0;
    std::string user, password;
    bool only = false, saidFailed = false;
    int wrapsSaid = 0, dataSaid = 0, directSaid = 0; // (NAOMICOMP_NET_DEBUG: the first packets through the relay, said)
    std::vector<NetAddress> direct, relayed; // (addresses heard directly, and through the relay)
    std::vector<NetAddress> kept; // (those kept on the relay though heard directly too: Keep)
    bool cameRelayed = false;
    uint64_t arrived = 0;
    bool OnRelay(const NetAddress &peer) const;
    void Tick();
    struct Slow {
        uint64_t due;
        NetAddress from;
        std::vector<uint8_t> data;
    };
    std::vector<NetAddress> sentTo;
    void SendRaw(const NetAddress &to, const uint8_t *data, size_t size);
    std::deque<Slow> slowDirect, slowRelay; // (NAOMICOMP_NET_WAYS, tests)
    int Late(UdpSocket &socket, std::deque<Slow> &slow, uint64_t ms, uint8_t *data, size_t size, NetAddress &from);
};

class Netplay {
public:
    static constexpr int kDefaultPort = 7846;
    // The packets' layout: two copies must have the same to play, and the lobby shows only matches of this one
    static constexpr uint16_t kResetControl = 0x0002; // (port::kResetBit: left out of a guess of the other side's controls)
    static constexpr int kProtocol = 5; // (5: each player's own input delay, in the hello and the welcome, and what a player asks for, again.h; spectators; 2: first-to sets, their end agreed; 3: bit 0x0002 of a player's controls, Reset game: the board started again at that frame, port/bindings.h;
                                        // 4: a flags byte in the hello (1 Early frame on, 2 widescreen on; 8 and 16, the side wanted: Preferred side) and the host's flags in the welcome (1 Early frame on, 2 sides by preference, 4 the host is player 2))
    // The number said to the introduction service, which lists by it: MARE's own, the same for every board's games
    // (frontend/netplay.h's kLobbyProtocol), so that they share one lobby and one waiting room. The packets' layout is
    // kProtocol's, which each pair of copies compares for itself, and a match is always of one game.
    static constexpr int kLobbyProtocol = 6005;
    static constexpr int kMostAhead = 8;   // frames run on guessed controls at most
    static constexpr int kKept = 16;       // states kept (more than the most a rollback goes back)
    static constexpr int kInputs = 128;    // controls kept, each side's
    static constexpr int kHashEvery = 60;  // frames between the hashes compared
    static constexpr int kDefaultDelay = 0; // frames a player's own controls are held back (more: fewer rollbacks)
    static constexpr double kFramesPerSecond = 59.94;
    // The introduction service (online/): a host gets a code from it, and a player joining by the code is told where
    // the host is, and the host where they are; the two then reach each other directly
    static constexpr const char *kService = "https://mare-online.tmcleroy.workers.dev";
    static const char *Service() { // (NAOMICOMP_NET_SERVICE: another, for the checks: online/dev-service.mjs)
        const char *value = std::getenv("NAOMICOMP_NET_SERVICE");
        return value && *value ? value : kService;
    }

    // What --host, --join and the --net-* options asked for
    struct Settings {
        bool hosting = false;
        // (--watch CODE|ADDRESS: a spectator of a match going on, its controls ignored; --net-spectators: hosting, viewers
        // let watch it, the lobby's Watch)
        bool watching = false, spectators = false;
        std::string address; // (joining: the host's, or a match's code)
        int port = kDefaultPort;
        int delay = kDefaultDelay;
        bool earlyFrame = false; // (this machine's Early frame, said to the other for its readout: EarlyOf)
        int widescreen = 0;      // (this machine's widescreen setting, 0 off: the match is widescreen only when both have it on)
        // (the side this player wants, Preferred side: 0 none, 1 player 1, 2 player 2. One who wants a side gets it; both
        // wanting the same one, the host picks at random: Netplay::PickSides)
        int side = 0;
        std::string set;         // (hosting: the match's set as the Set format says it, "Casual", "FT3"...: for an invitation to say)
        std::string service = Service(); // (--net-service URL; "off": none, the host's address only)
        // (--net-relay on|only|off: 0 the relay the service offers, beside the direct addresses; 1 only the relay, every
        // packet through it (to try it); -1 none. NAOMICOMP_NET_RELAY="HOST:PORT[,HOST:PORT] USER PASSWORD": that
        // server, not the service's)
        int relay = 0;
        // (--net-forward on|off: the home router asked to forward a port to the game, by UPnP or NAT-PMP (portmap.h),
        // the address outside it made told with the rest)
        bool forward = true;
        std::string renewCode, renewSecret;
        bool listed = false;  // (--net-list) the match in the lobby
        std::string name;     // (--net-name) ... under this name, and shown to the other player
        // (--net-invite TO:FROM, --net-invite-name NAME) hosting: a player in the launcher's waiting room invited to
        // the match, by their id, from this player's; the invited player's name
        std::string invite, from, inviteName;
        // (tests: each packet sent late by this many ms, give or take `jitter`, and this many in a hundred lost)
        int fakeLag = 0, fakeJitter = 0, fakeLoss = 0;
    };
    // The --host, --join and --net-* options: true if argv[i] was one (and i moved past its value)
    static bool Option(int argc, char **argv, int &i, Settings &settings, bool &online);

    explicit Netplay(const Settings &settings) : settings(settings) {}
    ~Netplay(); // (the router's forward taken away)
    // ... a step at a time, for a window that shows the wait: Begin, then Waiting each tick until it is not 0 (1:
    // the match is on; -1: it did not go, as `error` says)
    bool Begin(NetGame &game, std::string &error);
    int Waiting(NetGame &game, std::string &error);
    std::string waiting; // what is being waited for ("Waiting for the other player...")
    std::string code;    // (hosting) the match's code, once the service has given one, as said ("K7Q-M2X")
    bool Hosting() const {
        return settings.hosting;
    }
    bool Watching() const {
        return settings.watching;
    }
    // (hosting, --net-invite) the invited player's name, and what came of it: "", "declined" or "away"
    const std::string &Invited() const {
        return settings.inviteName;
    }
    const std::string &Invitation() const {
        return invitation;
    }
    // (hosting, --net-invite) the invited player had invited this one to the same game at about the same moment: the
    // code of their match, which this side joins instead of hosting its own (main.cpp); "" otherwise
    const std::string &Crossed() const {
        return crossed;
    }
    // Whether a player (0 the host, 1 the one who joined) has Early frame on, as said as the match began (-1: not known)
    int EarlyOf(int player) const {
        return player >= 0 && player < 2 ? earlies[player] : -1;
    }
    // Whether widescreen was turned off for the match because the other player has it off (both must have it on for
    // the match to be widescreen: it changes where the fighters can go in some games)
    bool WidescreenOff() const {
        return widescreenOff;
    }
    // (hosting) whether the other player has said hello
    bool Found() const {
        return found;
    }
    // How far from the ping packets come, on average (ms), and the most frames run again at once in the last second
    double Jitter() const {
        return jitter;
    }
    int RecentRollback() const {
        return *std::max_element(backBy.begin(), backBy.end());
    }
    int Ping() const; // the time a packet takes there and back (ms)
    // Both players' controls `frames` after the frame just run, as far as they are known (this side's up to the input delay,
    // the other's as they have come), or as they were last: for run-ahead's frames, which are put back and never sent
    void ControlsAhead(int frames, uint16_t players[2]) const;
    // Whether the other side is reached through a relay (this side's or theirs): RELAY by the ping
    bool Relayed() const;
    // Whether this machine's router gives each place it sends to a port of its own (a "symmetric" or carrier-grade
    // NAT: two STUN servers saw two ports): then only the router's forward or the relay can reach it. -1: not known
    int StrictNetwork() const {
        return strict;
    }
    int TheirDelay() const {
        return theirDelay;
    }
    int Delay() const {
        return delay;
    }
    // The side this player wanted (Preferred side: 0 none, 1 player 1, 2 player 2), and whether the host's welcome said the
    // sides were given by what each wanted (it always does; an older host would leave it be)
    int SideWanted() const {
        return settings.side;
    }
    bool SidesByPreference() const {
        return sidesByPreference;
    }
    int Local() const { // this side's player (0: player 1)
        return local;
    }
    // Each tick: what has come in, sent again what has not been taken; false if the next frame must wait
    bool Ready(uint64_t frame);
    // Each tick while the match is on but this side is not yet running its frames (getting the game ready: the
    // cartridge's key, Naomi::StartupReady): what has come in taken, and this side's controls (none yet) sent every
    // tenth of a second, so that the other side, waiting for them, still hears from this one. False once it has ended
    bool Hold();
    // The frame, with this side's player's controls: rollback first if a guess was wrong, then the frame itself
    void Frame(NetGame &game, uint16_t controls, bool hold = false);
    // (Early frame's, port/early_frame.h: with `hold`, the frame's controls are not sent until SendHeld, and Amend may change
    // them until then: the frame run again with them, where there is no input delay)
    void Amend(NetGame &game, uint16_t controls);
    void SendHeld();
    // The set (first_to.h): its format (the host's online_first_to) and score, counted from the frames both sides have
    // the real controls for; and whether the match ended with it won (then both have agreed on the score)
    const FirstTo &Set() const {
        return set;
    }
    bool SetFinished() const {
        return setFinished;
    }
    // A set won and agreed on: the seconds left before the match closes (counted down on the screen, time for the
    // players to say their good games in the chat); 0 until then
    int SetClosingIn() const;
    static constexpr uint64_t kSetShownMs = 10000; // (how long the game stands still on the set's result)
    // Why the match is over ("" while it goes on); and whether that is a failure (a desync, the other side lost)
    std::string ended;
    bool failed = false;
    bool left = false, lost = false; // (... because the other side left, or went silent)
    void Leave(); // the match is over on this side: the other side is told
    void Report(bool last = false); // a line on how it is going (ping, rollbacks), every few seconds, to stderr
    // The two players' names (--net-name; the other's from the hello or the welcome): at most kNameMost letters
    static constexpr size_t kNameMost = 16;
    std::string Name(int player) const;
    // The chat: a line said to the other player, straight to them, sent again until they have it; and the lines that
    // have come from them since this was last asked, in order
    static constexpr size_t kChatMost = 60;
    void Say(const std::string &text);
    std::vector<std::string> TakeHeard();
    // For the report and the checks
    uint64_t Rollbacks() const {
        return rollbacks;
    }
    uint64_t Rerun() const {
        return rerun;
    }

private:
    friend struct NetplayTest; // (tests/netplay_test.cpp)
    Settings settings;
    // (the set: begun as the match is on, both sides with the host's format; its end said to the other side until both
    // have the same score, the host saying when it has the joining side's: then the winner is shown a moment, and the
    // match is over)
    FirstTo set;
    // Spectators (--net-spectators, --watch): the host sends each viewer the game as it was at a frame both players
    // have the real controls for, then those frames' controls (and every kHashEvery-th frame's hash, to check by) as
    // they come; a viewer runs them and has nothing of its own to send but acknowledgements. Its acknowledgements never
    // change the players' own, their rollback or their timing. The service tells the host who may watch (WatchService)
    static constexpr size_t kWatchFrames = 16384; // (some 4 minutes: the time its game may take to come, and how far behind it may be)
    // A viewer more than kWatchBehind frames behind the match runs up to kWatchFaster more for each it shows, until it is
    // kWatchLevel behind (what is left smooths out how unevenly the frames come)
    static constexpr uint64_t kWatchBehind = 90, kWatchLevel = 15;
    static constexpr int kWatchFaster = 3;
    static constexpr uint32_t kWatchWindow = 2048; // (the pieces of its game on their way at once, at most)
    static constexpr size_t kMostViewers = 8;
    struct WatchInput {
        uint16_t players[2] = {};
        uint32_t hash = 0;
    };
    struct Viewer {
        NetAddress address;
        std::string token;
        std::future<std::pair<uint32_t, std::vector<uint8_t>>> packing; // (the game at `start`, compressed on another thread)
        std::vector<uint8_t> welcome, state;
        uint32_t pieces = 0, start = 0, ack = 0, stateSize = 0;
        std::vector<uint8_t> had;      // (the pieces past `pieces` it has: a bit each, kWatchWindow of them)
        std::vector<uint64_t> pieceSent; // (when each piece went last)
        double rate = 16;              // (pieces each time: more while the players' ping stays where it was, fewer when it rises)
        std::array<uint32_t, FirstTo::kSaved> set{};
        uint64_t heard = 0, sent = 0;
    };
    std::deque<Viewer> viewers;
    std::vector<std::pair<std::string, NetAddress>> invitedViewers; // (token, address: the service's word)
    std::array<WatchInput, kWatchFrames> watchInputs{};
    uint64_t watchStart = 0, watchUpTo = 0, watchSent = 0, watchAsked = 0;
    std::string watchToken, watchNames[2];
    std::vector<uint8_t> watchState; // (a viewer's: the game it starts from, put in place by the first Frame)
    bool ViewerWaiting() const;
    std::vector<uint8_t> WatchAck() const;
    void WatchPacket(const uint8_t *data, size_t size, const NetAddress &from);
    void WatchCapture(NetGame &game, const rollback::State &state);
    void WatchSend();
    void WatchService();
    int peerTarget = 0;
    std::array<int, 2> peerScore{};
    bool peerReady = false, setFinished = false;
    uint64_t setSent = 0, setAgreed = 0;
    void BeginSet(NetGame &game);
    bool SetAgrees() const;
    void FinishSet();
    RelaySocket socket;
    std::vector<uint8_t> greeting; // (the hello or the welcome, sent again until answered)
    uint32_t build = 0;
    uint64_t began = 0, sent = 0;
    bool found = false; // (hosting: the other player has said hello)
    void Welcome(NetGame &game);
    int joinPort = 0;
    void StartAt(int frames);
    // The host's board memories, sent to the joining side in pieces (compressed)
    static constexpr size_t kChunk = 1024;
    std::vector<uint8_t> state;
    size_t stateSize = 0;
    uint32_t chunks = 0, chunksHad = 0;
    uint64_t chunkSent = 0;
    bool welcomed = false;
    std::vector<bool> had;
    // The introduction (online/)
    struct HttpAnswer {
        int status = 0;
        std::string body;
    };
    enum class Intro { Off, Stun, Asking, Polling, Done } intro = Intro::Off;
    std::string joinCode;
    std::future<std::vector<NetAddress>> stunLookup;
    std::vector<NetAddress> stunServers;
    std::array<uint8_t, 12> stunId{};
    uint64_t stunBegan = 0, stunSent = 0;
    std::string seenAs;
    // (each STUN server's answer, by stunServers' order: where it saw this socket's packets come from, "" until it
    // answers; and when the first came. Two that differ: a strict router, StrictNetwork)
    std::vector<std::string> stunSeen;
    uint64_t stunFirst = 0;
    int strict = -1;
    bool stunSaid = false; // (the network check's end said in the log)
    // (the relay: its server and credentials, asked of the service (GET /v1/relay) as STUN is; then the allocation,
    // waited for a moment before the addresses are said. Settings::relay)
    struct RelayGrant {
        bool ok = false;
        std::vector<NetAddress> servers;
        std::string where, user, password, why;
    };
    std::future<RelayGrant> relayLookup;
    bool relayAsked = false, relayTold = false, relaySaid = false;
    uint64_t relayAskedAt = 0, relayStartedAt = 0;
    uint64_t relayNoted = 0, relayHeard = 0; // (the last "through a relay" said to the other side, and heard from it: kRelay)
    // (the router's forward (portmap.h): asked for on another thread as the STUN servers are, waited for as long as
    // they are, and taken away as the match is over)
    std::future<portmap::Mapping> forwardLookup;
    portmap::Mapping forward;
    bool forwardTold = false;
    static constexpr uint64_t kRelayAfter = 3000; // (ms the direct ways are given before the relay's is tried too)
    uint64_t candidatesAt = 0; // (hosting: when the joining side's addresses were told)
    // (the match is on: the way the other side is reached, to the log; and once more if that changes, or the other
    // side says it reaches this one through its relay)
    std::string reachedSaid;
    void SayReached();
    std::future<HttpAnswer> asking, watchAsking; // (watchAsking: hosting with spectators, who may watch)
    uint64_t askedAt = 0, codeAt = 0;
    std::string secret, invitation, gameId, gameName;
    std::string crossed;                       // (hosting, invited: "crossed": the code of the invited player's match to join instead: Crossed())
    std::array<int, 2> earlies{-1, -1};        // (each player's Early frame: EarlyOf)
    bool widescreenOff = false;                // (widescreen off for the match, the other player having it off: WidescreenOff)
    std::string hostFeatures, hostSet; // (hosting: the welcome's features and set, for the viewers' own welcomes)
    std::vector<NetAddress> candidates;
    uint64_t punchedAt = 0;
    bool Introduce(uint64_t now, std::string &error);
    bool TakeStun(const uint8_t *data, int size, const NetAddress &from);
    // (hosting, waiting: a STUN server asked every 15 seconds, or the router forgets the port the other player is told;
    // when the answer is another address, `moved`: the service is told it, with the same code)
    NetAddress seenBy; // (the server seenAs is from)
    bool keeping = false, moved = false;
    uint64_t joinedAt = 0; // (hosting: when the service said someone joined)
    void AskStun(uint64_t now);
    void KeepOpen(uint64_t now);
    void Renew(); // (the same code asked for again)
    // (joining by a code) the host's packet came from an address the service didn't say: a strict router gives each
    // place it sends to a port of its own, so this is the port that reaches the host from here. The hello goes there too
    size_t learned = 0;
    void Punched(const NetAddress &from);
    std::string Addresses() const;
    NetAddress peer;
    // One player is heard from several addresses: its own, and the relay's (the same packet sent each way, and the way back
    // changes once a direct one is heard). So a packet from another address than `peer` may still be the other side's:
    // hosting, from any that a hello or an ack with its number came from; joining, from any of the host's. `peer` goes
    // there, as that is the way its packets now come
    uint32_t ourId = 0, theirId = 0; // (joining: this copy's number, in its hello and acks; hosting: theirs, 0 none)
    std::vector<NetAddress> theirs;  // (hosting: the joined player's addresses)
    bool answered = false;           // (hosting: they have said they have the welcome)
    bool peerMoved = false;
    void Belongs(const NetAddress &from);
    bool Theirs(const NetAddress &from); // (whether the other side's; `peer` moved there)
    void Forget();                       // (hosting: the joined player gone before the match began)
    const char *WayOf(const NetAddress &from) const;
    int local = 0, remote = 1;
    bool sidesByPreference = false; // (SidesByPreference: as the host's welcome said)
    // (hosting) the sides from what each player wants: this side's `settings.side` and the joining side's; sets local and remote
    void PickSides(int theirs);
    int delay = kDefaultDelay, theirDelay = 0; // (each player's own)
    std::array<uint16_t, kInputs> localInput{}, remoteInput{};
    uint64_t localUpTo = 0, remoteUpTo = 0, remoteAck = 0, remoteFrame = 0;
    bool holding = false; // (Frame's `hold`: localUpTo a frame short of the controls there are)
    struct Kept {
        rollback::State state;      // the game before the frame
        uint16_t used = 0;          // the other side's controls it was run with
        uint32_t hash = 0;          // the game after it (when hashed)
        uint64_t stateAt = UINT64_MAX; // (the frame `state` is the game before, in the frames as they now are)
        FirstTo::Frame result;         // (the match's result after it: run again in a rollback, counted once confirmed)
    };
    std::array<Kept, kKept> kept;
    uint64_t confirmed = 0, current = 0;
    std::map<uint64_t, uint32_t> ourHashes, theirHashes;
    uint64_t lastHashFrame = 0;
    uint32_t lastHash = 0;
    double ahead = 0, theirAhead = 0;
    int waitTicks = 0;
    uint64_t waitedAt = UINT64_MAX;
    uint32_t echo = 0;
    uint64_t echoAt = 0;
    double ping = -1; // (none yet)
    bool catchingUp = false; // (a viewer: kWatchBehind)
    double leastPing = -1; // (the players' ping at its best: a spectator's game is sent slower when it rises, WatchSend)
    double jitter = 0; // (how far from the ping packets come, on average: ms)
    std::array<uint8_t, 60> backBy{}; // (the frames run again in each of the last 60: the network stats)
    uint64_t lastHeard = 0;
    uint64_t rollbacks = 0, rerun = 0, waits = 0, lastReport = 0, reportedRollbacks = 0;
    int mostRerun = 0;
    double worst = 0;
    uint64_t over = 0;
    struct Late {
        uint64_t due;
        NetAddress to;
        std::vector<uint8_t> data;
    };
    std::deque<Late> late;
    uint64_t random = 0x2545F4914F6CDD1Dull;
    std::string theirName;
    std::deque<std::pair<uint32_t, std::string>> unheard;
    uint32_t said = 0, heardUpTo = 0;
    uint64_t saidAt = 0;
    std::vector<std::string> heard;
    void SendChat(uint64_t now);
    void Send(const std::vector<uint8_t> &packet);
    void SendTo(const NetAddress &to, const std::vector<uint8_t> &packet);
    // (... an answer to the packet last received, the way it came: through this side's relay, or straight)
    void Reply(const NetAddress &from, const std::vector<uint8_t> &packet);
    void SendInputs();
    uint64_t inputsSent = 0; // (ms: when they last were)
    void Pump();
    void TakeAll(); // (what has come from the other side, taken)
    uint64_t heldSent = 0; // (Hold: when this side's controls were last sent)
    void Take(const uint8_t *data, size_t size, uint64_t arrived = 0); // (when it came to this machine; 0: now)
    void Run(NetGame &game, uint64_t at, bool drawing);
    void Compare();
};

// The features online play leaves as they are for each player (how the picture is drawn), takes from the host
// (what changes play), or turns off (training and its readouts)
enum class NetShare { Own, Host, Off };
// What a settings page's features are, online; nothing for a page not in the table (a mistake: its features would be off
// in a match without a word, so the checks fail on one)
std::optional<NetShare> NetPage(const std::string &category);
NetShare NetShared(const std::string &name, const std::string &category);

} // namespace naomicomp
