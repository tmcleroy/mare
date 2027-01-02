// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// The Capture tab's features, as cps2recomp has them: the scene export (Save scene: the picture shown taken apart into
// its parts, port/scene_take.h; Record clip: the same for each frame of a few seconds, port/scene.h) and the video
// recording (Record video: an MP4 of the game's pictures and sound, the custom soundtrack's too, port/video_record.h).
// What port/main.cpp asks of them is here, so that it calls a few functions:
//
//   Rendered   each render, before it is drawn: kept (its video memory, registers and lists) while a scene is wanted
//   Frame      each frame run, once shown: a scene taken from the render the display shows (never one of run-ahead's
//              frames that is not shown, nor one rollback runs again), and the video's picture
//   Sound, Music  the frame's sound, for the video
//
// Keys: Shift+F12 Save scene, Ctrl+F12 Record clip (again: stop), Alt+F12 Record video (again: stop). Scenes go to
// exports/scenes and videos to videos, beside the saves. Nothing here changes the game: it only reads the board.
//
// For checks (without a window: NAOMICOMP_HIDDEN_WINDOW): --scene FRAME:FOLDER, --clip FRAME:FRAMES:FOLDER and
// --video FRAME:FRAMES:FILE.mp4 (the game waits for the encoder then, so no picture is left out).
#pragma once

#include "scene.h"
#include "scene_take.h"
#include "sound_filter.h"
#include "video_record.h"

#include "../recomp-common/menu.h"
#include "../recomp-common/scene_page.h"
#include "../recomp-common/settings.h"

#include <SDL3/SDL.h>

#include <cstdint>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace naomicomp {

class Capture {
public:
    struct Setup {
        std::string saves;  // (the saves folder; "": the current one)
        std::string gameId;
        int turn = 0;       // (quarter turns clockwise that stand the board's picture up as shown: port/turn.h)
        // The picture as the window shows it, readouts and all (as screenshots take it), for the video: what gives it, on another
        // thread, so the game does not wait for it; made smaller where it is higher than `lines` (port/gpu_render.h's ReadLater).
        // Empty if there is none, `full` if too many are still to be taken
        std::function<port::VideoRecorder::Maker(int lines, bool &full)> shownLater;
    };
    // (the picture's turn changed while playing)
    void SetTurn(int quarters) {
        m_setup.turn = quarters;
    }
    void Begin(Setup setup) {
        m_setup = std::move(setup);
    }
    ~Capture() {
        End();
    }
    // The Capture tab's options (before AllFeatures is first asked for: AddProgramFeatures)
    static std::vector<recomp::FeatureInfo> Features();
    // Its pages and commands, onto the in-game menu's
    void AddToMenu(recomp::MenuConfig &config);
    // A command chosen in the menu: true if it is one of these; `note` what the menu says (or ""), `close` whether it
    // closes (so that what was begun is seen)
    bool Command(size_t id, const std::vector<int> &features, std::string &note, bool &close);
    // A saved scene chosen there, once its page is made (on a thread: a clip is a hundred megabytes): opened in the
    // browser, and true, `note` what the menu says of it
    bool SceneOpened(std::string &note);
    // F12 with Shift, Ctrl or Alt: true if it was one of these
    bool Key(const SDL_Event &event, const std::vector<int> &features);
    // The command line's options for checks (--scene, --clip, --video): true if argv[i] was one (i moved past it)
    bool Option(int argc, char **argv, int &i);

    void Rendered(const Pvr &pvr, bool drawn);
    // The game's thread is at a frame from now, or only waits for the next (port/scene.h's FrameTime)
    void Working(bool working) {
        working ? m_scenes.frameTime.Busy() : m_scenes.frameTime.Idle();
    }
    void Frame(uint64_t frame, Pvr &video, const std::vector<int> &features);
    // The frame's sound as the board made it (44.1 kHz, two channels), and the soundtrack's files' (at `rate`)
    void Sound(const std::vector<int16_t> &samples, int filter);
    void Music(const std::vector<float> &samples, int rate);
    // Whether a scene or a clip waits for the renders as they come (run-ahead keeps none of its frames then: ahead_kept.h)
    bool Wanted() const {
        return m_sceneWanted || m_scenes.Recording();
    }
    // Whether the soundtrack's music should be made even when it is not heard (a video is being recorded)
    bool Recording() const {
        return m_video.Recording();
    }
    // The video finished and the clip's frames written (at the end)
    void End();

private:
    Setup m_setup;
    port::SceneExport m_scenes;
    port::VideoRecorder m_video;
    port::SoundFilter m_filter;
    float m_dcIn[2] = {}, m_dcOut[2] = {};
    std::vector<int16_t> m_sound;
    // (renders kept while a scene is wanted, by the frame buffer each was drawn into: the last one into each)
    std::map<uint32_t, std::shared_ptr<RenderSnapshot>> m_kept;
    RenderKeeper m_keeper;
    uint64_t m_renders = 0, m_wantedFrom = 0;
    bool m_sceneWanted = false;
    int m_sceneWaited = 0;
    std::string m_sceneUnder, m_sceneName; // (where the next Save scene goes: a check's folder, or exports/scenes)
    size_t m_firstCommand = SIZE_MAX;
    // (the Saved scenes page's rows, the newest first, and the one being made into a page)
    std::vector<recomp::scenes::Saved> m_saved;
    size_t m_firstSaved = SIZE_MAX;
    struct ScenePage {
        std::filesystem::path page;
        std::string why;
    };
    std::future<ScenePage> m_scenePage;
    void OpenScene(size_t which);
    // (checks)
    std::map<uint64_t, std::string> m_sceneAt;
    struct ClipAt {
        int frames = 0;
        std::string folder;
    };
    std::map<uint64_t, ClipAt> m_clipAt;
    struct VideoAt {
        uint64_t frames = 0;
        std::string file;
    };
    std::map<uint64_t, VideoAt> m_videoAt;
    uint64_t m_videoUntil = 0;
    int m_videoLines = 0;
    void VideoEnded(bool saved);

    std::string Folder(const char *under) const;
    std::string Name() const;
    void SaveScene();
    void ToggleClip(const std::vector<int> &features);
    void ToggleVideo(const std::vector<int> &features, const std::string &path = "");
    // (the render the display shows, if one was kept since a scene was wanted)
    std::shared_ptr<RenderSnapshot> ShownRender(Pvr &video) const;
    // What the port draws over the picture, now, for a scene of the render: made on this thread, put in by `make`
    port::SceneExport::Maker Maker(std::shared_ptr<RenderSnapshot> render, uint64_t frame);
};

} // namespace naomicomp
