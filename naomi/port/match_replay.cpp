// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; from cps2recomp's port/match_replay.cpp.
//
// Match replays (match_replay.h): the files, keeping a match as it is played, and the viewer that plays one back.
#include "match_replay.h"
#include "kept_lately.h"
#include "log_later.h"
#include "../../frontend/kept_name.h"

#include "rollback.h"
#include "../machine/naomi.h"
#include "../runtime/game.h"
#include "../runtime/session.h"

#include <zlib.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <mutex>

using namespace naomicomp;

namespace port {

namespace {
    constexpr uint16_t kStart = 0x8000; // (the JVS bits': port/bindings.h)
    // (a replay's state: rollback.h's, of the save states' version, runtime/state.h)
    constexpr uint32_t kStateVersion = naomicomp::kStateVersion;

    struct Out {
        std::vector<uint8_t> bytes;
        void Raw(const void *p, size_t size) {
            const uint8_t *b = static_cast<const uint8_t *>(p);
            bytes.insert(bytes.end(), b, b + size);
        }
        void U32(uint32_t v) {
            const uint8_t b[4] = {static_cast<uint8_t>(v), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 24)};
            Raw(b, 4);
        }
        void U16(uint16_t v) {
            const uint8_t b[2] = {static_cast<uint8_t>(v), static_cast<uint8_t>(v >> 8)};
            Raw(b, 2);
        }
        void Text(const std::string &text) {
            U32(static_cast<uint32_t>(text.size()));
            Raw(text.data(), text.size());
        }
    };
    // (the pieces one after the other, as one: a state is not copied to be packed)
    bool Pack(std::initializer_list<const std::vector<uint8_t> *> pieces, std::vector<uint8_t> &packed, int level) {
        z_stream z{};
        if (deflateInit(&z, level) != Z_OK) {
            return false;
        }
        packed.clear();
        std::vector<uint8_t> out(size_t{1} << 18);
        size_t left = pieces.size();
        int state = Z_OK;
        for (const std::vector<uint8_t> *piece : pieces) {
            left--;
            z.next_in = const_cast<uint8_t *>(piece->data());
            z.avail_in = static_cast<uInt>(piece->size());
            do {
                z.next_out = out.data();
                z.avail_out = static_cast<uInt>(out.size());
                state = deflate(&z, left ? Z_NO_FLUSH : Z_FINISH);
                packed.insert(packed.end(), out.data(), out.data() + (out.size() - z.avail_out));
            } while (z.avail_out == 0);
        }
        deflateEnd(&z);
        return state == Z_STREAM_END;
    }
    bool Unpack(const uint8_t *packed, size_t packedSize, size_t rawSize, std::vector<uint8_t> &raw) {
        raw.resize(rawSize);
        uLongf size = static_cast<uLongf>(rawSize);
        return uncompress(raw.data(), &size, packed, static_cast<uLong>(packedSize)) == Z_OK && size == rawSize;
    }
    bool ReadAll(const std::string &path, std::vector<uint8_t> &data, size_t most = SIZE_MAX) {
        FILE *f = fopen(path.c_str(), "rb");
        if (!f) {
            return false;
        }
        fseek(f, 0, SEEK_END);
        const long size = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (size < 0) {
            fclose(f);
            return false;
        }
        data.resize(std::min(static_cast<size_t>(size), most));
        const bool ok = fread(data.data(), 1, data.size(), f) == data.size();
        fclose(f);
        return ok;
    }
    // A feature of the match's that a replay is played with (what changes play); the rest (how it is shown and heard,
    // the port's own aids, the viewer's switches, the training readouts) are the player's own while watching
    bool Shared(const recomp::FeatureInfo &f) {
        const std::string &c = f.category, &n = f.name;
        if (c == "Online" || c == "Sound" || c == kReplays || c == kReplayViewer || c == "Arcade monitor" || c == kSideArtPage || c == session::kBoxPage || (c == "Display" && n != "widescreen")) {
            return false;
        }
        static const char *const kOwn[] = {"run_ahead", "early_frame", "one_frame_less", "draw_at_once", "rewind", "rewind_countdown", "practice_point", "socd", "custom_soundtrack"};
        for (const char *own : kOwn) {
            if (n == own) {
                return false;
            }
        }
        for (const char *shown : kReplayReadouts) {
            if (n == shown) {
                return false;
            }
        }
        return true;
    }
    const std::vector<size_t> &SharedFeatures() {
        static const std::vector<size_t> list = [] {
            std::vector<size_t> made;
            for (size_t i = 0; i < AllFeatures().size(); i++) {
                if (Shared(AllFeatures()[i])) {
                    made.push_back(i);
                }
            }
            return made;
        }();
        return list;
    }
    double MsSince(std::chrono::steady_clock::time_point from) {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
    }
    int ValueOf(const std::vector<int> *features, const std::string &name) {
        const size_t at = FeatureIndex(name);
        return features && at < features->size() ? (*features)[at] : 0;
    }
} // namespace

MatchReplays::MatchReplays() {
    ownExtra = ExtraOf(JvsInputs{});
    Connect();
}

