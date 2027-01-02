// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Under Defeat: the game's features (games/undefeat/PROGRESS.md)
#include "undefeat.h"
#include "../../../recomp-common/menu_turn.h"

#include "../../../machine/naomi.h"
#include "../../../runtime/box_rows.h"
#include "../../../runtime/game.h"
#include "../../../runtime/session.h"
#include "../../../runtime/soundtrack.h"
#include "../../../runtime/training.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <utility>

namespace naomicomp {

namespace {
    namespace ud = undefeat;

    enum Feature { kFreePlay, kStraightToTitle, kStartStage, kStraightToBoss, kInfiniteShips, kInfiniteBombs, kUnhittable,
                   kHitBoxes, kInputDisplay, kScreen, kBoardDifficulty, kBoardStock, kMenuOrientation };

    // (the input display's names for the board's buttons 1 to 6)
    const char *const kButtonNames[6] = {"S", "B", "3", "4", "5", "6"};

    training::InputHistory g_inputs;
    bool g_straightToTitle = false;
    bool g_unhittable = false;
    // Straight to the boss: wanted (the switch), and under way (a game begun, run on unseen by the program,
    // Game::runOn, until its stage's boss music starts: AtAdxStart), with its frames so far and the scene before
    bool g_toBossWanted = false, g_toBoss = false;
    uint32_t g_toBossFrames = 0;
    uint8_t g_sceneWas = 0;
    constexpr uint32_t kToBossMost = 40000; // (frames: stage 1's boss comes at about 9,500)
    constexpr int kFirstBossSong = 9, kLastBossSong = 13; // (S1_BOSS.ADX to S5_BOSS.ADX in kMusicFiles)

    uint32_t Read32(Naomi &naomi, uint32_t address) {
        uint32_t v = 0;
        std::memcpy(&v, &naomi.ram[address & (SH4::kRamSize - 1)], 4);
        return v;
    }

    void Write32(Naomi &naomi, uint32_t address, uint32_t v) {
        std::memcpy(naomi.RamWrite(address, 4), &v, 4);
    }

    float ReadFloat(Naomi &naomi, uint32_t address) {
        float v = 0;
        std::memcpy(&v, &naomi.ram[address & (SH4::kRamSize - 1)], 4);
        return v;
    }

    uint8_t &Byte(Naomi &naomi, uint32_t address) {
        return *naomi.RamWrite(address, 1);
    }
    bool InRam(uint32_t address) {
        const uint32_t a = address & 0x1FFFFFFFu;
        return a >= 0x0C000000u && a < 0x0E000000u;
    }

    void Write16(Naomi &naomi, uint32_t address, uint16_t v) {
        std::memcpy(naomi.RamWrite(address, 2), &v, 2);
    }

    // Straight to the title: the warning's task finds its count at the end, so it ends this frame. Nothing kept outside
    // the board's memory (the switch is a setting)
    bool AtWarning(SH4 &cpu, void *context) {
        if (g_straightToTitle) {
            Write16(*static_cast<Naomi *>(context), cpu.R[4] + ud::kWarningCount, ud::kWarningEnd - 1);
        }
        return false;
    }

    // The custom soundtrack: a music file's number (kMusicFiles), or -1 for another (a voice)
    int MusicNumber(Naomi &naomi, uint32_t name) {
        if (!InRam(name)) {
            return -1;
        }
        char text[24] = {};
        for (uint32_t n = 0; n + 1 < sizeof text; n++) {
            text[n] = static_cast<char>(Byte(naomi, name + n));
            if (text[n] == 0) {
                break;
            }
        }
        for (int n = 0; n < static_cast<int>(std::size(ud::kMusicFiles)); n++) {
            if (std::strcmp(text, ud::kMusicFiles[n]) == 0) {
                return n;
            }
        }
        return -1;
    }
    // A stream started with a music file: that song asked for
    bool AtAdxStart(SH4 &cpu, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        const int song = MusicNumber(naomi, cpu.R[5]);
        if (song >= 0) {
            TheSoundtrack().Asked(song, naomi.frame);
        }
        if (song >= kFirstBossSong && song <= kLastBossSong) {
            g_toBoss = false; // (Straight to the boss: there)
        }
        return false;
    }
    // A stream stopped that was playing a music file: the music stopped
    bool AtAdxStop(SH4 &cpu, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        const uint32_t file = InRam(cpu.R[4]) ? Read32(naomi, cpu.R[4] + ud::kStreamFile) : 0;
        if (InRam(file) && MusicNumber(naomi, file + ud::kFileName) >= 0) {
            TheSoundtrack().Asked(-1, naomi.frame);
        }
        return false;
    }

