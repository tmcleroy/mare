// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp; from cps2recomp (and the author's CPS-3 toolkit, not yet public).
//
// Online play (docs/ONLINE.md): two copies of the game, one on each player's machine, each running the whole game
// with both players' controls, the game's own two-player mode. Each side sends the other its own player's controls,
// frame by frame, over UDP. A frame does not wait for the other side's: until they come they are guessed (as they
// last were), and when they come and a guess was wrong, the game is put back and run on again with the real ones,
// unseen and unheard (rollback). Neither side is ahead of the other's controls by more than kMostAhead frames: past
// that, it waits.
//
// The rollback here is run-ahead's way of keeping the game (frontend/hw_*.h: the board kept, and a CV1000's VRAM by the
// areas written since, on the GPU or in the software blitter), made exact: the sound chips run on in the frames run
// again, so a game that reads them sees what the other side's saw. One moment is kept, the anchor: the game before
// the first frame whose other player's controls are only guessed. A wrong guess puts the game back to the anchor and
// runs the frames since again; the anchor moves on to the newest frame that has both players' real controls.
//
// --host [PORT] waits for the other player; --join ADDRESS[:PORT] or --join CODE goes to them. The host is player 1.
// Before the first frame the two make sure they are the same game and build, and the joining side takes the host's
// game as it is at the board's reset (with the host's EEPROM: the board settings, difficulty and the like) and the
// features that change play (the Game page's: free play, the slowdown); the training tools and cheats stay off.
// Every second each sends the other a hash of the game as it was at a frame both have the real controls for; if the
// two differ, the games have come apart (a desync), and the match stops, saying so.
//
// Connecting, as cps2recomp's: each side asks two STUN servers where the internet sees its socket (and says when the
// two saw different ports: a strict router), asks the home router to forward a port to it (UPnP or NAT-PMP,
// portmap.h), and asks the service for a relay (a TURN server's address of its own, turn_client.h); all of these and
// its home network's addresses are told to the other side, which sends to every one. Whatever answers first is used:
// directly wherever that works, and the relay only for a side that is heard through nothing else (RELAY by the ping
// then). The log says which way each side was reached.
#pragma once

#include "first_to.h"
#include "portmap.h"
#include "turn_client.h"
#include "../recomp-common/launcher/src/online.h"

#include <array>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <future>
#include <map>
#include <string>
#include <vector>

namespace recomp {
struct FeatureInfo;
}

namespace port {

// What online play asks of the game (frontend/main.cpp)
struct NetGame {
    virtual ~NetGame() = default;
    virtual std::string GameId() const = 0; // (game.cfg's id)
    virtual std::string Title() const = 0;
    virtual uint32_t Build() const = 0; // what both sides must have the same of (the set's program and the translations)
    // The game as it is, whole (the board's own save state), and such a state taken as this side's
    virtual void KeepState(std::vector<uint8_t> &out) = 0;
    virtual bool PutBackState(const std::vector<uint8_t> &in) = 0;
    // (hosting from the game's own play) the match begins from the board's reset: the board made anew
    virtual void MatchComing() = 0;
    // Reset game (Netplay::AskReset): the board made anew and run to the title as the match begins, on both sides at the
    // same frame, with no moment kept (the rollback's keeps are of the old board)
    virtual void Reset() = 0;
    // The features (runtime/game.h's AllFeatures, by index): as they are now, and set for the match only
    virtual int Feature(size_t index) const = 0;
    virtual void SetFeatureForNow(size_t index, int value) = 0;
    // Rollback: the game kept exactly as it is now, in one of two places (`which`: 0 or 1; the anchor and the next
    // one), put back to one (which stays kept), or one let go; and a frame run with both players' controls (`shown`:
    // the newest frame, seen and heard; otherwise unseen and unheard)
    virtual void Keep(int which) = 0;
    virtual void BackTo(int which) = 0;
    virtual void Drop(int which) = 0;
    virtual void KeepEarly() {}
    virtual void BackEarly() {}
    virtual void DropEarly() {}
    virtual void Step(const uint16_t players[2], bool shown) = 0;
    virtual uint32_t StateHash() = 0;
    // The two-player game on, after the frame just run (a fighting game's: the sets are counted from it, first_to.h)
    virtual bool HasVersus() const { return false; }
    virtual mare::Versus Versus() { return {}; }
    // Save all replays (frontend/play_keeper.h): whether a match is to be kept from here; then the game as place `which`
    // has it, `back` frames before the one about to run, every frame before it confirmed; and in order from there each
    // frame both sides have the real controls for
    virtual bool WantsStart() { return false; }
    virtual void StartKept(int, uint64_t) {}
    virtual void Confirmed(const uint16_t[2]) {}
    virtual double FrameSeconds() const = 0; // (the board's frame)
    // The most frames run on guessed controls before waiting (at most kMostAhead): fewer where a frame run again costs
    // more (a CV1000's)
    virtual int MostAhead() const = 0;
};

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
    int LocalPort() const; // (the port it was given)
    static bool Resolve(const std::string &host, int port, NetAddress &address, std::string &error, bool fourOnly = false);
    // "ADDRESS", "ADDRESS:PORT", an IPv6 address, or "[IPv6]:PORT": the address and the port (`port` unless said)
    static void Split(const std::string &text, std::string &host, int &port);
    void Send(const NetAddress &to, const uint8_t *data, size_t size);
    // A packet that has come (its size), or -1 for none yet
    int Receive(uint8_t *data, size_t size, NetAddress &from);
    bool Six() const {
        return six;
    }
    // (a name for the log: the first send the system refused is said, with why)
    const char *name = "the game's";

private:
    intptr_t handle = -1;
    bool six = false; // (IPv6, and IPv4 through it)
    bool sendRefusedSaid = false;
};

