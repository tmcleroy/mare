// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; from cps2recomp's port/scene.cpp (spelunkomp's copy: its files,
// scene.json and clip writers, so that cps2recomp's scene diorama opens what this saves).

#include "scene.h"
#include "../recomp-common/i18n.h"

#include "png_write.h"

#include <SDL3/SDL_cpuinfo.h>
#include <SDL3/SDL_thread.h>
#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>

namespace port {

namespace {
    std::filesystem::path PathOf(const std::string &text) {
        return std::filesystem::path(std::u8string(text.begin(), text.end()));
    }
    // A folder of its own under `under` ("name", or "name 2" and on), made; "" if it could not be
    std::string NewFolder(const std::string &under, const std::string &name) {
        std::error_code error;
        std::string folder = under + name;
        for (int n = 2; std::filesystem::exists(PathOf(folder), error); n++) {
            folder = under + name + " " + std::to_string(n);
        }
        std::filesystem::create_directories(PathOf(folder), error);
        return error ? "" : folder + "/";
    }
    std::string Hex(uint32_t colour) {
        char text[8];
        snprintf(text, sizeof(text), "#%02x%02x%02x", colour & 0xFF, (colour >> 8) & 0xFF, (colour >> 16) & 0xFF);
        return text;
    }
    std::string Quoted(const std::string &text) {
        std::string out = "\"";
        for (const char c : text) {
            if (c == '"' || c == '\\') {
                out += '\\';
            }
            out += c;
        }
        return out + "\"";
    }
    std::string Number(double value) {
        char text[32];
        snprintf(text, sizeof(text), "%.6g", value);
        return text;
    }
    // The memory programs could have now, in MB: as Linux says it; elsewhere, half of the machine's
    size_t AvailableMegabytes() {
#ifdef __linux__
        if (FILE *f = fopen("/proc/meminfo", "r")) {
            char line[128];
            unsigned long long kilobytes = 0;
            while (fgets(line, sizeof line, f) && sscanf(line, "MemAvailable: %llu", &kilobytes) != 1) {
            }
            fclose(f);
            if (kilobytes) {
                return static_cast<size_t>(kilobytes >> 10);
            }
        }
#endif
        return static_cast<size_t>(std::max(SDL_GetSystemRAM(), 0)) / 2;
    }
    bool WriteAll(const std::string &path, const std::string &text) {
        FILE *f = fopen(path.c_str(), "wb");
        if (!f) {
            return false;
        }
        const bool written = fwrite(text.data(), 1, text.size(), f) == text.size();
        return fclose(f) == 0 && written;
    }
    // (`fast`: a clip's frames, written as fast as zlib goes, so that the writers keep up with the game)
    bool Png(const std::string &path, const std::vector<uint32_t> &pixels, int width, int height, bool alpha, bool fast = false) {
        return WritePng(path.c_str(), pixels.data(), static_cast<uint32_t>(width), static_cast<uint32_t>(height), alpha, fast ? 1 : 6);
    }

    // `pixels` (w x h) turned `degrees` clockwise, as port/turn.h turns the board's picture; w and h swapped for a quarter
    void Turn(std::vector<uint32_t> &pixels, int &w, int &h, int degrees) {
        if (degrees % 360 == 0 || pixels.empty()) {
            return;
        }
        const int tw = degrees % 180 ? h : w, th = degrees % 180 ? w : h;
        std::vector<uint32_t> out(pixels.size());
        for (int oy = 0; oy < th; oy++) {
            for (int ox = 0; ox < tw; ox++) {
                int x = ox, y = oy;
                switch (degrees) {
                case 90: x = oy; y = h - 1 - ox; break;
                case 180: x = w - 1 - ox; y = h - 1 - oy; break;
                case 270: x = w - 1 - oy; y = ox; break;
                default: break;
                }
                out[static_cast<size_t>(oy) * tw + ox] = pixels[static_cast<size_t>(y) * w + x];
            }
        }
        pixels.swap(out);
        w = tw;
        h = th;
    }