    // The Board page: each setting as the board has it (the first choice) or as chosen, held in the game's copies
    // (undefeat.h, kSettings); the board's own memory and what its test menu shows are not changed, and the board's own
    // is put back when "As the board is set" is chosen again
    struct BoardSetting {
        uint32_t at;
        std::vector<uint8_t> values; // (the byte for each choice after the first)
    };
    const BoardSetting kBoardSettings[2] = {
        {ud::kSetDifficulty, {0, 1, 2}},
        {ud::kSetStock, {3, 4, 5}},
    };
    int16_t g_boardOwn[2] = {-1, -1};
    void BoardFrame(Naomi &naomi, const std::vector<int> &values) {
        for (int n = 0; n < 2; n++) {
            const size_t index = static_cast<size_t>(kBoardDifficulty + n);
            const int choice = index < values.size() ? values[index] : 0;
            for (uint32_t copy : ud::kSettings) {
                // (only once the game has its settings: the stamp before them, the board's memory read)
                if (Read32(naomi, copy - 4) != ud::kSettingsStamp) {
                    continue;
                }
                uint8_t &now = Byte(naomi, copy + kBoardSettings[n].at);
                if (choice > 0 && static_cast<size_t>(choice) <= kBoardSettings[n].values.size()) {
                    if (g_boardOwn[n] < 0) {
                        g_boardOwn[n] = now;
                    }
                    now = kBoardSettings[n].values[static_cast<size_t>(choice) - 1];
                } else if (g_boardOwn[n] >= 0) {
                    now = static_cast<uint8_t>(g_boardOwn[n]);
                }
            }
            if (choice == 0) {
                g_boardOwn[n] = -1;
            }
        }
    }

    // A player's ship (0: none) and its state
    uint32_t Ship(Naomi &naomi, int player) {
        const uint32_t ship = Read32(naomi, ud::kShips + 4 * static_cast<uint32_t>(player));
        return InRam(ship) ? ship : 0;
    }
    uint32_t Record(int player) {
        return ud::kRecords + ud::kRecordSize * static_cast<uint32_t>(player);
    }
    // A game being played (the scene of the later stages is another of the same run: undefeat.h)
    bool Playing(uint8_t scene) {
        return scene >= ud::kScenePlaying && scene < ud::kSceneAttract;
    }
    // The ship is in the game (coming in, playing or hit) and its player's record is the player's
    bool InGame(Naomi &naomi, int player) {
        const uint32_t ship = Ship(naomi, player);
        if (!ship || (Read32(naomi, ship + ud::kShipRecord) & 0x1FFFFFFFu) != (Record(player) & 0x1FFFFFFFu)) {
            return false;
        }
        const uint8_t state = Byte(naomi, ship + ud::kShipState);
        return state == ud::kStateComing || state == ud::kStatePlaying || state == ud::kStateHit;
    }

    // Can't be hit: the collisions just tested, what they set for each player's ship is put back to nothing before the game
    // looks at it: the routine that called them stops everything for 30 frames when a ship is hit (the hit stop), and the
    // ship's own update then blows it up. Nothing kept outside the board's memory
    bool AfterCollisions(SH4 &, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        if (g_unhittable || g_toBoss) {
            for (uint32_t player = 0; player < 2; player++) {
                const uint32_t body = ud::kBodies + ud::kBodySize * player;
                if (Read32(naomi, body + ud::kBodyHit) != 0) {
                    Write32(naomi, body + ud::kBodyHit, 0);
                }
            }
        }
        return false;
    }