// The match's socket: a UdpSocket, and the relay when there is one (turn_client.h). Packets to the other side go to it
// directly, unless it was only ever heard through the relay (its packets came to the relayed address), or `only`
// (--net-relay only): then they go wrapped to the relay server. The server's own answers are kept here; a packet of the
// other side's that came through it is given out as from that side.
class RelaySocket {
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
    int Receive(uint8_t *data, size_t size, NetAddress &from);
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
    // An address reached through the relay stays so though a packet of its comes straight (that way may only work one way),
    // until it is let go: the direct way tried there and back (Netplay::TryDirect)
    void Keep(const NetAddress &peer, bool onRelay);
    // Straight to it, never through the relay (nothing in `only`)
    void SendDirect(const NetAddress &to, const uint8_t *data, size_t size);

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
    int wrapsSaid = 0, dataSaid = 0, directSaid = 0; // (MARE_NET_DEBUG: the first packets through the relay, said)
    std::vector<NetAddress> direct, relayed, kept; // (addresses heard directly, and through the relay; Keep's)
    void Tick();
};

class Netplay {
public:
    static constexpr int kDefaultPort = 7845;
    // The packets' layout (2: each player's own autofire in the hello and the welcome); two copies must have the same
    // to play, and the lobby shows only matches of this one (the launcher asks with it too)
    static constexpr int kProtocol = 5; // (5: spectators and sets; 3: each packet of controls says the sender's Reset game, and how many have been done; 4: the hello says the side its player wants, Preferred side, and the welcome which player the joining side is)
    // The number said to the introduction service for kProtocol, which lists a lobby's matches and a waiting room's
    // players by it: this toolkit's own (4000 and up; the CPS-3 toolkit's are 3000 and up, cps2recomp's under 100), so that its
    // lobby and waiting room are its games' alone, though the service is the same
    // (naomi/port/netplay.h says the same number: change both, or the lobby loses the NAOMI games)
    static constexpr int kLobbyProtocol = 6000 + kProtocol;
    static_assert(kLobbyProtocol == 6005, "naomi/port/netplay.h's kLobbyProtocol, too");
    static constexpr int kMostAhead = 8;   // frames run on guessed controls at most
    // The anchor is moved on, without a wrong guess, once it is this many frames behind (the frames since run again)
    static constexpr int kAnchorMost = 12;
    // ... and, with every frame before the newest confirmed, moved on to it when it is this many behind
    static constexpr int kAnchorEvery = 4;
    static constexpr int kInputs = 128;    // controls kept, each side's
    static constexpr int kHashEvery = 60;  // frames between the hashes compared
    static constexpr int kDefaultDelay = 0; // frames a player's own controls are held back (more: fewer rollbacks)
    // The introduction service (online/): a host gets a code from it, and a player joining by the code is told where
    // the host is, and the host where they are; the two then reach each other directly
    static constexpr const char *kService = "https://mare-online.tmcleroy.workers.dev";
    static const char *Service() { // (MARE_NET_SERVICE: another, for the checks: online/dev-service.mjs)
        const char *value = std::getenv("MARE_NET_SERVICE");
        return value && *value ? value : kService;
    }

