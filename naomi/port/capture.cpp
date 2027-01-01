// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The Capture tab: scenes, clips and videos (capture.h)
#include "capture.h"

#include "app_version.h"
#include "file_url.h"
#include "hud.h"
#include "../recomp-common/i18n.h"
#include "../recomp-common/menu_layout.h"
#include "../runtime/game.h"
#include "../video/wide.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <set>

namespace naomicomp {

namespace {
    constexpr const char *kClipLength = "scene_clip_length", *kVideoSize = "video_size";
    constexpr const char *kSavedScenesPage = "Saved scenes";
    constexpr int kClipSeconds[] = {3, 5, 10};
    constexpr int kVideoLines[] = {960, 720, 1080, 480};
    // The board's frame rate (525 lines of 858 pixels at 27 MHz: port/main.cpp's kFrameNanoseconds)
    constexpr double kFramesPerSecond = 1e9 / 16683350.0;
    // (the commands, in the order AddToMenu adds them)
    enum { kSceneSave, kSceneClip, kSceneFolder, kVideoRecord, kVideoFolder, kCommands };
    // How long a scene wanted waits for the display to show a render kept since (a frame or two), before it gives up
    constexpr int kSceneWait = 8;

    int Value(const std::vector<int> &features, const char *name) {
        const size_t at = FeatureIndex(name);
        return at < features.size() ? features[at] : 0;
    }
    std::filesystem::path PathOf(const std::string &text) {
        return std::filesystem::path(std::u8string(text.begin(), text.end()));
    }
    void ShowFolder(const std::string &folder) {
        std::error_code error;
        std::filesystem::create_directories(PathOf(folder), error);
        OpenInSystem(PathOf(folder));
    }
    // `panel` laid over `to` (`width` wide) at its place, `left` columns in, its pixels as they are
    void Lay(const HudPanel &panel, std::vector<uint32_t> &to, int width, int height, int left) {
        const uint32_t *const pixels = panel.Pixels();
        for (int row = 0; row < panel.height; row++) {
            const int y = panel.y + row;
            if (y < 0 || y >= height) {
                continue;
            }
            for (int x = 0; x < panel.width; x++) {
                const int at = left + panel.x + x;
                const uint32_t p = pixels ? pixels[static_cast<size_t>(row) * panel.width + x] : panel.colour;
                if (at >= 0 && at < width && (p >> 24)) {
                    to[static_cast<size_t>(y) * width + at] = p;
                }
            }
        }
    }
} // namespace

std::vector<recomp::FeatureInfo> Capture::Features() {
    return {{kClipLength, recomp::layout::kSceneExport, "Clip length", "How long Record clip records for.", 0,
             {"3 seconds", "5 seconds", "10 seconds"}},
            {kVideoSize, recomp::layout::kVideo, "Video size",
             "How large Record video makes the picture: so many lines (the board's own are 480), in the shape the window "
             "shows it in.",
             0,
             {"960 lines", "720 lines", "1080 lines", "480 lines"}}};
}

void Capture::AddToMenu(recomp::MenuConfig &config) {
    // (pages the tabbed layout puts on its Capture tab: recomp-common/menu_layout.h)
    config.pages.push_back({recomp::layout::kVideo, "", "What you play and hear, recorded as an MP4 video that plays anywhere.", false});
    config.pages.push_back({recomp::layout::kSceneExport, "",
                            "Saves the picture's layers, for one frame or a few seconds, to open in the scene viewer.",
                            false});
    m_firstCommand = config.commands.size();
    config.commands.push_back({recomp::layout::kSceneExport, "Save scene",
                               "Saves the picture and its parts (flat and 3D polygons, background, readouts) to exports/scenes, to "
                               "view in 3D with the launcher's Open diorama. Also Shift+F12."});
    config.commands.push_back({recomp::layout::kSceneExport, "Record clip",
                               "Saves the same for every frame, for as long as Clip length says. This row again, or Ctrl+F12, stops "
                               "sooner."});
    config.commands.push_back({recomp::layout::kSceneExport, "Show scenes folder",
                               "Opens exports/scenes beside your saves, where Save scene and Record clip write, in your file manager."});
    // The scenes saved, as they are now, each opened in the scene viewer (tools/diorama), as cps2recomp's
    config.pages.push_back({kSavedScenesPage, recomp::layout::kSceneExport,
                            "The scenes and clips you saved, opened in your browser as 3D cut-outs to turn, pull apart and photograph.",
                            false});
    config.commands.push_back({recomp::layout::kVideo, "Record video",
                               "Records an MP4 video with sound to videos beside your saves, until this row again or Alt+F12. It "
                               "follows the game's time, so pauses and the menu aren't recorded."});
    config.commands.push_back({recomp::layout::kVideo, "Show videos folder",
                               "Opens videos beside your saves, where Record video writes, in your file manager."});
    m_saved = recomp::scenes::List(PathOf(Folder("exports")));
    m_firstSaved = config.commands.size();
    std::set<std::string> names; // (two of one minute: the menu tells its rows apart by name)
    for (const recomp::scenes::Saved &one : m_saved) {
        char stamp[32] = "", what[48] = "Scene";
        if (const std::tm *local = std::localtime(&one.when)) {
            std::strftime(stamp, sizeof(stamp), "%b %d %H:%M", local);
        }
        if (one.kind == recomp::scenes::Saved::Clip) {
            snprintf(what, sizeof(what), "Clip, %.1f seconds", one.seconds);
        }
        const std::string title = std::string(stamp) + "  " + what;
        std::string unlike = title;
        for (int n = 2; !names.insert(unlike).second; n++) {
            unlike = title + " (" + std::to_string(n) + ")";
        }
        config.commands.push_back({kSavedScenesPage, unlike, "Opens it in the scene viewer, in your browser. The game waits here."});
    }
    if (m_saved.empty()) {
        config.commands.push_back({kSavedScenesPage, "No scenes saved yet", "Save scene and Record clip, on the page before this one, put them here."});
    }
}

void Capture::OpenScene(size_t which) {
    const std::string &base = port::AppBase();
    const std::filesystem::path viewer = recomp::scenes::Shipped(!base.empty() ? PathOf(base) : std::filesystem::path("."), "diorama.html");
    const std::filesystem::path page = PathOf(Folder("exports")) / recomp::scenes::kPageFile;
    m_scenePage = std::async(std::launch::async, [viewer, page, folder = m_saved[which].folder] {
        ScenePage made{page, ""};
        recomp::scenes::WritePage(viewer, folder, page, made.why);
        return made;
    });
}

bool Capture::SceneOpened(std::string &note) {
    if (!m_scenePage.valid() || m_scenePage.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        return false;
    }
    const ScenePage made = m_scenePage.get();
    note = !made.why.empty() ? made.why : OpenInSystem(made.page) ? "Opened in your browser." : "Your browser could not be opened.";
    fprintf(stderr, "scene viewer: %s\n", note.c_str());
    return true;
}

std::string Capture::Folder(const char *under) const {
    return (m_setup.saves.empty() ? std::string(".") : m_setup.saves) + "/" + under + "/";
}

std::string Capture::Name() const {
    char stamp[32] = "";
    const std::time_t now = std::time(nullptr);
    if (const std::tm *local = std::localtime(&now)) {
        std::strftime(stamp, sizeof(stamp), "%Y-%m-%d %H.%M.%S", local);
    }
    return m_setup.gameId + " " + stamp;
}

bool Capture::Command(size_t id, const std::vector<int> &features, std::string &note, bool &close) {
    if (id >= m_firstSaved && m_firstSaved != SIZE_MAX && id < m_firstSaved + std::max<size_t>(m_saved.size(), 1)) {
        close = false;
        note.clear();
        if (id - m_firstSaved < m_saved.size() && !m_scenePage.valid()) {
            OpenScene(id - m_firstSaved);
            note = "Opening in your browser...";
        }
        return true;
    }
    if (m_firstCommand == SIZE_MAX || id < m_firstCommand || id >= m_firstCommand + kCommands) {
        return false;
    }
    note.clear();
    close = false;
    switch (id - m_firstCommand) {
    case kSceneSave:
        SaveScene();
        close = true;
        break;
    case kSceneClip:
        ToggleClip(features);
        close = m_scenes.Recording();
        break;
    case kSceneFolder: ShowFolder(Folder("exports/scenes")); break;
    case kVideoRecord:
        ToggleVideo(features);
        close = m_video.Recording();
        if (!close) {
            note = "Recording stopped.";
        }
        break;
    case kVideoFolder: ShowFolder(Folder("videos")); break;
    default: break;
    }
    return true;
}

bool Capture::Key(const SDL_Event &event, const std::vector<int> &features) {
    if (event.type != SDL_EVENT_KEY_DOWN || event.key.repeat || event.key.scancode != SDL_SCANCODE_F12) {
        return false;
    }
    const SDL_Keymod mod = event.key.mod;
    if ((mod & SDL_KMOD_ALT) && !(mod & SDL_KMOD_SHIFT)) {
        ToggleVideo(features);
    } else if (mod & SDL_KMOD_CTRL) {
        ToggleClip(features);
    } else if ((mod & SDL_KMOD_SHIFT) && !(mod & SDL_KMOD_ALT)) {
        SaveScene();
    } else {
        return false;
    }
    return true;
}

bool Capture::Option(int argc, char **argv, int &i) {
    const std::string a = argv[i];
    if (i + 1 >= argc || (a != "--scene" && a != "--clip" && a != "--video")) {
        return false;
    }
    const std::string v = argv[++i];
    const size_t c1 = v.find(':'), c2 = v.find(':', c1 + 1);
    const uint64_t frame = strtoull(v.c_str(), nullptr, 0);
    if (a == "--scene") {
        m_sceneAt[frame] = v.substr(c1 + 1); // FRAME:FOLDER
    } else if (c2 != std::string::npos && a == "--clip") {
        m_clipAt[frame] = {atoi(v.c_str() + c1 + 1), v.substr(c2 + 1)}; // FRAME:FRAMES:FOLDER
    } else if (c2 != std::string::npos) {
        m_videoAt[frame] = {strtoull(v.c_str() + c1 + 1, nullptr, 0), v.substr(c2 + 1)}; // FRAME:FRAMES:FILE.mp4
    }
    return true;
}

void Capture::SaveScene() {
    if (m_sceneUnder.empty()) {
        m_sceneUnder = Folder("exports/scenes");
        m_sceneName = Name();
    }
    m_sceneWanted = true;
    m_sceneWaited = 0;
    m_wantedFrom = m_renders;
}

void Capture::ToggleClip(const std::vector<int> &features) {
    if (m_scenes.Recording()) {
        m_scenes.StopClip();
        SetStatus("");
        SetNotice("SAVING SCENE CLIP...");
        return;
    }
    const int seconds = kClipSeconds[std::clamp(Value(features, kClipLength), 0, 2)];
    if (!Wanted()) {
        m_wantedFrom = m_renders;
    }
    const std::string said = m_scenes.StartClip(Folder("exports/scenes"), Name() + " clip", static_cast<int>(std::lround(seconds * kFramesPerSecond)),
                                                kFramesPerSecond);
    SetNotice(said);
    if (m_scenes.Recording()) {
        SetStatus("RECORDING CLIP");
    }
}

void Capture::VideoEnded(bool saved) {
    const std::string file = m_video.Path();
    fprintf(stderr, "video: %s %s (%.1f s, %llu pictures left out)\n", saved ? "saved" : "could not save", file.c_str(), m_video.Seconds(),
            static_cast<unsigned long long>(m_video.Dropped()));
    std::string shown = file;
    if (const size_t at = shown.find("videos/"); at != std::string::npos) {
        shown = shown.substr(at);
    }
    SetNotice(saved ? recomp::i18n::TrFormat("VIDEO SAVED  {}", {shown}) : "VIDEO NOT SAVED");
}

void Capture::ToggleVideo(const std::vector<int> &features, const std::string &path) {
    if (m_video.Recording()) {
        m_video.End();
        SetStatus("");
        SetNotice("SAVING VIDEO...");
        return;
    }
    if (m_video.Finishing()) {
        VideoEnded(m_video.Stop()); // (the one before, still being written)
    }
    const int lines = kVideoLines[std::clamp(Value(features, kVideoSize), 0, 3)];
    std::vector<uint32_t> pixels;
    int width = 0, height = 0;
    bool full = false;
    const port::VideoRecorder::Maker first = m_setup.shownLater ? m_setup.shownLater(lines, full) : nullptr;
    if (!first || !first(pixels, width, height) || width <= 0 || height <= 0) {
        SetNotice("NO PICTURE TO RECORD YET");
        return;
    }
    std::string file = path;
    if (file.empty()) {
        const std::string folder = Folder("videos");
        std::error_code error;
        std::filesystem::create_directories(PathOf(folder), error);
        const std::string name = Name();
        file = folder + name + ".mp4";
        for (int n = 2; std::filesystem::exists(PathOf(file), error); n++) {
            file = folder + name + " " + std::to_string(n) + ".mp4";
        }
    }
    int videoWidth = 0, videoHeight = 0;
    port::VideoRecorder::SizeFor(static_cast<float>(width) / static_cast<float>(height), lines, videoWidth, videoHeight);
    std::string error;
    if (!m_video.Start(file, videoWidth, videoHeight, kFramesPerSecond, error)) {
        fprintf(stderr, "video: %s\n", error.c_str());
        SetNotice("VIDEO NOT STARTED");
        return;
    }
    m_videoLines = lines;
    // (a check's: every picture kept, unless it is the recording's own cost that is looked at)
    m_video.SetWaiting(!path.empty() && !getenv("NAOMICOMP_VIDEO_LIVE"));
    m_dcIn[0] = m_dcIn[1] = m_dcOut[0] = m_dcOut[1] = 0;
    fprintf(stderr, "video: recording %s (%d x %d)\n", file.c_str(), videoWidth, videoHeight);
    SetNotice("RECORDING VIDEO");
}

void Capture::Rendered(const Pvr &pvr, bool drawn) {
    if (!drawn || !Wanted()) {
        return;
    }
    m_renders++;
    const uint32_t buffer = pvr.regs[0x060 >> 2] & (Pvr::kVramSize - 1); // (FB_W_SOF1)
    std::shared_ptr<RenderSnapshot> &kept = m_kept[buffer];
    kept = m_keeper.Keep(pvr);
    kept->at = m_renders;
}

std::shared_ptr<RenderSnapshot> Capture::ShownRender(Pvr &video) const {
    const auto it = m_kept.find(video.regs[0x050 >> 2] & (Pvr::kVramSize - 1)); // (FB_R_SOF1: what the display reads)
    return it != m_kept.end() && it->second && it->second->at > m_wantedFrom ? it->second : nullptr;
}

port::SceneExport::Maker Capture::Maker(std::shared_ptr<RenderSnapshot> render, uint64_t frame) {
    // The port's readouts and hit boxes as they are now, on the board's picture as shown (480 lines; 640 for a game
    // stood up), without the lines about the capture itself
    const int turn = m_setup.turn;
    const int ow = turn % 2 ? 480 : 640, oh = turn % 2 ? 640 : 480;
    SetCaptureHidden(true);
    std::vector<HudPanel> words = HudPanels(ow, oh, kHudWords), boxes = HudPanels(ow, oh, kHudBoxes);
    std::vector<HudPanel> wideBoxes = turn ? std::vector<HudPanel>{} : HudPanels(ow, oh, kHudBoxes, video::kWideSide); // (for a wide scene)
    SetCaptureHidden(false);
    std::vector<HudBox> listed = BoxTurn() == 0 ? Boxes() : std::vector<HudBox>{};
    return [render = std::move(render), frame, turn, ow, oh, words = std::move(words), boxes = std::move(boxes),
            wideBoxes = std::move(wideBoxes), listed = std::move(listed), time = &m_scenes.frameTime](port::Scene &scene) {
        const std::unique_ptr<Pvr> pvr = render->Board();
        if (!TakeScene(*pvr, scene, [time] { time->Wait(); })) {
            return false;
        }
        scene.frame = frame;
        const int side = turn % 2 ? 0 : WideSide(*pvr);
        port::TurnScene(scene, turn * 90);
        // (the board's part of the picture: the overlays were laid out on 640 x 480, and made its size if it is not)
        const int partWidth = scene.width - 2 * side, partHeight = scene.height;
        // (`beside`: this many more of the 640 columns at each side, those of a wide scene, for the hit boxes)
        auto overlay = [&](const char *name, const std::vector<HudPanel> &panels, int beside = 0) {
            if (panels.empty()) {
                return;
            }
            const int lw = ow + 2 * beside, from = beside ? -side : 0, to = partWidth - from;
            std::vector<uint32_t> laid(static_cast<size_t>(lw) * oh, 0);
            for (const HudPanel &panel : panels) {
                Lay(panel, laid, lw, oh, beside);
            }
            port::SceneLayer layer;
            layer.name = name;
            layer.board = "overlay";
            layer.pixels.assign(static_cast<size_t>(scene.width) * scene.height, 0);
            for (int y = 0; y < partHeight; y++) {
                for (int x = from; x < to; x++) {
                    const uint32_t p = laid[static_cast<size_t>(y * oh / partHeight) * lw + (x - from) * lw / (to - from)];
                    if (p >> 24) {
                        layer.pixels[static_cast<size_t>(y) * scene.width + side + x] = p;
                        layer.empty = false;
                    }
                }
            }
            scene.overlays.push_back(std::move(layer));
        };
        overlay("hit-boxes", side ? wideBoxes : boxes, side ? video::kWideSide : 0);
        overlay("readouts", words);
        for (const HudBox &b : listed) {
            if (b.line) {
                continue; // (in the hit boxes' picture; a scene's shapes are boxes and circles)
            }
            port::SceneBox box;
            box.kind = b.round ? "circle" : "box";
            box.x = side + static_cast<int>(b.left * static_cast<float>(partWidth));
            box.y = static_cast<int>(b.top * static_cast<float>(partHeight));
            box.width = static_cast<int>((b.right - b.left) * static_cast<float>(partWidth));
            box.height = static_cast<int>((b.bottom - b.top) * static_cast<float>(partHeight));
            box.colour = b.r | (static_cast<uint32_t>(b.g) << 8) | (static_cast<uint32_t>(b.b) << 16);
            box.fill = b.fill;
            box.round = b.round;
            scene.boxes.push_back(box);
        }
        return true;
    };
}

void Capture::Frame(uint64_t frame, Pvr &video, const std::vector<int> &features) {
    // The checks' captures, as the menu or a key would begin them
    if (const auto it = m_sceneAt.find(frame); it != m_sceneAt.end()) {
        m_sceneUnder = it->second + "/";
        m_sceneName = "scene";
        SaveScene();
    }
    if (const auto it = m_clipAt.find(frame); it != m_clipAt.end() && !m_scenes.Recording()) {
        if (!Wanted()) {
            m_wantedFrom = m_renders;
        }
        fprintf(stderr, "scene clip: %s\n", m_scenes.StartClip(it->second.folder + "/", "clip", it->second.frames, kFramesPerSecond).c_str());
    }
    if (const auto it = m_videoAt.find(frame); it != m_videoAt.end() && !m_video.Recording()) {
        ToggleVideo(features, it->second.file);
        m_videoUntil = frame + it->second.frames;
    }

    if (m_sceneWanted) {
        if (const std::shared_ptr<RenderSnapshot> render = ShownRender(video)) {
            port::Scene scene;
            m_scenes.frameTime.Idle(); // (made here)
            const bool made = Maker(render, frame)(scene);
            const std::string said = made ? m_scenes.Save(scene, m_sceneUnder, m_sceneName) : "SCENE NOT SAVED";
            const size_t at = said.find("  ");
            SetNotice(said);
            fprintf(stderr, "scene: frame %llu: %s\n", static_cast<unsigned long long>(frame), at == std::string::npos ? said.c_str() : said.c_str() + at + 2);
            m_sceneWanted = false;
            m_sceneUnder.clear();
        } else if (++m_sceneWaited > kSceneWait) {
            SetNotice("NO SCENE TO SAVE YET");
            fprintf(stderr, "scene: frame %llu: no render shown\n", static_cast<unsigned long long>(frame));
            m_sceneWanted = false;
            m_sceneUnder.clear();
        }
    }
    if (m_scenes.Recording()) {
        if (std::shared_ptr<RenderSnapshot> render = ShownRender(video)) {
            const size_t bytes = render->bytes;
            m_scenes.Frame(frame, Maker(std::move(render), frame), bytes);
        } else {
            m_scenes.Missed();
        }
        if (!m_scenes.Recording()) {
            SetStatus("");
        }
    }
    if (!Wanted()) {
        m_kept.clear(); // (their memory given back)
        m_keeper.Clear();
    }
    if (std::string said; m_scenes.TakeSaid(said)) {
        SetNotice(said);
    }

    if (bool saved = false; m_video.Ended(saved)) {
        VideoEnded(saved);
    }
    if (m_video.Recording()) {
        bool full = m_video.Full() && !m_video.Waiting();
        port::VideoRecorder::Maker make;
        while (!full && !(make = m_setup.shownLater(m_videoLines, full)) && full && m_video.Waiting()) {
            SDL_Delay(1); // (a check's, every picture kept)
            full = false;
        }
        m_video.Picture(std::move(make), 1);
        const int seconds = static_cast<int>(m_video.Seconds());
        char text[48];
        snprintf(text, sizeof(text), "RECORDING VIDEO  %d:%02d", seconds / 60, seconds % 60);
        SetStatus(text);
        if (m_videoUntil && frame + 1 >= m_videoUntil) {
            m_videoUntil = 0;
            ToggleVideo(features);
        }
    }
}

void Capture::Sound(const std::vector<int16_t> &samples, int filter) {
    if (!m_video.Recording() || samples.size() < 2) {
        return;
    }
    // (as port/main.cpp makes what is heard: the board's output stage's DC block, then the Sound filter)
    m_sound.resize(samples.size() & ~size_t{1});
    for (size_t i = 0; i < m_sound.size(); i++) {
        const int ch = static_cast<int>(i & 1);
        const float x = static_cast<float>(samples[i]);
        const float y = x - m_dcIn[ch] + 0.995f * m_dcOut[ch];
        m_dcIn[ch] = x;
        m_dcOut[ch] = y;
        m_sound[i] = static_cast<int16_t>(std::clamp(y, -32768.0f, 32767.0f));
    }
    m_filter.Apply(m_sound.data(), m_sound.size() / 2, filter, 44100);
    m_video.Sound(m_sound.data(), m_sound.size() / 2, 44100);
}

void Capture::Music(const std::vector<float> &samples, int rate) {
    if (m_video.Recording() && samples.size() >= 2) {
        m_video.Music(samples.data(), samples.size() / 2, rate);
    }
}

void Capture::End() {
    if (m_video.Recording()) {
        m_video.End();
    }
    if (m_video.Finishing()) {
        VideoEnded(m_video.Stop());
    }
    if (m_scenes.Recording()) {
        m_scenes.StopClip();
    }
    m_scenes.Drain();
    if (std::string said; m_scenes.TakeSaid(said)) {
        fprintf(stderr, "%s\n", said.c_str());
    }
}

} // namespace naomicomp