    // The kinds of box, and the Hit boxes page's row for each (its first choice the color it has here)
    enum BoxKind : size_t { kBoxShip, kBoxBullet, kBoxBody, kBoxShot, kBoxGround };
    constexpr boxes::Kind kBoxKinds[] = {
        {"hit_box_ship", "Player", "The helicopter's core: the only part of it that can be hit.", boxes::kYellow, 255, 255, 0},
        {"hit_box_bullet", "Enemy bullets", "What each bullet hits with.", boxes::kRed, 255, 70, 70},
        {"hit_box_body", "Enemies", "Enemies in the air, which hurt you when they touch you.", boxes::kRed, 255, 70, 70},
        {"hit_box_shot", "Player shots", "What your shots hit with. Shown with Everything.", boxes::kYellow, 255, 230, 0},
        {"hit_box_ground", "Ground enemies", "Your shots hit them, but they never touch you: enemies, trees, crates. Shown with Everything.", boxes::kGreen, 60, 255, 60},
    };
    boxes::Colors g_boxColors(kBoxKinds);

    // Hit boxes: the hit tests' shapes (undefeat.h, kColliders), each put where the picture shows it through the game's own
    // camera and projection. The ships' cores in yellow, what hits them (the enemies in the air, their bullets) in red;
    // with Everything too the ships' shots in yellow and the enemies on the ground in green
    class BoxMaker {
    public:
        explicit BoxMaker(Naomi &naomi) : m_naomi(naomi) {
            for (int n = 0; n < 16; n++) {
                m_camera[n] = ReadFloat(naomi, ud::kCamera + 4 * static_cast<uint32_t>(n));
            }
            m_scale = ReadFloat(naomi, ud::kProjection);
        }
        void List(ud::ColliderList list, BoxKind kind, bool fill, bool shipsOnly) {
            if (!g_boxColors.Put(kind, m_colour)) {
                return;
            }
            m_colour.fill = fill ? 255 : 0;
            uint32_t at = Read32(m_naomi, ud::kColliders + 4 * static_cast<uint32_t>(list));
            for (int n = 0; n < 512 && InRam(at); n++, at = Read32(m_naomi, at + ud::kColliderNext)) {
                if (!shipsOnly || (Read32(m_naomi, at + 8) & ud::kHitsShip)) {
                    Collider(at, 0);
                }
            }
        }
        std::vector<HudBox> boxes;