MatchReplays::Extra MatchReplays::ExtraOf(const JvsInputs &in) {
    static_assert(sizeof in.padAxes + sizeof in.aim + sizeof in.keys + sizeof in.keyModifiers == std::tuple_size_v<Extra>);
    Extra extra;
    uint8_t *to = extra.data();
    const auto put = [&to](const void *from, size_t size) {
        std::memcpy(to, from, size);
        to += size;
    };
    put(in.padAxes, sizeof in.padAxes);
    put(in.aim, sizeof in.aim);
    put(in.keys, sizeof in.keys);
    put(in.keyModifiers, sizeof in.keyModifiers);
    return extra;
}

void MatchReplays::ExtraTo(const Extra &extra, JvsInputs &in) {
    const uint8_t *from = extra.data();
    const auto take = [&from](void *to, size_t size) {
        std::memcpy(to, from, size);
        from += size;
    };
    take(in.padAxes, sizeof in.padAxes);
    take(in.aim, sizeof in.aim);
    take(in.keys, sizeof in.keys);
    take(in.keyModifiers, sizeof in.keyModifiers);
}

MatchReplays::~MatchReplays() {
    End();
    Flush();
}

// ---------------------------------------------------------------------------------------------------------------
// The files

bool MatchReplays::Write(const std::string &path, const Data &data) {
    Out head;
    head.Raw(kReplayMagic, 4);
    head.U32(data.format);
    head.Text(data.game);
    head.Text(data.version);
    head.U32(data.stateVersion);
    if (data.format >= 3) {
        head.U32(data.playsAs);
    }
    head.U32(static_cast<uint32_t>(data.when));
    head.U32(static_cast<uint32_t>(static_cast<uint64_t>(data.when) >> 32));
    head.U32(data.frames);
    head.U32(data.fought);
    head.U32(data.online ? 1 : 0);
    head.Text(data.label);
    head.U32(static_cast<uint32_t>(data.rounds.size()));
    for (const uint32_t round : data.rounds) {
        head.U32(round);
    }
    head.U32(static_cast<uint32_t>(data.features.size()));
    for (const auto &[name, value] : data.features) {
        head.Text(name);
        head.U32(static_cast<uint32_t>(value));
    }
    Out before, body;
    before.U32(static_cast<uint32_t>(data.state.size()));
    body.U32(static_cast<uint32_t>(data.changes.size()));
    for (const auto &[frame, pads] : data.changes) {
        body.U32(frame);
        for (const uint16_t pad : pads) {
            body.U16(pad);
        }
    }
    body.U32(static_cast<uint32_t>(data.hashes.size()));
    for (const auto &[frame, hash] : data.hashes) {
        body.U32(frame);
        body.U32(hash);
    }
    if (data.format >= 2) {
        body.U32(static_cast<uint32_t>(data.extras.size()));
        for (const auto &[frame, extra] : data.extras) {
            body.U32(frame);
            body.Raw(extra.data(), extra.size());
        }
    }
    std::vector<uint8_t> packed;
    if (!Pack({&before.bytes, &data.state, &body.bytes}, packed, 6)) {
        return false;
    }
    head.U32(static_cast<uint32_t>(before.bytes.size() + data.state.size() + body.bytes.size()));
    head.U32(static_cast<uint32_t>(packed.size()));
    const std::string temp = path + ".new";
    FILE *f = fopen(temp.c_str(), "wb");
    if (!f) {
        return false;
    }
    const bool ok = fwrite(head.bytes.data(), 1, head.bytes.size(), f) == head.bytes.size() && fwrite(packed.data(), 1, packed.size(), f) == packed.size();
    fclose(f);
    std::error_code ignored;
    if (!ok) {
        std::filesystem::remove(temp, ignored);
        return false;
    }
    std::filesystem::rename(temp, path, ignored);
    return !ignored;
}

bool MatchReplays::Read(const std::string &path, Data &data, bool headOnly, std::string &error) {
    std::vector<uint8_t> bytes;
    if (!ReadAll(path, bytes, headOnly ? kReplayHeadMost : SIZE_MAX)) {
        error = "Can't read " + path;
        return false;
    }
    ReplayIn in(bytes);
    data = {};
    if (!ReadReplayHead(in, data, error)) {
        return false;
    }
    const uint32_t rawSize = in.U32(), packedSize = in.U32();
    if (!in.ok) {
        error = "The recording's file is cut short.";
        return false;
    }
    if (headOnly) {
        return true;
    }
    std::vector<uint8_t> raw;
    if (packedSize > bytes.size() - in.at || !Unpack(bytes.data() + in.at, packedSize, rawSize, raw)) {
        error = "The recording's file is cut short.";
        return false;
    }
    ReplayIn body(raw);
    data.state.resize(body.U32());
    body.Raw(data.state.data(), data.state.size());
    const uint32_t changes = body.U32();
    for (uint32_t n = 0; n < changes && body.ok; n++) {
        const uint32_t frame = body.U32();
        Pads pads{};
        for (uint16_t &pad : pads) {
            pad = body.U16();
        }
        data.changes[frame] = pads;
    }
    const uint32_t hashes = body.U32();
    for (uint32_t n = 0; n < hashes && body.ok; n++) {
        const uint32_t frame = body.U32();
        data.hashes[frame] = body.U32();
    }
    const uint32_t extras = data.format >= 2 ? body.U32() : 0;
    for (uint32_t n = 0; n < extras && body.ok; n++) {
        const uint32_t frame = body.U32();
        Extra extra{};
        body.Raw(extra.data(), extra.size());
        data.extras[frame] = extra;
    }
    if (!body.ok) {
        error = "The recording's file is cut short.";
        return false;
    }
    return true;
}