    std::string LayerJson(const SceneLayer &layer, bool still) {
        std::string json = "{\"name\": " + Quoted(layer.name);
        if (layer.board != "overlay") {
            json += ", \"board\": " + Quoted(layer.board) + ", \"kind\": " + Quoted(layer.kind);
            if (!layer.extra.empty()) {
                json += ", " + layer.extra;
            }
        }
        if (still) {
            json += ", \"file\": " + (layer.empty ? std::string("null") : Quoted(layer.name + ".png"));
        } else {
            json += ", \"folder\": " + Quoted(layer.name);
        }
        return json + "}";
    }
    std::string BoxesJson(const Scene &scene) {
        std::string json;
        for (const SceneBox &box : scene.boxes) {
            json += std::string(json.empty() ? "" : ", ") + "{\"player\": " + (box.player < 0 ? "null" : std::to_string(box.player + 1)) +
                    ", \"kind\": " + Quoted(box.kind) + ", \"x\": " + std::to_string(box.x) + ", \"y\": " + std::to_string(box.y) +
                    ", \"width\": " + std::to_string(box.width) + ", \"height\": " + std::to_string(box.height) +
                    ", \"colour\": " + Quoted(Hex(box.colour)) + ", \"fill\": " + std::to_string(box.fill) +
                    (box.round ? ", \"round\": true" : "") + "}";
        }
        return "[" + json + "]";
    }

    // A scene's files: `picture` and its layers' (the empty ones not written), named a still's "<layer>.png", a clip's
    // "<layer>/0001.png"
    bool WriteScene(const Scene &scene, const std::string &folder, int number, FrameTime *time = nullptr) {
        auto path = [&](const std::string &name) {
            if (number <= 0) {
                return folder + name + ".png";
            }
            char file[16];
            snprintf(file, sizeof(file), "%04d.png", number);
            std::error_code error;
            std::filesystem::create_directories(PathOf(folder + name), error);
            return folder + name + "/" + file;
        };
        const bool fast = number > 0;
        bool written = Png(path("picture"), scene.picture, scene.width, scene.height, false, fast);
        for (const auto *list : {&scene.layers, &scene.overlays}) {
            for (const SceneLayer &layer : *list) {
                if (!layer.empty) {
                    if (time) {
                        time->Wait();
                    }
                    written = Png(path(layer.name), layer.pixels, layer.width ? layer.width : scene.width, layer.height ? layer.height : scene.height,
                                  true, fast) &&
                              written;
                }
            }
        }
        return written;
    }

    // `name` into `names` (the order of a clip's layers): after the one before it in this frame's, if that is there
    void Merge(std::vector<std::string> &names, const std::string &name, const std::string &before) {
        if (std::find(names.begin(), names.end(), name) != names.end()) {
            return;
        }
        const auto after = std::find(names.begin(), names.end(), before);
        names.insert(before.empty() ? names.begin() : after == names.end() ? names.end() : after + 1, name);
    }
} // namespace

void TurnScene(Scene &scene, int degrees) {
    degrees = ((degrees % 360) + 360) % 360;
    if (degrees == 0) {
        return;
    }
    const int w = scene.width, h = scene.height;
    auto turn = [&](std::vector<uint32_t> &pixels) {
        int tw = w, th = h;
        Turn(pixels, tw, th, degrees);
    };
    turn(scene.picture);
    for (SceneLayer &layer : scene.layers) {
        turn(layer.pixels);
    }
    if (degrees % 180) {
        std::swap(scene.width, scene.height);
        scene.pixelAspect = 1 / scene.pixelAspect;
    }
}

void FrameTime::Busy() {
    m_busyFrom = SDL_GetTicksNS();
}

void FrameTime::Idle() {
    if (m_busyFrom.exchange(0)) {
        std::lock_guard<std::mutex> lock(m_lock);
        m_idle.notify_all();
    }
}

void FrameTime::Wait() {
    if (!m_busyFrom) {
        return;
    }
    std::unique_lock<std::mutex> lock(m_lock);
    for (uint64_t from; (from = m_busyFrom) != 0;) {
        const uint64_t now = SDL_GetTicksNS();
        if (now >= from + kMost) {
            return;
        }
        m_idle.wait_for(lock, std::chrono::nanoseconds(from + kMost - now));
    }
}

SceneExport::~SceneExport() {
    frameTime.Idle();
    {
        std::lock_guard<std::mutex> lock(m_lock);
        m_stopping = true;
    }
    m_wake.notify_all();
    for (std::thread &writer : m_writers) {
        writer.join();
    }
}

std::string SceneExport::Save(const Scene &scene, const std::string &under, const std::string &name) {
    const std::string folder = NewFolder(under, name);
    if (folder.empty() || !WriteScene(scene, folder, 0)) {
        return "SCENE NOT SAVED";
    }
    std::string json = "{\n  \"kind\": \"scene\",\n  \"frame\": " + std::to_string(scene.frame) + ",\n  \"width\": " +
                       std::to_string(scene.width) + ",\n  \"height\": " + std::to_string(scene.height) + ",\n  \"pixelAspect\": " +
                       Number(scene.pixelAspect) + ",\n  \"backdrop\": " + Quoted(Hex(scene.backdrop)) +
                       (scene.note.empty() ? "" : ",\n  \"note\": " + Quoted(scene.note)) + ",\n  \"picture\": \"picture.png\",\n  \"layers\": [\n";
    for (size_t n = 0; n < scene.layers.size(); n++) {
        json += "    " + LayerJson(scene.layers[n], true) + (n + 1 < scene.layers.size() ? ",\n" : "\n");
    }
    json += "  ]";
    if (!scene.overlays.empty()) {
        json += ",\n  \"overlays\": [\n";
        for (size_t n = 0; n < scene.overlays.size(); n++) {
            json += "    " + LayerJson(scene.overlays[n], true) + (n + 1 < scene.overlays.size() ? ",\n" : "\n");
        }
        json += "  ],\n  \"boxes\": " + BoxesJson(scene);
    }
    json += "\n}\n";
    if (!WriteAll(folder + "scene.json", json)) {
        return "SCENE NOT SAVED";
    }
    fprintf(stderr, "scene: %s\n", folder.c_str());
    const size_t at = folder.find("exports/");
    return recomp::i18n::TrFormat("SCENE SAVED  {}", {at == std::string::npos ? folder : folder.substr(at)});
}

std::string SceneExport::StartClip(const std::string &under, const std::string &name, int frames, double fps) {
    {
        std::lock_guard<std::mutex> lock(m_lock);
        if (m_clip.on || m_finishing || !m_jobs.empty() || m_writing) {
            return "A CLIP IS STILL BEING SAVED";
        }
        m_failed = false;
        m_names.clear();
        m_overlayNames.clear();
        m_layerJson.clear();
        m_overlayJson.clear();
        m_frameJson.clear();
    }
    m_clip.folder = NewFolder(under, name);
    if (m_clip.folder.empty()) {
        return "CLIP NOT SAVED";
    }
    m_clip.wanted = frames;
    m_clip.taken = 0;
    m_clip.missed = 0;
    m_clip.fps = fps;
    m_clip.on = true;
    // (3 GB is a 10 second clip of Initial D's, whose renders are 5 MB each; what the machine has free less 4 GB, which
    // must stay free, with the writers' own memory allowed for)
    const size_t available = AvailableMegabytes(), spare = available > 4096 ? (available - 4096) * 5 / 8 : 0;
    m_mostBytes = std::clamp<size_t>(spare, 256, 3072) << 20;
    if (m_writers.empty()) {
        const unsigned threads = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 4u);
        for (unsigned n = 0; n < threads; n++) {
            m_writers.emplace_back([this] { Writer(); });
        }
    }
    return "RECORDING SCENE CLIP";
}