    private:
        void Collider(uint32_t at, int depth) {
            const uint32_t shape = Read32(m_naomi, at + ud::kColliderShape);
            if (!InRam(shape)) {
                return;
            }
            const uint32_t parts = Read32(m_naomi, shape);
            const int count = Byte(m_naomi, shape + 4);
            switch (Byte(m_naomi, at + ud::kColliderKind)) {
            case 0: Sphere(parts, 0.0f); break;
            case 1: Sphere(parts, ReadFloat(m_naomi, shape + 4)); break;
            case 2:
                for (int k = 0; k < count && k < 64 && InRam(parts); k++) {
                    const uint32_t entry = parts + 8 * static_cast<uint32_t>(k);
                    Sphere(Read32(m_naomi, entry), ReadFloat(m_naomi, entry + 4));
                }
                break;
            case 3: Solid(shape, parts, count); break;
            case 4:
                for (int k = 0; k < count && k < 64 && depth == 0 && InRam(parts); k++) {
                    if (const uint32_t part = Read32(m_naomi, parts + 4 * static_cast<uint32_t>(k)); InRam(part)) {
                        Collider(part, 1);
                    }
                }
                break;
            default: break;
            }
        }
        // Where a place is on the picture stood up, and its distance into it (false: behind the camera)
        bool Place(const float place[3], float &x, float &y, float &away) const {
            const float *m = m_camera;
            away = -(m[2] * place[0] + m[6] * place[1] + m[10] * place[2] + m[14]);
            if (!(away > 1.0f)) {
                return false;
            }
            x = ud::kShownWidth / 2 + m_scale * (m[0] * place[0] + m[4] * place[1] + m[8] * place[2] + m[12]) / away;
            y = ud::kShownHeight / 2 - m_scale * (m[1] * place[0] + m[5] * place[1] + m[9] * place[2] + m[13]) / away;
            return std::abs(x) < 8 * ud::kShownWidth && std::abs(y) < 8 * ud::kShownHeight;
        }
        // (a sphere: its radius 0 a point, drawn as a dot)
        void Sphere(uint32_t centre, float radius) {
            float x = 0, y = 0, away = 0;
            if (!InRam(centre) || !(radius >= 0.0f) || radius > 100.0f) {
                return;
            }
            const float place[3] = {ReadFloat(m_naomi, centre), ReadFloat(m_naomi, centre + 4), ReadFloat(m_naomi, centre + 8)};
            if (!Place(place, x, y, away)) {
                return;
            }
            const float half = std::max(m_scale * radius / away, 2.0f);
            HudBox box = m_colour;
            box.fill = radius == 0.0f ? 255 : box.fill;
            box.round = true;
            Add(box, x - half, y - half, x + half, y + half);
        }
        // A solid of flat sides, such as a tank's: what is behind all its sides and in the box it is in. Its corners (where
        // three of those meet, behind the rest) put on the picture, and the line round them drawn
        void Solid(uint32_t shape, uint32_t sides, int count) {
            if (count < 1 || count > 12 || !InRam(sides)) {
                return;
            }
            struct Plane {
                float n[3], d;
            };
            Plane planes[18];
            int many = 0;
            for (int k = 0; k < count; k++) {
                const uint32_t side = sides + ud::kSideSize * static_cast<uint32_t>(k);
                Plane &p = planes[many++];
                p.d = 0;
                for (uint32_t a = 0; a < 3; a++) {
                    p.n[a] = ReadFloat(m_naomi, side + 4 * a);
                    p.d += p.n[a] * ReadFloat(m_naomi, side + ud::kSideCorner + 4 * a);
                }
            }
            for (uint32_t a = 0; a < 3; a++) {
                Plane low{}, high{};
                low.n[a] = -1;
                low.d = -ReadFloat(m_naomi, shape + ud::kSolidBox + 8 * a);
                high.n[a] = 1;
                high.d = ReadFloat(m_naomi, shape + ud::kSolidBox + 8 * a + 4);
                planes[many++] = low;
                planes[many++] = high;
            }
            std::vector<std::pair<float, float>> points;
            for (int i = 0; i < many; i++) {
                for (int j = i + 1; j < many; j++) {
                    const float *p = planes[i].n, *q = planes[j].n;
                    const float c[3] = {p[1] * q[2] - p[2] * q[1], p[2] * q[0] - p[0] * q[2], p[0] * q[1] - p[1] * q[0]};
                    for (int k = j + 1; k < many; k++) {
                        const float *r = planes[k].n;
                        const float det = c[0] * r[0] + c[1] * r[1] + c[2] * r[2];
                        if (!(std::abs(det) > 1e-3f)) {
                            continue;
                        }
                        const float e[3] = {q[1] * r[2] - q[2] * r[1], q[2] * r[0] - q[0] * r[2], q[0] * r[1] - q[1] * r[0]};
                        const float f[3] = {r[1] * p[2] - r[2] * p[1], r[2] * p[0] - r[0] * p[2], r[0] * p[1] - r[1] * p[0]};
                        float place[3];
                        for (int a = 0; a < 3; a++) {
                            place[a] = (planes[i].d * e[a] + planes[j].d * f[a] + planes[k].d * c[a]) / det;
                        }
                        bool in = true;
                        for (int n = 0; n < many && in; n++) {
                            const float *o = planes[n].n;
                            in = o[0] * place[0] + o[1] * place[1] + o[2] * place[2] <= planes[n].d + 0.02f;
                        }
                        float x = 0, y = 0, away = 0;
                        if (in && Place(place, x, y, away)) {
                            points.push_back({x, y});
                        }
                    }
                }
            }
            Outline(points);
        }
        // The line round some places on the picture (the smallest with no corner inwards that holds them all)
        void Outline(std::vector<std::pair<float, float>> &points) {
            std::sort(points.begin(), points.end());
            std::vector<std::pair<float, float>> round;
            for (int way = 0; way < 2; way++) {
                const size_t from = round.size();
                for (const auto &p : points) {
                    while (round.size() >= from + 2) {
                        const auto &a = round[round.size() - 2], &b = round.back();
                        if ((b.first - a.first) * (p.second - a.second) - (b.second - a.second) * (p.first - a.first) > 0.01f) {
                            break;
                        }
                        round.pop_back();
                    }
                    round.push_back(p);
                }
                if (!round.empty()) {
                    round.pop_back(); // (the next way round begins there)
                }
                std::reverse(points.begin(), points.end());
            }
            for (size_t n = 0; n < round.size(); n++) {
                const auto &a = round[n], &b = round[(n + 1) % round.size()];
                HudBox box = m_colour;
                box.line = true;
                Add(box, a.first, a.second, b.first, b.second);
            }
        }
        void Add(HudBox box, float left, float top, float right, float bottom) {
            if (std::max(left, right) < 0 || std::min(left, right) > ud::kShownWidth || std::max(top, bottom) < 0 ||
                std::min(top, bottom) > ud::kShownHeight) {
                return;
            }
            box.left = left / ud::kShownWidth;
            box.right = right / ud::kShownWidth;
            box.top = top / ud::kShownHeight;
            box.bottom = bottom / ud::kShownHeight;
            boxes.push_back(box);
        }
        Naomi &m_naomi;
        float m_camera[16] = {}, m_scale = 0;
        HudBox m_colour;
    };