bool MatchReplays::WriteOlder(const std::string &file, uint32_t stateVersion, const std::string &to, std::string &error) {
    Data data;
    if (!Read(file, data, false, error)) {
        return false;
    }
    if (!rollback::Renew(**naomi, data.state, data.stateVersion)) {
        error = "This build can't read the recording's state.";
        return false;
    }
    rollback::KeepAs(**naomi, data.state, stateVersion);
    data.stateVersion = stateVersion;
    data.format = 2;
    error = "Can't write " + to;
    return Write(to, data);
}

std::vector<MatchReplays::Entry> MatchReplays::List(const std::string &folder, const std::string &game) {
    std::vector<Entry> found;
    std::error_code ignored;
    if (folder.empty()) {
        return {};
    }
    for (const auto &file : std::filesystem::directory_iterator(folder, ignored)) {
        if (file.path().extension() != kReplayExtension) {
            continue;
        }
        Data data;
        std::string error;
        const std::string path = file.path().string();
        if (!Read(path, data, true, error)) {
            continue;
        }
        Entry entry;
        entry.path = path;
        entry.title = ReplayTitle(data);
        entry.when = data.when;
        const std::string why = data.game == game ? WhyNotPlayed(data) : "Of another game.", note = PlayedNote(data);
        entry.playable = why.empty();
        entry.detail = !entry.playable ? why : !note.empty() ? note : "Watch it, step through it and play on from it. The bar at the bottom shows the controls.";
        found.push_back(std::move(entry));
    }
    std::sort(found.begin(), found.end(), [](const Entry &a, const Entry &b) { return a.when > b.when; });
    return found;
}

// ---------------------------------------------------------------------------------------------------------------
// Keeping a match

bool MatchReplays::Matches() {
    return SaysRoundFought();
}

bool MatchReplays::On() const {
    return ValueOf(features, "match_replays") != 0;
}

uint32_t MatchReplays::Hash(const Data &of, uint32_t frames) const {
    return of.Whole() ? rollback::Hash(**naomi) : rollback::HashPart(**naomi, frames / kHashEvery);
}

// A round is fought, or a play is on. `pads`: the frame's, for a game that says neither
bool MatchReplays::Fighting(const Pads &pads, bool online) {
    if (SaysRoundFought()) {
        return RoundFought(**naomi);
    }
    if (ThisGame().playing) {
        return ThisGame().playing(**naomi);
    }
    const bool startNow = ((pads[0] | pads[1]) & kStart) != 0;
    const Extra extra = online ? touchExtra : ExtraOf((*naomi)->mie.inputs);
    const auto axis = [&extra](size_t n) { // (a stick at rest is seldom quite still)
        int16_t v = 0;
        std::memcpy(&v, extra.data() + n * 2, 2);
        return std::abs(static_cast<int>(v)) > 8000;
    };
    touched = pads[0] || pads[1] || pads != touchPads || axis(0) || axis(1) || axis(2) || axis(3) ||
              !std::equal(extra.begin() + 8, extra.end(), touchExtra.begin() + 8);
    touchPads = pads;
    touchExtra = extra;
    untouched = touched ? 0 : untouched + 1;
    begun = (begun && untouched < kUntouched) || (startNow && !startWas);
    startWas = startNow;
    return begun;
}

// The state for the next match's beginning brought up to now (`now`: whether or not it is time to again)
void MatchReplays::Ready(bool now) {
    if (!start) {
        std::lock_guard lock(spare->mutex);
        start = std::move(spare->state);
    }
    writing.erase(std::remove_if(writing.begin(), writing.end(),
                                 [](std::future<void> &one) { return one.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }),
                  writing.end());
    if (!start && writing.empty()) {
        start = std::make_unique<rollback::State>();
        now = true;
    }
    if (start && (now || ++sinceReady >= 30)) {
        sinceReady = 0;
        rollback::Keep(**naomi, *start);
    }
}