void SceneExport::Missed() {
    // (no scene this frame: a frame of the clip fewer; none for as long as the clip was to be, and it ends)
    if (m_clip.on && ++m_clip.missed >= m_clip.wanted) {
        StopClip();
    }
}

void SceneExport::Frame(uint64_t frame, Maker make, size_t bytes) {
    if (!m_clip.on) {
        return;
    }
    Job job;
    job.folder = m_clip.folder;
    job.number = ++m_clip.taken;
    job.frame = frame;
    job.make = std::move(make);
    job.bytes = bytes;
    {
        std::unique_lock<std::mutex> lock(m_lock);
        if (m_waiting >= m_mostBytes) {
            frameTime.Idle(); // (the writers go on while it waits)
        }
        m_done.wait(lock, [this] { return m_waiting < m_mostBytes; });
        m_waiting += bytes;
        m_jobs.push_back(std::move(job));
    }
    m_wake.notify_one();
    if (m_clip.taken >= m_clip.wanted) {
        StopClip();
    }
}

void SceneExport::StopClip() {
    if (!m_clip.on) {
        return;
    }
    m_clip.on = false;
    std::lock_guard<std::mutex> lock(m_lock);
    m_finalFolder = m_clip.folder;
    m_finalFrames = m_clip.taken;
    m_finalFps = m_clip.fps;
    m_finishing = true;
    if (m_jobs.empty() && m_writing == 0) {
        Finish();
    }
}