    // What --host, --join and the --net-* options asked for
    struct Settings {
        bool hosting = false;
        // (--watch CODE: a viewer of a running match, controlling no player; --net-spectators: hosting, viewers allowed)
        bool watching = false, spectators = false;
        std::string address; // (joining: the host's)
        int port = kDefaultPort;
        int delay = kDefaultDelay;
        std::string service = Service(); // (--net-service URL; "off": none, the host's address only)
        // (--net-relay on|only|off: 0 the relay the service offers, beside the direct addresses; 1 only the relay, every
        // packet through it (to try it); -1 none. MARE_NET_RELAY="HOST:PORT[,HOST:PORT] USER PASSWORD": that
        // server, not the service's)
        int relay = 0;
        // (--net-forward on|off: the home router asked to forward a port to the game, by UPnP or NAT-PMP (portmap.h),
        // the address outside it made told with the rest)
        bool forward = true;
        bool lan = true; // (--net-lan off: the match not said on this network)
        std::string renewCode, renewSecret; // (hosting again after the other player left: the code they know, kept)
        bool listed = false;  // (--net-list) the match in the lobby: on the Online card's list of open matches
        std::string name;     // (--net-name) ... under this name
        // (--net-invite TO:FROM, --net-invite-name NAME) hosting: a player in the launcher's waiting room (online/)
        // invited to the match, by their id, from this player's (named `name`); the invited player's name, as said
        std::string invite, from, inviteName;
        // (an in-game menu's Host a match, as cps2recomp has; not in spelunkomp's yet) hosting while the game is the
        // player's own, offline, features and all; when someone comes the match begins from the board's reset with the
        // match's (NetGame::MatchComing)
        bool solo = false;
        // (tests: each packet sent late by this many ms, give or take `jitter`, and this many in a hundred lost)
        int fakeLag = 0, fakeJitter = 0, fakeLoss = 0;
    };
    explicit Netplay(const Settings &settings) : settings(settings) {}
    ~Netplay(); // (the router's forward taken away)
    // The socket, the other side found and agreed with (blocks until then; false and `error` if it did not go)
    bool Connect(NetGame &game, std::string &error);
    // ... or a step at a time, for a window that shows the wait: Begin, then Waiting each tick until it is not 0 (1:
    // the match is on; -1: it did not go, as `error` says)
    bool Begin(NetGame &game, std::string &error);
    int Waiting(NetGame &game, std::string &error);
    std::string waiting; // what is being waited for ("Waiting for the other player...")
    std::string code;    // (hosting) the match's code, once the service has given one, as said ("K7Q-M2X")
    const std::string &Secret() const {
        return secret;
    }
    bool Hosting() const {
        return settings.hosting;
    }
    bool Listed() const {
        return settings.listed;
    }
    // (hosting, --net-invite) the invited player, by name, and what came of it: "" (waiting for them), "declined", or
    // "away" (they couldn't be given it: gone from the waiting room)
    const std::string &Invited() const {
        return settings.inviteName;
    }
    const std::string &Invitation() const {
        return invitation;
    }
    // (hosting, --net-invite) "crossed": the invited player had invited this one to the same game first; the code of their
    // match, which this game joins instead of waiting for them (else empty)
    const std::string &Crossed() const {
        return crossed;
    }
    // (hosting) someone has come, and is being sent the game: the game waits for them now
    bool Found() const {
        return found;
    }
    // This machine only watches the match (--watch): it plays no frame of its own, and runs the players' confirmed
    // controls as the host sends them
    bool Watching() const {
        return settings.watching;
    }
    // The set: the host's format (online_first_to) and the games each has won, counted from the frames both sides' real controls are
    // known for; each player's games won in a row, rematches through; and the rematches begun
    const FirstTo &Set() const {
        return set;
    }
    int Streak(int player) const {
        return streak[static_cast<size_t>(player & 1)];
    }
    int Rematches() const {
        return rematches;
    }
    // The spectators watching the match: the host's own count, or as the host last said it in its controls
    int SpectatorCount() const;
    // The time a packet takes there and back (ms; the frame's wait for it to be read taken off), and how long since the
    // other side was last heard
    int Ping() const;
    // How far the times there and back differ from the ping, on average (ms); and the last whole second's rollbacks: how many, and
    // the most frames one went back (the Network stats readout, frontend/online.h)
    int Jitter() const;
    void Rollbacks(int &count, int &most);
    // Whether the other side is reached through a relay (this side's or theirs): RELAY by the ping
    bool Relayed() const;
    // Whether this machine's router gives each place it sends to a port of its own (a "symmetric" or carrier-grade
    // NAT: two STUN servers saw two ports): then only the router's forward or the relay can reach it. -1: not known
    int StrictNetwork() const {
        return strict;
    }
    int Delay() const {
        return delay;
    }
    uint64_t Silent() const;
    // This side's player (0: player 1)
    // The side this player wanted (Preferred side: 0 none, 1 player 1, 2 player 2), and whether the sides of this match were
    // given by what each wanted (not when the host's player was already in the game it played while it waited)
    int SideWanted() const {
        return wantedSide;
    }
    bool SidesByPreference() const {
        return sidesByPreference;
    }
    int Local() const {
        return local;
    }
    // Each tick: what has come in, sent again what has not been taken; false if the next frame must wait (the
    // other side's controls are too far behind, or this side is ahead of the other in time)
    bool Ready();
    // The match's frames run so far (the newest's number)
    uint64_t Frames() const {
        return current;
    }
    // (tests: --net-hashes FILE) each confirmed frame's hash, a line each, as the frames become confirmed
    FILE *hashFile = nullptr;
    // (tests: --net-log FILE) every confirmed frame's controls, both players', and its hash (dearer: every frame hashed)
    FILE *controlsLog = nullptr;
    // The frame, with this side's player's controls: rollback first if a guess was wrong, then the frame itself
    void Frame(NetGame &game, uint16_t controls, bool hold = false);
    bool Amend(NetGame &game, uint16_t controls);
    void SendHeld();
    bool ShownFrame(uint16_t players[2]) const;
    // Before the match's first frame, while the game runs frames of its own (the boot, run unseen on both sides): this
    // side's controls so far sent and the other side's taken, so neither thinks the other has gone
    void KeepAlive();
    // Why the match is over ("" while it goes on); and whether that is a failure (a desync, the other side lost)
    std::string ended;
    bool failed = false;
    bool left = false, lost = false; // (... because the other side left, or went silent: a window waits for them again)
    // The match is over on this side: the other side is told
    void Leave();
    // A line on how it is going (ping, rollbacks), every few seconds, to stderr
    void Report(bool last = false);
    // The features each player has their own that change the controls the game is given (autofire, the Controls page:
    // runtime/board_settings.h): this side's are sent in the hello or the welcome, and the other side's come in it, so
    // both sides put each player's in the same way on the same frames (NetGame::Step's controls are as held). Theirs:
    // every feature's value, AllFeatures' order, 0 but these
    static bool PlayersOwn(const std::string &featureName);
    // Whether a feature is each player's own (what is shown or heard, this machine's, the controls'): one that is not
    // changes the game or is set for both (a replay file keeps those: frontend/main.cpp)
    static bool OwnFeature(const recomp::FeatureInfo &feature);
    const std::vector<int> &TheirFeatures() const {
        return theirFeatures;
    }
    // The two players' names (--net-name; the other's from the hello or the welcome), as the screen shows them: at
    // most kNameMost letters ("" for none given)
    static constexpr size_t kNameMost = 16;
    std::string Name(int player) const;
    // The chat (cps2recomp issue #196): a line said to the other player, straight to them (never through the service), sent
    // again until they have it; and the lines that have come from them since this was last asked, in order
    static constexpr size_t kChatMost = 60;
    void Say(const std::string &text);
    std::vector<std::string> TakeHeard();
    // Reset game, either player's (Esc's question): the board is made anew on both sides before the same frame, a few
    // frames on, so no rollback ever crosses it; both wait there for each other's controls. False if one is already
    // asked for (this player's or the other's: one reset does for both), or the match is over
    bool AskReset();
    // The resets done so far in the match, and the player who asked for the last (0: player 1)
    int Resets() const {
        return static_cast<int>(epoch);
    }
    int ResetBy() const {
        return resetBy;
    }

private:
    friend struct NetplayTest; // (tests/netplay_test.cpp)
    Settings settings;
    RelaySocket socket;
    // Matches on this network (launcher::LanBeacon): while the host waits its game says what it is, every second by a
    // broadcast and to a launcher that asks at its address, so that a launcher on the same network lists it and joins it
    // at its address without the online service. Not for a match made for an invited player
    launcher::LanBeacon lanBeacon;
    std::string LanWords() const;
    // (the handshake: the hello or the welcome, sent again until answered)
    std::vector<uint8_t> greeting;
    uint32_t build = 0;
    uint64_t began = 0, sent = 0;
    bool found = false; // (hosting: the other player has said hello)
    struct HttpAnswer {
        int status = 0; // (0: no answer)
        std::string body;
    };
    // Spectators (neogecomp's and cps2recomp's). A viewer is sent the game as it was at a frame whose earlier frames all
    // have both players' real controls, and then, in order, the real controls of every frame since, each in a packet that
    // says which frame it begins at and is sent again until the viewer says it has them. Its game then runs as the
    // players' do, with no guessing and no rollback, and every second's hash in the controls is compared with its own.
    // The viewers' packets never touch the players': their acknowledgements change nothing of the rollback.
    static constexpr size_t kWatchFrames = 4096;
    static constexpr size_t kMostViewers = 8;
    struct WatchInput {
        std::array<uint16_t, 2> players{};
        uint32_t hash = 0;  // (the game after the frame, on every kHashEvery'th frame: 0 for none)
        bool reset = false; // (Reset game was done before this frame)
    };
    struct Viewer {
        NetAddress address;
        std::string token;
        std::vector<uint8_t> welcome, state; // (made when the snapshot is: empty until then)
        uint32_t pieces = 0, start = 0, ack = 0;
        bool setDue = false; // (the welcome's last part, the set's counts before `start`, is still to be put on it)
        bool chosen = false; // (it answers from this address: one viewer may be heard at several at first)
        uint64_t heard = 0, sent = 0;
    };
    std::vector<Viewer> viewers;
    std::vector<std::pair<std::string, NetAddress>> invitedViewers; // (the service's: token and address of each)
    std::array<WatchInput, kWatchFrames> watchInputs{};
    std::vector<uint64_t> watchResets; // (the frames a Reset game was done before, not confirmed yet)
    uint64_t watchUpTo = 0, watchSent = 0, watchAsked = 0; // (a viewer: the frames it has the controls of)
    std::string watchToken;
    std::future<HttpAnswer> watchAsking;
    bool byeSaid = false;
    int spectatorsSaid = 0;
    std::string guestName; // (a viewer: the second machine's player's, the host's being theirName)
    void WatchHello();     // (a viewer: its hello, once it has its token)
    bool FromHost(const NetAddress &from) const;
    bool ViewersPacket(const uint8_t *data, int size, const NetAddress &from); // (true: taken)
    void WatchPacket(const uint8_t *data, size_t size, const NetAddress &from);
    void WatchAck();
    void WatchSend();
    void WatchService();
    void WatchSnapshot(NetGame &game, uint64_t at); // (the game as it is now, before frame `at`, for the viewers waiting)
    void ByeViewers();
    bool NeedsSnapshot() const;
    void FrameWatching(NetGame &game);
    void WatchFrame(NetGame &game, bool shown);
    // The welcome for one machine, and the game it begins from, packed. A viewer's also says the frame it begins at, and
    // the second player's name and own features
    void MakeWelcome(NetGame &game, bool forViewer, uint32_t start, std::vector<uint8_t> &welcomeOut, std::vector<uint8_t> &packed, size_t &rawSize);
    std::string OwnText(const std::vector<int> &values) const;
    void Welcome(NetGame &game); // (hosting: the welcome, and the game as it is, for the one who has come)
    int joinPort = 0;
    void StartAt(int frames);
    // The game as the match begins: the host's, sent to the joining side in pieces (compressed), which it takes as
    // its own; so the two begin exactly alike, the first time and after a reconnect
    static constexpr size_t kChunk = 1024;
    std::vector<uint8_t> state;   // (compressed)
    size_t stateSize = 0;         // (as it was)
    uint32_t chunks = 0, chunksHad = 0; // its pieces, and how many the other side has (hosting) or this side has (joining)
    uint64_t chunkSent = 0;
    bool welcomed = false;        // (joining: the welcome has come, the state is coming)
    std::vector<bool> had;        // (joining: the pieces that have come)
    // The introduction (online/): this side's address as the internet sees it (asked of STUN servers, from the
    // socket the match uses), then the service asked for a code (hosting) or the host's addresses (joining by code),
    // then (hosting) asked until someone has joined; then each side sends to the other's addresses (a host's
    // packets open the way through its router for the other's hello)
    enum class Intro { Off, Stun, Asking, Polling, Done } intro = Intro::Off;
    std::string joinCode; // (joining by a code: it, as typed)
    std::future<std::vector<NetAddress>> stunLookup;
    std::vector<NetAddress> stunServers;
    std::array<uint8_t, 12> stunId{};
    uint64_t stunBegan = 0, stunSent = 0;
    std::string seenAs; // ("IP:PORT")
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
    // A match on the relay goes on trying the direct way, as two routers may let it through once both sides have sent: every
    // second a kTry to each address the other side told, straight. One that is answered goes there and back, and this
    // side's packets move to it. Each says the match's code and which side it is from, so no other machine at the same home
    // address is taken for the other player
    void TryDirect(uint64_t now);
    bool TakeTry(const uint8_t *data, size_t size, const NetAddress &from); // (kTry or kTryBack: true, taken)
    bool FromPeer(const NetAddress &from) const;
    uint64_t triedAt = 0, onAt = 0;
    std::vector<NetAddress> theirs; // (the addresses a kTry of the other side's came straight from)
    std::future<HttpAnswer> asking;
    uint64_t askedAt = 0;
    uint64_t codeAt = 0; // (hosting: when the code was had, for how often it is asked about: Introduce)
    std::string secret;
    std::string invitation; // (hosting, --net-invite) what the service said came of it: Invitation()
    std::string crossed;    // (... "crossed": the code of the invited player's match to join instead: Crossed())
    std::vector<NetAddress> candidates; // the other side's addresses
    uint64_t punchedAt = 0;
    bool Introduce(const NetGame &game, uint64_t now, std::string &error);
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
    std::string Addresses() const; // (this side's, as JSON)
    NetAddress peer;
    int local = 0, remote = 1; // (this side's player and the other's: the host's, from Preferred side, in Waiting; the joining side's, from the welcome)
    int wantedSide = 0;        // (this player's Preferred side: 0 none, 1 player 1, 2 player 2)
    bool sidesByPreference = false; // (the sides of this match were given by what each wanted: the host's welcome says so)
    int delay = kDefaultDelay;
    std::array<uint16_t, kInputs> localInput{}, remoteInput{};
    uint64_t localUpTo = 0;  // this side's controls are known for the frames before this
    uint64_t remoteUpTo = 0; // ... and the other side's (all of them before it)
    uint64_t remoteAck = 0;  // the other side has this side's controls for the frames before this
    uint64_t remoteFrame = 0; // the frame the other side was on, last heard
    // Each frame's: the other side's controls it was last run with, and the game after it then (when hashed)
    std::array<uint16_t, kInputs> used{};
    std::array<uint32_t, kInputs> hashes{};
    uint64_t confirmed = 0;  // the frames before this were run with the other side's real controls
    uint64_t current = 0;    // the frame running now (the match's: 0 its first)
    uint64_t anchor = 0;     // the game is kept as it was before this frame (NetGame::Keep, in anchorAt)
    bool anchored = false;
    int anchorAt = 0;
    // The next anchor: the game kept before the newest frame while its guesses are still to be found right or wrong
    // (in the other place): right, and it is the anchor; wrong, and it is let go
    uint64_t next = 0;
    bool nextOn = false;
    std::string gameId, gameTitle;
    double frameSeconds = 1 / 60.0;
    int mostAhead = kMostAhead;
    std::map<uint64_t, uint32_t> ourHashes, theirHashes;
    uint64_t lastHashFrame = 0; uint32_t lastHash = 0; // (ours, sent with every packet)
    // Keeping time with the other side: how far ahead of it this side is (frames, averaged), and its own idea
    double ahead = 0, theirAhead = 0;
    int waitTicks = 0;
    uint64_t waitedAt = UINT64_MAX;
    // (ping)
    uint32_t echo = 0;       // the other side's time on its last packet
    uint64_t echoAt = 0;     // ... and when it came, ours
    double ping = 0, jitter = 0;
    uint64_t lastHeard = 0;  // (ms)
    // (for the report)
    uint64_t rollbacks = 0, rerun = 0, waits = 0, lastReport = 0, reportedRollbacks = 0, anchors = 0, frames = 0;
    int mostRerun = 0;
    uint64_t rollbackSecond = 0;             // (Rollbacks: the second counted, its rollbacks and their most frames,
    int rollbackCount = 0, rollbackMost = 0; //  and the last whole second's)
    int rollbackLastCount = 0, rollbackLastMost = 0;
    void RollbackSecond(uint64_t now);
    double rerunSeconds = 0, anchorSeconds = 0, shownSeconds = 0;
    uint64_t frontAnchors = 0; // (the time the frames run again, the anchors and the shown frames took)
    double worst = 0;  // the longest a frame took, its rollback with it (seconds)
    uint64_t over = 0; // ... and how many took longer than a frame's time

