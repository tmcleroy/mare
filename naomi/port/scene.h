// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; from cps2recomp's port/scene.h (spelunkomp's copy).
//
// The scene export: the picture shown, and its parts each by themselves as a PNG with nothing where the part has
// nothing, so that the picture can be taken apart and put together again; and a scene.json that says what each file
// is and the parts' order, back to front. The files are cps2recomp's, so its scene diorama (tools/diorama/diorama.html
// there) opens them. What the parts are is the board's (port/scene_take.h: the PowerVR2's display lists).
//
// Every layer of a scene is the picture's size, turned as the player sees it (a game made for a monitor on its side
// stood up). What the port draws over the picture (the training tools' hit boxes and writing) is in it too, as layers
// of its own, and the hit boxes are listed in scene.json.
//
// A clip is the same for each frame of a few seconds, in a folder per layer. The frames are made and written by
// threads beside the game: what the game thread hands over is what is needed to make them (`Maker`), not the pictures.
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace port {

struct SceneLayer {
    std::string name;
    std::string board = "game"; // ("game"; "overlay": what the port draws over the picture)
    std::string kind;           // ("polygons": a display list's; "background": the plane behind them)
    std::string extra;          // (more for scene.json, as `"key": value` pairs after a comma)
    int width = 0, height = 0;  // (0: the scene's)
    std::vector<uint32_t> pixels; // (red in the low byte, alpha in the top: how much of the layer is there)
    bool empty = true;
};

// A hit box the port shows, in the picture's pixels
struct SceneBox {
    int player = -1; // (-1: not said)
    std::string kind;
    int x = 0, y = 0, width = 0, height = 0;
    uint32_t colour = 0; // (red in the low byte)
    uint8_t fill = 0;    // (how solid its inside is, of 255)
    bool round = false;
};

struct Scene {
    int width = 0, height = 0;
    uint64_t frame = 0;
    uint32_t backdrop = 0;
    double pixelAspect = 1; // (a pixel's width over its height as the screen shows it)
    std::vector<uint32_t> picture;  // (as shown, solid)
    std::vector<SceneLayer> layers; // (back to front)
    std::vector<SceneLayer> overlays;
    std::vector<SceneBox> boxes;
    std::string note; // (scene.json's "note": how the layers were made)
};

// The scene turned `degrees` clockwise (the board's picture to the picture as shown: port/turn.h)
void TurnScene(Scene &scene, int degrees);

// When the game's thread is at a frame and when it only waits for the next: what can wait (a clip's frames taken apart)
// is done in between. Low priority alone is not enough: a thread on the other half of a processor core, or one filling
// the memory's bandwidth, slows the game whatever its priority
class FrameTime {
public:
    // The game's thread: at a frame from now, or done with it
    void Busy();
    void Idle();
    // Any other: waits while the game is at a frame (but not much longer than a frame takes: a game with no time to
    // spare is not to hold it up for ever)
    void Wait();

private:
    static constexpr uint64_t kMost = 25'000'000; // (ns)
    std::atomic<uint64_t> m_busyFrom{0};          // (0: not at one)
    std::mutex m_lock;
    std::condition_variable m_idle;
};

class SceneExport {
public:
    FrameTime frameTime;
    // What makes a frame's scene, on a writer thread (false: none could be made)
    using Maker = std::function<bool(Scene &)>;
    ~SceneExport();
    // A scene, in a folder of its own under `under` named `name`; what to say of it
    std::string Save(const Scene &scene, const std::string &under, const std::string &name);
    // A clip of the next `frames` frames at `fps`, in a folder of its own; what to say of it (it is begun, or why not)
    std::string StartClip(const std::string &under, const std::string &name, int frames, double fps);
    // Ended before its length, the frames so far kept
    void StopClip();
    bool Recording() const {
        return m_clip.on;
    }
    // Each frame the game ran and showed, while a clip is recorded: what makes its scene, and the memory that takes until it
    // is made. The game waits here only while the frames still to be made take more than there is memory for, so a clip is
    // never cut short
    void Frame(uint64_t frame, Maker make, size_t bytes);
    // A frame shown with no scene to take (the board's own drawing, the BIOS's): one fewer in the clip
    void Missed();
    // What is to be said now (a clip finished writing, or could not be): true once for each
    bool TakeSaid(std::string &said);
    // (checks: wait until the clip's frames are all written)
    void Drain();

private:
    size_t m_mostBytes = 0; // (what the frames still to be made may take: by the memory there was at the clip's start)
    struct Clip {
        std::atomic<bool> on{false};
        std::string folder;
        int wanted = 0, taken = 0, missed = 0;
        double fps = 60;
    } m_clip;
    struct Job {
        std::string folder;
        int number = 0;
        uint64_t frame = 0;
        Maker make;
        size_t bytes = 0;
    };
    std::mutex m_lock;
    std::condition_variable m_wake, m_done;
    std::deque<Job> m_jobs;
    size_t m_waiting = 0; // (the jobs' bytes, those being made too)
    std::vector<std::thread> m_writers;
    int m_writing = 0; // (jobs taken and not yet written)
    bool m_failed = false, m_stopping = false, m_finishing = false;
    // (the clip's scene.json, gathered as the writers finish frames: the layers' names in order, and each frame's line)
    std::vector<std::string> m_names, m_overlayNames;
    std::map<std::string, std::string> m_layerJson, m_overlayJson;
    std::map<int, std::string> m_frameJson;
    int m_width = 0, m_height = 0;
    double m_pixelAspect = 1;
    std::string m_note;
    std::string m_finalFolder;
    int m_finalFrames = 0;
    double m_finalFps = 60;
    std::string m_said;
    bool m_saying = false;
    void Writer();
    void Finish();
};

} // namespace port