// (with the lock held: the clip's frames all written) scene.json, from what the writers gathered
void SceneExport::Finish() {
    m_finishing = false;
    auto list = [](const std::vector<std::string> &names, std::map<std::string, std::string> &json) {
        std::string out;
        for (size_t n = 0; n < names.size(); n++) {
            out += "    " + json[names[n]] + (n + 1 < names.size() ? ",\n" : "\n");
        }
        return out;
    };
    std::string frames;
    for (const auto &[number, line] : m_frameJson) {
        frames += std::string(frames.empty() ? "" : ",\n") + line;
    }
    const std::string json = "{\n  \"kind\": \"clip\",\n  \"width\": " + std::to_string(m_width) + ",\n  \"height\": " +
                             std::to_string(m_height) + ",\n  \"pixelAspect\": " + Number(m_pixelAspect) + ",\n  \"fps\": " +
                             Number(m_finalFps) + ",\n  \"frames\": " + std::to_string(m_frameJson.size()) +
                             (m_note.empty() ? "" : ",\n  \"note\": " + Quoted(m_note)) + ",\n  \"picture\": \"picture\",\n  \"layers\": [\n" +
                             list(m_names, m_layerJson) + "  ]" +
                             (m_overlayNames.empty() ? "" : ",\n  \"overlays\": [\n" + list(m_overlayNames, m_overlayJson) + "  ]") +
                             ",\n  \"frameList\": [\n" + frames + "\n  ]\n}\n";
    const bool written = m_frameJson.empty() || WriteAll(m_finalFolder + "scene.json", json);
    std::string folder = m_finalFolder;
    if (const size_t at = folder.find("exports/"); at != std::string::npos) {
        folder = folder.substr(at);
    }
    if (m_failed || !written) {
        m_said = "CLIP NOT SAVED";
    } else if (m_frameJson.empty()) {
        m_said = "NO SCENE TO SAVE YET";
        std::error_code error;
        std::filesystem::remove_all(PathOf(m_finalFolder), error);
    } else {
        m_said = recomp::i18n::TrFormat("CLIP SAVED  {}", {folder});
    }
    m_saying = true;
    fprintf(stderr, "scene clip: %s (%zu frames)\n", m_finalFolder.c_str(), m_frameJson.size());
    m_done.notify_all();
}

void SceneExport::Writer() {
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW); // (and the threads it starts: the game first)
    for (;;) {
        Job job;
        {
            std::unique_lock<std::mutex> lock(m_lock);
            m_wake.wait(lock, [this] { return m_stopping || !m_jobs.empty(); });
            if (m_jobs.empty()) {
                return;
            }
            job = std::move(m_jobs.front());
            m_jobs.pop_front();
            m_writing++;
        }
        Scene scene;
        const bool made = job.make && job.make(scene);
        const bool written = made && WriteScene(scene, job.folder, job.number, &frameTime);
        job.make = nullptr; // (its render let go)
        std::lock_guard<std::mutex> lock(m_lock);
        m_writing--;
        m_waiting -= job.bytes;
        m_done.notify_all();
        m_failed = m_failed || (made && !written);
        if (made) {
            // (this frame's line of scene.json, and its layers' names in their order)
            std::string order, overlays, before;
            for (const SceneLayer &layer : scene.layers) {
                Merge(m_names, layer.name, before);
                before = layer.name;
                m_layerJson.try_emplace(layer.name, LayerJson(layer, false));
                if (!layer.empty) {
                    order += std::string(order.empty() ? "" : ", ") + Quoted(layer.name);
                }
            }
            before.clear();
            for (const SceneLayer &overlay : scene.overlays) {
                Merge(m_overlayNames, overlay.name, before);
                before = overlay.name;
                m_overlayJson.try_emplace(overlay.name, LayerJson(overlay, false));
                if (!overlay.empty) {
                    overlays += std::string(overlays.empty() ? "" : ", ") + Quoted(overlay.name);
                }
            }
            m_frameJson[job.number] = "    {\"number\": " + std::to_string(job.number) + ", \"frame\": " + std::to_string(job.frame) +
                                      ", \"backdrop\": " + Quoted(Hex(scene.backdrop)) + ", \"layers\": [" + order + "]" +
                                      (scene.overlays.empty() ? "" : ", \"overlays\": [" + overlays + "], \"boxes\": " + BoxesJson(scene)) + "}";
            m_width = scene.width;
            m_height = scene.height;
            m_pixelAspect = scene.pixelAspect;
            m_note = scene.note;
        }
        if (m_finishing && m_jobs.empty() && m_writing == 0) {
            Finish();
        }
    }
}

void SceneExport::Drain() {
    frameTime.Idle();
    std::unique_lock<std::mutex> lock(m_lock);
    m_done.wait(lock, [this] { return m_jobs.empty() && m_writing == 0 && !m_finishing; });
}

bool SceneExport::TakeSaid(std::string &said) {
    std::lock_guard<std::mutex> lock(m_lock);
    if (!m_saying) {
        return false;
    }
    m_saying = false;
    said = m_said;
    return true;
}

} // namespace port