    // The hit boxes of the game's last steps, by the number of the board's render that drew each (Pvr::renders), and which
    // render each frame buffer holds: the picture on the screen is a frame or more behind the game (more when the game
    // slows down), and its boxes are shown with it. Only for the readout: the game reads none of it
    struct StepBoxes {
        uint64_t render = 0;
        std::vector<HudBox> boxes;
    };
    int g_boxChoice = 0;
    std::vector<StepBoxes> g_steps;
    std::vector<std::pair<uint32_t, uint64_t>> g_buffers;
    uint64_t g_lastRender = 0;

    // As the hit tests of a step start, the shapes are still those of the step before, each where that step drew its thing,
    // and the camera is that step's: the boxes of the picture it drew
    bool AtCollisions(SH4 &, void *context) {
        if (g_boxChoice == 0) {
            return false;
        }
        Naomi &naomi = *static_cast<Naomi *>(context);
        BoxMaker maker(naomi);
        if (g_boxChoice == 2) {
            maker.List(ud::kShotsAir, kBoxShot, false, false);
            maker.List(ud::kShotsGround, kBoxShot, false, false);
            maker.List(ud::kEnemiesGround, kBoxGround, false, false);
        }
        maker.List(ud::kEnemiesAir, kBoxBody, false, false);
        maker.List(ud::kBullets, kBoxBullet, true, false);
        maker.List(ud::kCores, kBoxShip, true, true);
        const uint64_t render = naomi.Video().renders;
        // (the board put back, by rewind or run-ahead: what was drawn after is drawn again)
        g_steps.erase(std::remove_if(g_steps.begin(), g_steps.end(), [&](const StepBoxes &s) { return s.render >= render; }), g_steps.end());
        if (g_steps.size() >= 8) {
            g_steps.erase(g_steps.begin());
        }
        g_steps.push_back({render, std::move(maker.boxes)});
        return false;
    }