    // (tests: packets held back, and when they go)
    struct Late { uint64_t due; NetAddress to; std::vector<uint8_t> data; };
    std::deque<Late> late;
    uint64_t random = 0x2545F4914F6CDD1Dull;

    // Reset game: the frame this side asked for it to be done before, and the other side's (0: none; theirs is kept only
    // when it was asked in the same epoch, the resets done so far), the player who asked for the one done last
    uint32_t epoch = 0;
    uint64_t mineResetAt = 0, theirResetAt = 0;
    int resetBy = 0;
    uint64_t ResetAt() const; // (the frame the next reset is before: the sooner of the two asked, 0 for none)
    std::string theirName; // (the other player's, as it came)
    std::vector<int> theirFeatures; // (PlayersOwn: the other player's, as they came)
    std::string OwnFeaturesText(NetGame &game) const;
    void TakeTheirFeatures(const std::string &text);
    // (the chat: the lines said that the other side hasn't said it has, by number, and when they were last sent; the
    // number of lines heard, all before it, and those not taken yet)
    std::deque<std::pair<uint32_t, std::string>> unheard;
    uint32_t said = 0, heardUpTo = 0;
    uint64_t saidAt = 0;
    std::vector<std::string> heard;
    void SendChat(uint64_t now);

    // (the set: what the game said after each frame, as it was last run; and the counts before each confirmed frame, for a viewer)
    using SetCounts = std::array<uint8_t, FirstTo::kSaved + 2>;
    FirstTo set;
    std::array<int, 2> streak{};
    int rematches = 0;
    std::array<mare::Versus, kInputs> versus{};
    std::array<SetCounts, kInputs> setBefore{};
    SetCounts watchCounts{}; // (a viewer: the host's, from its welcome)
    SetCounts Counts() const;
    void BeginSet(NetGame &game);
    void CountSet(const mare::Versus &now, uint16_t first, uint16_t second);

    bool holding = false;
    std::array<uint16_t, 2> shownWith{};
    bool shownRan = false;

    void Send(const std::vector<uint8_t> &packet);
    void SendTo(const NetAddress &to, const std::vector<uint8_t> &packet);
    void SendInputs();
    void Pump();
    void Take(const uint8_t *data, size_t size);
    void Run(NetGame &game, uint64_t at, bool drawing);
    void Compare();
};

} // namespace port