// The board gone back while a match is kept: what came after is no longer what led here. False: it is not the kept
// match's any more
bool MatchReplays::TakenBack() {
    const uint64_t frame = (*naomi)->frame, now = startedAt + made.frames;
    const bool back = rewound;
    rewound = false;
    if (frame == now) {
        return true;
    }
    if (!back || frame > now) {
        End(); // (frames run that were not seen here, as on the way to a boss)
        return false;
    }
    if (frame <= startedAt) {
        End(false);
        wasFighting = false; // (before its beginning: from here on again)
        return false;
    }
    made.frames = static_cast<uint32_t>(frame - startedAt);
    made.changes.erase(made.changes.lower_bound(made.frames), made.changes.end());
    made.extras.erase(made.extras.lower_bound(made.frames), made.extras.end());
    made.hashes.erase(made.hashes.upper_bound(made.frames), made.hashes.end());
    made.rounds.erase(made.rounds.lower_bound(made.frames), made.rounds.end());
    lastHeld = made.changes.empty() ? Pads{} : std::prev(made.changes.end())->second;
    lastExtra = made.extras.empty() ? Extra{} : std::prev(made.extras.end())->second;
    lastFought = std::min(lastFought, made.frames);
    made.fought = std::min(made.fought, made.frames);
    return true;
}

std::vector<std::pair<std::string, int>> MatchReplays::SharedNow() const {
    std::vector<std::pair<std::string, int>> now;
    for (const size_t i : SharedFeatures()) {
        now.push_back({AllFeatures()[i].name, i < features->size() ? (*features)[i] : 0});
    }
    return now;
}

void MatchReplays::Begin(const rollback::State *from, const std::string &label) {
    const auto began = std::chrono::steady_clock::now();
    if (getenv("NAOMICOMP_REPLAY_DEBUG")) {
        port::LogLine(stderr, "replay: a match begins (%s) at frame %llu\n", from ? "online" : "offline", static_cast<unsigned long long>((*naomi)->frame));
    }
    made = {};
    made.game = game;
    made.version = version;
    made.stateVersion = kStateVersion;
    made.playsAs = PlaysAs(game);
    made.when = static_cast<int64_t>(std::time(nullptr));
    made.online = from != nullptr;
    made.label = label;
    for (size_t i = 0; i < AllFeatures().size() && i < features->size(); i++) {
        made.features.push_back({AllFeatures()[i].name, (*features)[i]});
    }
    if (from) {
        rollback::Copy(*from, *start);
    } else {
        Ready(true);
        startedAt = (*naomi)->frame;
    }
    if (getenv("MARE_TOOL_TIMES")) {
        fprintf(stderr, "a play's start kept: %.1f ms\n", MsSince(began));
    }
    madeShared = SharedNow();
    lastFought = 0;
    lastHeld = {};
    madeFighting = false;
    recording = true;
}

void MatchReplays::Frame(const Pads &pads, bool fighting) {
    if (Matches() && fighting && !madeFighting && !made.online) {
        made.rounds.insert(made.frames); // (an online match's are found as it plays: its `fighting` is a few frames on)
    }
    madeFighting = fighting;
    if (made.frames == 0 || pads != lastHeld) {
        made.changes[made.frames] = pads;
        lastHeld = pads;
    }
    if (!made.online) {
        const Extra extra = ExtraOf((*naomi)->mie.inputs);
        if (made.frames == 0 || extra != lastExtra) {
            made.extras[made.frames] = extra;
            lastExtra = extra;
        }
    }
    if (fighting) {
        lastFought = Matches() || ThisGame().playing || touched ? made.frames : lastFought;
        made.fought++;
    }
}

bool MatchReplays::RanOut() const {
    return made.frames - lastFought > kQuiet || made.frames >= kLongest;
}

void MatchReplays::End(bool keep) {
    if (!recording) {
        return;
    }
    recording = false;
    begun = false;
    // (the match, and a moment after its last round; or after the last press, where nothing else says)
    const uint32_t frames = std::min(made.frames, lastFought + (Matches() || ThisGame().playing ? kTail : kUntouchedTail));
    made.frames = frames;
    made.changes.erase(made.changes.lower_bound(frames), made.changes.end());
    made.extras.erase(made.extras.lower_bound(frames), made.extras.end());
    made.hashes.erase(made.hashes.upper_bound(frames), made.hashes.end());
    // (a match somebody played: the attract show's fights have next to no input)
    if (!keep || folder.empty() || made.fought < kLeast || made.changes.size() + made.extras.size() < 20) {
        if (getenv("NAOMICOMP_REPLAY_DEBUG") || headless) {
            port::LogLine(stderr, "replay: not kept (keep %d, folder '%s', %u frames fought, %zu changes)\n", keep, folder.c_str(), made.fought,
                    made.changes.size());
        }
        made = {};
        return;
    }
    std::error_code ignored;
    std::filesystem::create_directories(folder, ignored);
    char stamp[32] = "";
    const std::time_t when = static_cast<std::time_t>(made.when);
    if (const std::tm *local = std::localtime(&when)) {
        std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", local);
    }
    std::string path = folder + stamp + kReplayExtension;
    for (int more = 2; std::filesystem::exists(path, ignored); more++) {
        path = folder + stamp + "-" + std::to_string(more) + kReplayExtension;
    }
    auto data = std::make_shared<Data>(std::move(made));
    made = {};
    // (written on a thread of its own: packing the state takes a moment)
    const std::string where = folder;
    auto write = [data, path, where, spare = spare, state = std::shared_ptr<rollback::State>(std::move(start))]() mutable {
        rollback::Whole(*state, data->state);
        {
            std::lock_guard lock(spare->mutex);
            spare->state = std::make_unique<rollback::State>(std::move(*state)); // (its room, for the next one)
        }
        if (!Write(path, *data)) {
            port::LogLine(stderr, "replay: cannot write %s\n", path.c_str());
            return;
        }
        port::LogLine(stderr, "replay: kept %s (%s, %zu rounds, %zu changes of the controls)\n", path.c_str(), ReplayLength(data->frames).c_str(),
                data->rounds.size(), data->changes.size());
        // (the oldest go, past kMost of them or kMostBytes; never the newest, nor one named otherwise: that one is the player's)
        std::vector<std::pair<std::string, uint64_t>> files;
        std::error_code error;
        for (const auto &file : std::filesystem::directory_iterator(where, error)) {
            if (file.path().extension() == kReplayExtension && port::KeptName(file.path().stem().string())) {
                std::error_code none;
                const uint64_t size = file.file_size(none);
                files.push_back({file.path().string(), none ? 0 : size});
            }
        }
        std::sort(files.rbegin(), files.rend()); // (named by their time: the newest first)
        uint64_t bytes = 0;
        for (size_t n = 0; n < files.size(); n++) {
            bytes += files[n].second;
            if (n && (n >= static_cast<size_t>(kMost) || bytes > port::kMostBytes)) {
                std::filesystem::remove(files[n].first, error);
            }
        }
    };
    if (headless) {
        write();
    } else {
        writing.push_back(std::async(std::launch::async, write));
    }
    if (said) {
        said("RECORDING SAVED");
    }
}