    void OnBoard(Naomi &naomi) {
        naomi.cpu.SetNativeCall(ud::kCollisions, AtCollisions, &naomi);
        naomi.cpu.SetNativeCall(ud::kCollisionsDone, AfterCollisions, &naomi);
        naomi.cpu.SetNativeCall(ud::kAdxStart, AtAdxStart, &naomi);
        naomi.cpu.SetNativeCall(ud::kAdxStop, AtAdxStop, &naomi);
        naomi.cpu.SetNativeCall(ud::kWarning, AtWarning, &naomi);
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &values) {
        FreshControls(naomi, values);
        auto value = [&](Feature f) { return static_cast<size_t>(f) < values.size() ? values[f] : 0; };
        auto on = [&](Feature f) { return value(f) != 0; };
        // Free play: the credits kept up (two players can join)
        if (on(kFreePlay) && Read32(naomi, ud::kCredits) < 2) {
            Write32(naomi, ud::kCredits, 9);
        }
        g_straightToTitle = on(kStraightToTitle);
        g_unhittable = on(kUnhittable);
        g_boxChoice = value(kHitBoxes);
        g_boxColors.Read(values);
        BoardFrame(naomi, values);
        // Start at stage: before a game begins (the start screen and the screens after it) the stage is the one chosen
        const uint8_t scene = Byte(naomi, ud::kScene);
        if (value(kStartStage) > 0 && scene == ud::kSceneStart) {
            Byte(naomi, ud::kStage) = static_cast<uint8_t>(std::min(value(kStartStage), ud::kStages - 1));
        }
        // Straight to the boss: from a game's beginning, until the boss (or not found in time, or the game left)
        g_toBossWanted = on(kStraightToBoss);
        if (Playing(scene) && g_sceneWas == ud::kSceneStart) {
            g_toBoss = g_toBossWanted;
            g_toBossFrames = 0;
        }
        if (g_toBoss && (++g_toBossFrames > kToBossMost || !Playing(scene) || !g_toBossWanted)) {
            g_toBoss = false;
        }
        g_sceneWas = scene;
        for (int player = 0; player < 2; player++) {
            if (!InGame(naomi, player)) {
                continue;
            }
            // Infinite ships: the stock kept at the start's (a ship lost comes back as the next is taken)
            uint8_t &stock = Byte(naomi, Record(player) + ud::kRecordStock);
            if (on(kInfiniteShips) && stock < ud::kStockStart) {
                stock = ud::kStockStart;
            }
            // Infinite bombs: kept at the start's three
            uint8_t &bombs = Byte(naomi, Record(player) + ud::kRecordBombs);
            if (on(kInfiniteBombs) && bombs < ud::kBombsStart) {
                bombs = ud::kBombsStart;
            }
        }
        std::vector<HudLine> lines;
        if (on(kInputDisplay)) {
            for (int player = 0; player < 2; player++) {
                g_inputs.Push(player, naomi.mie.inputs.player[player], false);
                g_inputs.Hud(player, kButtonNames, lines);
            }
        } else {
            g_inputs.Clear();
        }
        if (!lines.empty() || !Hud().empty()) {
            SetHud(std::move(lines));
        }
    }
    // Hit boxes: the picture on the screen is the frame buffer the display reads, and its boxes those of the step whose
    // render is in it (or of the last before it that tested hits: the hit stop draws on without testing)
    void AfterFrame(Naomi &naomi, const std::vector<int> &) {
        const uint8_t scene = Byte(naomi, ud::kScene);
        if (g_boxChoice == 0 || scene < ud::kScenePlaying || g_toBoss) { // (on to the boss most pictures are not drawn)
            g_steps.clear();
            if (!Boxes().empty()) {
                SetBoxes({});
            }
            return;
        }
        const uint32_t drawn = naomi.PvrRegisters()[ud::kDrawnBuffer] & (Pvr::kVramSize - 1);
        const uint32_t shown = naomi.PvrRegisters()[ud::kShownBuffer] & (Pvr::kVramSize - 1);
        const auto holds = [](uint32_t buffer) {
            return std::find_if(g_buffers.begin(), g_buffers.end(), [&](const auto &b) { return b.first == buffer; });
        };
        if (naomi.Video().renders != g_lastRender) {
            g_lastRender = naomi.Video().renders;
            if (const auto at = holds(drawn); at != g_buffers.end()) {
                g_buffers.erase(at);
            }
            if (g_buffers.size() >= 8) {
                g_buffers.erase(g_buffers.begin());
            }
            g_buffers.push_back({drawn, g_lastRender});
        }
        const auto at = holds(shown);
        const StepBoxes *step = nullptr;
        for (const StepBoxes &s : g_steps) {
            step = at != g_buffers.end() && s.render <= at->second ? &s : step;
        }
        SetBoxes(step ? step->boxes : std::vector<HudBox>{});
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features = {
            {"free_play", "Game", "Free play", "Start with no coins: the credits stay topped up.", recomp::kFeatureEnhanced, {}},
            {"straight_to_title", "Game", "Straight to the title",
             "Skips the start-up warning. Off: as the board does.",
             recomp::kFeatureEnhanced, {}},
            {"start_stage", session::kPage, "Start at stage", "A game begins at this stage.", 0, {"1", "2", "3", "4", "5"}},
            {"straight_to_boss", session::kPage, "Straight to the boss",
             "New games skip to the boss. Practice point is set there if it's on.",
             0, {}},
            {"infinite_ships", session::kPage, "Infinite ships",
             "You always have two ships left, so the game never ends.", 0, {}},
            {"infinite_bombs", session::kPage, "Infinite bombs", "Each player in the game keeps three bombs.", 0, {}},
            {"unhittable", session::kPage, "Can't be hit",
             "Bullets, enemies and crashes don't hurt the helicopter.",
             0, {}},
            {"hit_boxes", session::kBoxPage, "Show hit boxes",
             "Everything adds your shots and the ground enemies.",
             0, {"Off", "Ship and bullets", "Everything"}},
            {"input_display", session::kPage, "Input display",
             "What each player presses, and for how long. Directions are numbers. S shot, B bomb.",
             0, {}},
            // (read by the program, port/main.cpp: the picture's turn; the shader's lines are the toolkit's Scanline direction)
            {"screen", "Display", "Rotate screen",
             "Turns the game and its menu, for a screen on its side. With CRT output on, the game is always on its side.",
             recomp::kFeatureLauncher, {"Upright", "Turned right", "Turned left"}},
            {"board_difficulty", "Board", "Difficulty", "GAME DIFFICULTY in the game's test menu: easy, normal or hard.", 0,
             {"As the board is set", "Easy", "Normal", "Hard"}},
            {"board_stock", "Board", "Player stock", "PLAYER STOCK: the ships a game starts with. Default: 3.", 0,
             {"As the board is set", "3", "4", "5"}},
            // (read by the program: the menu and the readouts turned with the picture)
            {"menu_orientation", "Display", recomp::turn::kTitle, recomp::turn::kDescription, 0, recomp::turn::Choices(),
             {"off", "upright", "right", "upside_down", "left"}, {"off"}},
        };
        boxes::AddRows(g.features, kBoxKinds);
        g.beforeFrame = BeforeFrame;
        g.afterFrame = AfterFrame;
        g.runOn = [](Naomi &) { return g_toBoss; };
        g.onBoard = OnBoard;
        // (the input lag readout: player 1 playing, the stick to the right moving the ship)
        g.playing = [](Naomi &naomi) {
            const uint32_t ship = Ship(naomi, 0);
            return ship && Byte(naomi, ship + ud::kShipState) == ud::kStatePlaying;
        };
        g.lagPress = 0x0400;
        g.pictureWaits = g.listsWait = true;
        g.controlsWait = 2;
        // (the custom soundtrack: the songs as the music's files, src/undefeat.h)
        g.songs = {
            {0, "select", "The start screen, the tutorial and the control setting (SELECT.ADX)"},
            {1, "clear", "A stage cleared (CLEAR.ADX)"},
            {2, "game_over", "Game over (GAMEOVER.ADX)"},
            {3, "stage_1", "Stage 1 (S1_BGM.ADX)"},
            {4, "stage_2", "Stage 2 (S2_BGM.ADX)"},
            {5, "stage_3", "Stage 3 (S3_BGM.ADX)"},
            {6, "stage_4", "Stage 4 (S4_BGM.ADX)"},
            {7, "stage_5", "Stage 5 (S5_BGM.ADX)"},
            {8, "stage_5_loop", "Stage 5, its loop (S5_BGMLP.ADX)"},
            {9, "boss_1", "The boss of stage 1 (S1_BOSS.ADX)"},
            {10, "boss_2", "The boss of stage 2 (S2_BOSS.ADX)"},
            {11, "boss_3", "The boss of stage 3 (S3_BOSS.ADX)"},
            {12, "boss_4", "The boss of stage 4 (S4_BOSS.ADX)"},
            {13, "boss_5", "The boss of stage 5 (S5_BOSS.ADX)"},
            {14, "ending", "The ending (ENDING.ADX)"},
        };
        g.musicVoices = ud::kMusicVoices;
        // (attract mode: the credits the board kept emptied, or the game waits at its start screen)
        g.attractFrame = [](Naomi &naomi) { Write32(naomi, ud::kCredits, 0); };
        return g;
    }();
    return game;
}

} // namespace naomicomp