void MatchReplays::Jumped() {
    End();
    begun = false;
    wasFighting = true;
}

void MatchReplays::Flush() {
    for (std::future<void> &one : writing) {
        one.wait();
    }
    writing.clear();
}

void MatchReplays::Before(const Pads &pads, bool allowed) {
    if (playing) {
        return;
    }
    const bool on = allowed && On();
    if (!on && !On()) {
        start.reset(); // (its memory given back)
        std::lock_guard lock(spare->mutex);
        spare->state.reset();
    }
    if (recording && (!on || SharedNow() != madeShared)) {
        // (off, or what changes play changed: a match from here on, if a round is still fought)
        End();
        wasFighting = false;
    }
    if (recording) {
        TakenBack();
    }
    rewound = false;
    const bool fighting = on && Fighting(pads, false);
    if (recording && !Matches() && fighting && !madeFighting && made.changes.size() + made.extras.size() < 20) {
        End(false); // (what came before was the attract show's, nobody playing: kept from here)
        wasFighting = false;
        begun = fighting;
    }
    if (!recording && On() && (on || !start)) {
        Ready(false); // (while it starts up too)
    }
    if (!recording && fighting && !wasFighting && start) {
        Begin(nullptr, "");
    }
    wasFighting = fighting && (recording || wasFighting); // (the state not back from the last file yet: the next frame)
    if (recording) {
        Frame(pads, fighting);
    }
}

void MatchReplays::After() {
    if (!recording || playing) {
        return;
    }
    made.frames++;
    if (made.frames % kHashEvery == 0) {
        made.hashes[made.frames] = Hash(made, made.frames);
    }
    if (RanOut()) {
        End();
    }
}

void MatchReplays::Amend(const Pads &pads) {
    if (!recording || playing || made.frames == 0) {
        return;
    }
    const uint32_t at = made.frames - 1;
    Pads was = {};
    if (auto it = made.changes.upper_bound(at); it != made.changes.begin()) {
        was = std::prev(it)->second; // (the frame's own, or the last change before it)
    }
    Pads now = pads;
    now[0] = static_cast<uint16_t>(now[0] | (was[0] & 1)); // (its coin, as it was put in)
    made.changes.erase(at);
    Pads before = {};
    if (auto it = made.changes.upper_bound(at); it != made.changes.begin()) {
        before = std::prev(it)->second;
    }
    if (at == 0 || now != before) {
        made.changes[at] = now;
    }
    lastHeld = now;
    if (made.frames % kHashEvery == 0) {
        made.hashes[made.frames] = Hash(made, made.frames);
    }
}

// Online: the frames both sides have the real controls for. The game before the match's first is one Netplay kept
// (WantStates asks it to keep every frame's once a round is fought); a round fought is the game's as it is now, a few
// frames on, which is near enough for when the match ends
bool MatchReplays::WantStates() const {
    return !playing && !recording && On() && (pending || (SaysRoundFought() && RoundFought(**naomi)) || (ThisGame().playing && ThisGame().playing(**naomi)));
}

void MatchReplays::Confirmed(uint64_t frame, const uint16_t players[2], bool hashed, uint32_t hash, const naomicomp::rollback::State *before,
                             const std::string &label) {
    if (playing) {
        return;
    }
    if (!On()) {
        End();
        pending = false;
        return;
    }
    const bool fighting = Fighting(Pads{players[0], players[1]}, true);
    if (!recording) {
        Ready(false);
    }
    if (!recording && fighting && !wasFighting) {
        pending = true;
    }
    wasFighting = fighting;
    if (!recording && pending && before && start) {
        pending = false;
        if (fighting) {
            Begin(before, label);
            startedAt = frame;
        }
    }
    if (!recording) {
        return;
    }
    Frame(Pads{players[0], players[1]}, fighting);
    made.frames++;
    if (hashed) {
        made.hashes[made.frames] = hash; // (rollback::Hash after the frame, as offline)
    }
    if (RanOut()) {
        End();
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Playing one

bool MatchReplays::Play(const std::string &file, std::string &error) {
    Data data;
    if (!Read(file, data, false, error)) {
        return false;
    }
    if (const std::string why = data.game == game ? WhyNotPlayed(data) : "Of another game."; !why.empty()) {
        error = why;
        return false;
    }
    End();
    if (playing) {
        // (another one: the player's own game and features stay the ones kept)
        for (const auto &[i, value] : ownFeatures) {
            (*features)[i] = value;
        }
    } else {
        rollback::Keep(**naomi, ownState);
        ownFeatures.clear();
        for (const size_t i : SharedFeatures()) {
            if (i < features->size()) {
                ownFeatures[i] = (*features)[i];
            }
        }
    }
    std::vector<uint8_t> state = std::move(data.state);
    path = file;
    play = std::move(data);
    play.state.clear();
    // (an option newer than the recording: 0, as the games ran without it)
    for (const size_t i : SharedFeatures()) {
        if (i < features->size()) {
            (*features)[i] = 0;
        }
    }
    for (const auto &[name, value] : play.features) {
        const size_t i = FeatureIndex(name);
        if (i < features->size() && Shared(AllFeatures()[i])) {
            (*features)[i] = value;
        }
    }
    playing = true;
    if (!Matches()) {
        viewer.host.fighting = nullptr; // (marks a minute apart in place of rounds, and no frame data)
    }
    // (a state of an older version: read as it was written, and from here on as this build writes it)
    if (!rollback::Renew(**naomi, state, play.stateVersion) || !viewer.Open(std::move(state), play.frames, play.rounds, kFramesASecond, play.label, headless)) {
        // (a state this build can't read: the player's game back as it was)
        Stop(true);
        error = "This build can't read the recording's state.";
        return false;
    }
    port::LogLine(stderr, "replay: playing %s (%s, %zu rounds)\n", path.c_str(), ReplayLength(play.frames).c_str(), play.rounds.size());
    return true;
}

void MatchReplays::Stop(bool putBack) {
    if (!playing) {
        return;
    }
    playing = false;
    for (const auto &[i, value] : ownFeatures) {
        (*features)[i] = value;
    }
    if (putBack && !ownState.empty()) {
        rollback::PutBack(**naomi, ownState);
    }
    (*naomi)->aica.audio.clear();
    ownState.clear();
    ownState.shrink_to_fit();
    ownFeatures.clear();
    viewer.Close();
    forGood.reset();
    play = {};
    begun = false;
    wasFighting = true; // (the player's own game, back in the middle of whatever it was: not a match's beginning)
}

MatchReplays::Pads MatchReplays::PadsAt(uint32_t frame) const {
    auto it = play.changes.upper_bound(frame);
    return it == play.changes.begin() ? Pads{} : std::prev(it)->second;
}

// A frame of the replay, for the viewer: its own controls, or the player's for a side taken over
void MatchReplays::RunAt(uint32_t at, bool drawn) {
    Pads pads = at < play.frames ? PadsAt(at) : Pads{};
    for (int side = 0; side < 2; side++) {
        if (Taken(side)) {
            // (all but Start, which is the viewer's)
            pads[side] = static_cast<uint16_t>(ownNow[takenBy(side)] & 0xFFFEu & ~kStart);
        }
    }
    // (the controls that are no bits: as they were, or the player's own)
    const auto extra = play.extras.upper_bound(at);
    haveExtra = extra != play.extras.begin();
    extraNow = haveExtra && at < play.frames ? std::prev(extra)->second : ExtraOf(JvsInputs{});
    for (int side = 0; side < 2; side++) {
        if (handsOver && Taken(side) && handed[side] && RoundFought(**naomi)) {
            ThisGame().person(**naomi, side);
        }
    }
    run(pads, drawn);
}

// Who has the side about to be taken over: a person, online or having pressed anything on it all through; else the computer, in a
// fight that isn't two people's (nor a training session's, its dummy worked by the controls); else, out of fights, nobody
const char *MatchReplays::Refuses(int side) {
    handed[side] = false;
    if (play.online || std::any_of(play.changes.begin(), play.changes.end(), [side](const auto &change) { return (change.second[static_cast<size_t>(side)] & 0xFFFEu) != 0; })) {
        return nullptr;
    }
    if (!Matches()) {
        return side == 0 ? "P1 ISN'T IN THIS REPLAY" : "P2 ISN'T IN THIS REPLAY";
    }
    if (naomicomp::session::On() || (ThisGame().versus && ThisGame().versus(**naomi))) {
        return nullptr;
    }
    handed[side] = ThisGame().person != nullptr;
    return handed[side] ? nullptr : side == 0 ? "THE COMPUTER PLAYS P1 HERE" : "THE COMPUTER PLAYS P2 HERE";
}

int MatchReplays::Tick(uint32_t held, const uint32_t own[2]) {
    ownNow[0] = own[0];
    ownNow[1] = own[1];
    viewer.bar = static_cast<ReplayViewer::Bar>(std::clamp(ValueOf(features, "replay_bar"), 0, 2)); // (its choices' order)
    // (the frame meter and the frame data are along the bottom: the bar then goes up, out of their way)
    viewer.high = ValueOf(features, "replay_frame_meter") || ValueOf(features, "replay_frame_data");
    return viewer.Tick(held);
}

void MatchReplays::Give(JvsInputs &in) const {
    if (haveExtra) {
        ExtraTo(extraNow, in);
    } else {
        std::memset(in.padAxes, 0, sizeof in.padAxes);
        std::memset(in.keys, 0, sizeof in.keys);
        std::memset(in.keyModifiers, 0, sizeof in.keyModifiers);
    }
    JvsInputs own;
    ExtraTo(ownExtra, own);
    for (int side = 0; side < 2; side++) {
        if (Taken(side)) {
            const int by = takenBy(side);
            std::memcpy(in.aim[side], own.aim[by], sizeof in.aim[side]);
            std::memcpy(in.keys[side], own.keys[by], sizeof in.keys[side]);
            in.keyModifiers[side] = own.keyModifiers[by];
            if (side == 0) {
                std::memcpy(in.padAxes, own.padAxes, sizeof in.padAxes);
            }
        }
    }
}

void MatchReplays::ViewerValues(std::vector<int> &values) const {
    if (!playing) {
        return;
    }
    for (const char *shown : kReplayReadouts) {
        const size_t readout = FeatureIndex(shown), viewer = FeatureIndex(std::string("replay_") + shown);
        if (readout < values.size() && viewer < values.size()) {
            values[readout] = AnyTaken() ? (*features)[readout] : (*features)[viewer];
        }
    }
}

// The viewer's three readouts, each some of the game's
namespace {
    std::vector<size_t> ReadoutFeatures(ReplayViewer::Readout readout) {
        static const std::vector<const char *> kNames[] = {{"boxes", "hit_boxes"}, {"input_display"}, {"frame_meter", "frame_data", "damage", "stun_guard", "chain_readout"}};
        std::vector<size_t> found;
        for (const char *name : kNames[static_cast<int>(readout)]) {
            if (const size_t i = FeatureIndex(std::string("replay_") + name); i < AllFeatures().size()) {
                found.push_back(i);
            }
        }
        return found;
    }
} // namespace

void MatchReplays::Connect() {
    viewer.host.keep = [this](std::vector<uint8_t> &to) { rollback::Keep(**naomi, to); };
    viewer.host.putBack = [this](const std::vector<uint8_t> &from) { return rollback::PutBack(**naomi, from); };
    viewer.host.lately = std::make_shared<KeptLately>([this]() -> Naomi & { return **naomi; });
    // (the pages written since the last one kept for good: all of it put together on the thread that packs it)
    viewer.host.keepSoon = [this]() -> std::function<void(std::vector<uint8_t> &)> {
        if (!forGood) {
            forGood = std::make_shared<rollback::State>();
        }
        rollback::Keep(**naomi, *forGood);
        return [state = forGood](std::vector<uint8_t> &to) { rollback::Whole(*state, to); };
    };
    viewer.host.run = [this](uint32_t at, bool drawn) { RunAt(at, drawn); };
    viewer.host.inStep = [this](uint32_t frames) {
        const auto hash = play.hashes.find(frames);
        return hash == play.hashes.end() || hash->second == Hash(play, frames);
    };
    viewer.host.differs = [this] {
        if (said) {
            said("PLAYS DIFFERENTLY THAN RECORDED");
        }
    };
    viewer.host.fighting = [this] { return RoundFought(**naomi); };
    viewer.host.refuses = [this](int side) { return Refuses(side); };
    viewer.host.dropSound = [this] { (*naomi)->aica.audio.clear(); };
    viewer.host.has = [](ReplayViewer::Readout readout) { return !ReadoutFeatures(readout).empty(); };
    // (on: all of them are)
    viewer.host.on = [this](ReplayViewer::Readout readout) {
        for (const size_t i : ReadoutFeatures(readout)) {
            if ((*features)[i] == 0) {
                return false;
            }
        }
        return true;
    };
    viewer.host.set = [this](ReplayViewer::Readout readout, bool on) {
        for (const size_t i : ReadoutFeatures(readout)) {
            (*features)[i] = on ? 1 : 0;
        }
    };
}

// The viewer's bar as the readout's panels
void MatchReplays::Panels(std::vector<HudPanel> &panels, int width, int height, ReplayViewer::Type type) const {
    static std::vector<ReplayViewer::Picture> bar;
    if (!playing || !viewer.Draw(bar, width, height, type)) {
        return;
    }
    for (ReplayViewer::Picture &one : bar) {
        HudPanel panel{one.x, one.y, one.width, one.height};
        panel.pixels = std::move(one.pixels);
        panel.bar = one.width >= width;
        panels.push_back(std::move(panel));
    }
}

// ---------------------------------------------------------------------------------------------------------------
// The menu's Replays tab

namespace {
    // What a kept match's row does (kNothing: the row that says none are kept)
    enum MenuDo { kPlay, kRestart, kStop, kBack, kNothing };
} // namespace

void MatchReplays::AddToMenu(recomp::MenuConfig &config) {
    firstCommand = SIZE_MAX;
    rows.clear();
    list = List(folder, game);
    // (a tab of its own after Training: Save all replays, the Replay viewer page, the kept replays; Tabbed put the pages
    // as rows of the Game tab, as pages no tab has)
    const std::string about = std::string(Matches() ? "Your matches" : "Your plays") + ", saved to watch again, study and play on from.";
    bool have = false;
    for (recomp::MenuPage &page : config.pages) {
        if (page.name == kReplays) {
            page.description = about;
            page.counts = false;
            have = true;
        }
    }
    if (!have) {
        config.pages.push_back({kReplays, "", about, false});
    }
    config.pages.push_back({kReplayViewer, kReplays,
                            "What is shown over a recording.",
                            false});
    uint64_t bytes = 0;
    for (const Entry &entry : list) {
        std::error_code none;
        const uint64_t size = std::filesystem::file_size(entry.path, none);
        bytes += none ? 0 : size;
    }
    config.pages.push_back({kSavedMatches, kReplays,
                            list.empty() ? std::string()
                                         : std::to_string(list.size()) + (list.size() == 1 ? " recording, " : " recordings, ") + std::to_string((bytes + 500000) / 1000000) +
                                               " MB. The latest " + std::to_string(kMost) + " are kept, up to 300 MB.",
                            false});
    for (recomp::MenuTab &tab : config.tabs) {
        tab.rows.erase(std::remove_if(tab.rows.begin(), tab.rows.end(),
                                      [](const recomp::MenuRow &row) {
                                          return row.kind == recomp::MenuRow::Page && (row.title == kReplays || row.title == kReplayViewer);
                                      }),
                       tab.rows.end());
    }
    auto training = std::find_if(config.tabs.begin(), config.tabs.end(), [](const recomp::MenuTab &tab) { return tab.name == "Training"; });
    config.tabs.insert(training == config.tabs.end() ? config.tabs.end() : training + 1, recomp::MenuTab{kReplays, {kReplays, kSavedMatches}, {}});
    firstCommand = config.commands.size();
    std::set<std::string> names;
    for (size_t n = 0; n < list.size(); n++) {
        const Entry &entry = list[n];
        const bool now = playing && entry.path == path;
        // (each its own page: its name the title, kept apart from another of the same)
        std::string name = (now ? "> " : "") + entry.title;
        for (int more = 2; names.count(name); more++) {
            name = (now ? "> " : "") + entry.title + " (" + std::to_string(more) + ")";
        }
        names.insert(name);
        config.pages.push_back({name, kSavedMatches, now ? "Playing now. " + entry.detail : entry.detail, false});
        const auto add = [&](const std::string &title, const std::string &detail, MenuDo what) {
            config.commands.push_back({name, title, detail});
            rows.push_back({n, what});
        };
        if (!entry.playable) {
            add("Can't be played", entry.detail, kBack);
            continue;
        }
        add("Play", now ? "Go on watching from where it is." : "Watch it from its first frame.", kPlay);
        add("Restart", "Watch it again from its first frame.", kRestart);
        if (now) {
            add("Stop", "Stop watching: back to your own game, as it was before the recording.", kStop);
        }
        add("Back", "Back to the saved recordings.", kBack);
    }
    if (list.empty()) {
        config.commands.push_back({kSavedMatches, folder.empty() ? "No folder to save recordings in" : "No recordings yet",
                                   On() ? "Play (not in training): it's saved here when it's over."
                                        : "Turn on Save all recordings and play: it's saved here when it's over."});
        rows.push_back({SIZE_MAX, kNothing});
    }
}

bool MatchReplays::MenuCommand(size_t id, bool &close, bool &back, std::string &error) {
    close = back = false;
    if (firstCommand == SIZE_MAX || id < firstCommand || id - firstCommand >= rows.size()) {
        return false;
    }
    const Row row = rows[id - firstCommand];
    if (row.what == kNothing || row.entry >= list.size()) {
        return true;
    }
    const Entry entry = list[row.entry];
    const bool now = playing && entry.path == path;
    switch (row.what) {
    case kBack: back = true; return true;
    case kStop:
        Stop(true);
        close = true;
        return true;
    case kPlay:
        if (now) {
            viewer.GoOn();
            close = true;
            return true;
        }
        break;
    case kRestart:
        if (now) {
            viewer.Restart();
            close = true;
            return true;
        }
        break;
    default: return true;
    }
    if (!entry.playable) {
        error = entry.detail;
        return true;
    }
    close = Play(entry.path, error);
    return true;
}

} // namespace port
