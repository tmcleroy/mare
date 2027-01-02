// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The PowerVR2's drawing on the GPU (SDL_GPU: Metal, Vulkan, Direct3D 12): a frame's display lists (video/ta_scene.h)
// as triangles with the polygons' blend, depth and texture states, into a render target per frame buffer address,
// at a chosen multiple of the board's resolution. At the board's own, the picture is worked out by the board's rules
// instead (video/board_raster.h) and only shown here: a GPU's blending and filtering are not the PowerVR2's. The window shows the render the display reads (FB_R_SOF1); where
// there is none (the BIOS's own drawing into the frame buffer), the board's frame buffer read out.
//
// The software renderer (video/soft_render) is the reference this follows.
#pragma once

#include "../video/see_through_order.h"
#include "../machine/beside.h"
#include "../../frontend/layer_mix.h"
#include "../machine/pvr.h"
#include "../video/soft_render.h"
#include "hud.h"

#include <array>
#include <SDL3/SDL.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace naomicomp {

class Pvr;

class GpuRenderer {
public:
    GpuRenderer() = default;
    ~GpuRenderer();
    // (window: nullptr to draw with no window of its own, read back with Capture: a shader's, port/shading.h)
    bool Init(SDL_Window *window, unsigned scale);
    // The window it shows its picture in from now on (nullptr: none; the one before is let go, and may be destroyed)
    bool SetWindow(SDL_Window *window);
    // Each picture shown at the screen's refresh (on, as ever), or as soon as it is made (Early frame's, port/early_frame.h:
    // IMMEDIATE, else MAILBOX, where the window has one)
    void SetVsync(bool on);
    // A STARTRENDER: the lists at PARAM_BASE drawn into the target for FB_W_SOF1
    void Render(Pvr &pvr);
    // Done with the scene Render was given (its lists made from it): before the board replaces it (Naomi::onReleaseScene)
    void ReleaseScene() {
        m_listsMaker.Wait();
    }
    // The window's picture: the render for FB_R_SOF1, else `fallback` (the frame buffer read out, 0xAABBGGRR)
    void Present(Pvr &pvr, const std::vector<uint32_t> &fallback, int fallbackWidth, int fallbackHeight, bool onlyFallback = false,
                 const std::vector<HudPanel> &panels = {}, int panelsWidth = 0, int panelsHeight = 0);
    // One frame less (Input latency): the newest picture drawn is taken for the one the display shows, a frame before the
    // game turns the display to it (FB_R_SOF1, set at the next vertical blank)
    bool oneFrameLess = false;
    uint64_t newestFor = 3; // (for so many runs after it was drawn: ShownBuffer)
    // Whether there is a render for what the display shows (else the frontend reads the frame buffer out)
    bool HasRenderFor(Pvr &pvr);
    // Run-ahead runs several frames for each picture shown: `run` numbers the frame being run (its pictures are kept with
    // it), `skipDrawing` leaves its pictures undrawn, and ShownRun is the number the picture now on the display was drawn
    // in (0: none is)
    uint64_t run = 0;
    bool skipDrawing = false;
    uint64_t ShownRun(Pvr &pvr);
    // The columns of the scene the render the display shows has at each side of the board's, in the board's columns (widescreen;
    // 0 for a 4:3 one)
    int ShownSide(Pvr &pvr);
    // The render the display shows, read back (for checks): RGBA bytes, its size, where the board's picture starts in it
    // (widescreen); false if there is none
    bool Capture(Pvr &pvr, std::vector<uint32_t> &rgba, uint32_t &width, uint32_t &height, uint32_t *boardLeft = nullptr);
    // The same for a video, without waiting: the picture is read beside the game, made smaller first (by the GPU) to `lines`
    // high if it is higher. `take` gives its pixels, on any thread, waiting there for the GPU: called once, always, before the
    // renderer goes. No `take` if the display shows no render, or (`full`) while kMostReads are still to be taken
    struct Reading {
        uint32_t width = 0, height = 0, boardLeft = 0;
        uint32_t side = 0; // (boardLeft where the scene is drawn there too, 0 where it is black)
        std::function<bool(std::vector<uint32_t> &rgba)> take;
        bool full = false;
    };
    Reading ReadLater(Pvr &pvr, uint32_t lines);
    // The same at the board's own resolution, for a shader: a picture the CPU is still at work on is waited for, and helped
    // with, by `take`, not here
    Reading BoardLater(Pvr &pvr);
    static constexpr int kMostReads = 8;
    unsigned scale = 1;
    // Flicker blend (the feature "flicker_blend"): Present shows a pixel the game draws every other frame as the mean of the
    // last two pictures (video/shaders/deflicker.frag)
    bool flickerBlend = false;
    // The graphics card's name, as its driver says it
    std::string CardName() const;
    // Off: the GPU draws at the board's resolution too ("Accuracy at 1x" at Fast)
    bool boardPicture = true;
    // Each triangle's depth worked out at each pixel, and the see-through ones put in order by where they cover each other. Not
    // for NAOMI 2: its scenes have so many triangles that a Steam Deck lost 12 of Initial D's 56 frames a second to it
    bool fineDepth = true;
    // Widescreen on (video/wide.h): the window's picture is 16:9; a render drawn wide fills it, a 4:3 one is in its middle
    bool wideOutput = false;
    // Full screen in an arcade resolution (recomp-common/arcade_screen.h): the window's picture fills the screen, whose
    // shape the monitor gives it (4:3: a 16:9 picture letterboxed in it)
    bool fill = false;
    // Scaling: Whole pixels: the picture at the largest whole multiple of the board's 480 lines that fits, its pixels sharp
    bool whole = false;
    // A game made for a monitor on its side: the picture shown turned this many quarters clockwise (port/turn.h), in a
    // 3:4 place for a quarter or three. The readout's panels are laid out on the picture as shown (upright), not turned
    int turn = 0;
    // The picture Present is given (its fallback) is already as the window shows it (the menu over the game): not turned
    bool asShown = false;
    // Side art: Blurred game (port/backdrop.h): -1 off; else Side art blur's choice. Where the picture leaves room in the window,
    // the picture itself is drawn under it, smaller, blurred and dimmed, in a few tiny passes on the GPU; nothing is read back
    int backdropStrength = -1;
    // Side art: On and Split (port/side_pictures.h): a layer of the window (red in the low byte, alpha in the high), stretched
    // over it and drawn under the picture where that leaves room; empty: none
    void SetSides(const std::vector<uint32_t> &pixels, int width, int height, bool sharp = false, const port::LayerParts *parts = nullptr); // (sharp: each pixel a block, the gadgets'; parts: what changed since the last given, or all of it)
    // Where the last Present put the picture, in the window's pixels
    SDL_FRect shownAt = {};
    // (--window-shot: the next Present draws the window's picture into a texture of its own too and writes it here, as a PNG)
    std::string windowShot;

private:
    struct Vertex {
        float x, y, z, u, v;
        float base[4], offs[4];
        uint32_t flags, clip; // (video/shaders/pvr.frag says what they hold)
    };
    // (a triangle's 1/w, for each of its vertices: video/shaders/pvr.vert. Beside the vertices, not in them: a scene with
    // fineDepth off has one for all, of zeros, and its vertices are no larger for it)
    using Plane = std::array<float, 7>;
    // A texture as the GPU has it, by what it was decoded from (TextureFor): the same bytes are decoded once, though the
    // memory they are in was written again (the board put back by rollback or run-ahead, a game's two frames in turn)
    struct Decoded {
        SDL_GPUTexture *texture = nullptr;
        size_t size = 0;
        uint64_t lastUsed = 0;
        uint64_t shape = 0; // (its width, height and levels, for m_spare)
    };
    struct CachedTexture {
        Decoded *decoded = nullptr;
        uint32_t address = 0, end = 0; // (the video memory it was read from)
        uint64_t pageSum = 0;          // (its pages' counts when it was read)
        uint32_t paletteGen = 0;
        bool usesPalette = false;
        uint64_t lastUsed = 0;
    };
    struct Target {
        uint64_t run = 0;
        SDL_GPUTexture *colour = nullptr;
        uint32_t width = 0, height = 0, side = 0; // (side: board columns added on each side, widescreen)
        std::shared_ptr<const std::vector<uint32_t>> pixels; // (a picture the CPU worked out, at the board's resolution: as `colour` has it; else none)
        uint64_t lastUsed = 0;
    };

    SDL_Window *m_window = nullptr;
    bool m_vsync = true;
    void ApplyVsync();
    SDL_GPUDevice *m_device = nullptr;
    SDL_GPUShader *m_pvrVert = nullptr, *m_pvrFrag = nullptr, *m_presentVert = nullptr, *m_presentFrag = nullptr, *m_hudFrag = nullptr;
    std::unordered_map<uint32_t, SDL_GPUGraphicsPipeline *> m_pipelines; // by blend and depth state
    SDL_GPUGraphicsPipeline *m_present = nullptr, *m_hudPipeline = nullptr; // (the window's: SetWindow)
    // (Flicker blend: its program and pipeline, the last three pictures shown and the blend, at the picture's size)
    SDL_GPUShader *m_deflickerFrag = nullptr;
    SDL_GPUGraphicsPipeline *m_deflickerPipeline = nullptr;
    SDL_GPUTexture *m_flickHistory[3] = {}, *m_flickOut = nullptr;
    uint32_t m_flickWidth = 0, m_flickHeight = 0;
    int m_flickHave = 0;
    uint64_t m_flickFrame = UINT64_MAX;
    SDL_GPUTexture *Deflicker(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *picture, uint32_t width, uint32_t height);
    // (Side art: Blurred game: its program and pipeline, and its textures, made in the window's format: a quarter of the
    // picture as shown, an eighth, and two the size of the blur: BuildBackdrop)
    SDL_GPUShader *m_backdropFrag = nullptr;
    SDL_GPUGraphicsPipeline *m_backdropPipeline = nullptr;
    SDL_GPUTextureFormat m_swapFormat = SDL_GPU_TEXTUREFORMAT_INVALID;
    SDL_GPUTexture *m_bd[4] = {};
    int m_bdW[4] = {}, m_bdH[4] = {};
    void BackdropPass(SDL_GPUCommandBuffer *cmd, SDL_GPURenderPass *pass, SDL_GPUTexture *target, SDL_GPUTexture *from, float stepX,
                      float stepY, float bright, const float *place, float quarters = 0);
    bool BuildBackdrop(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *picture, float shownW, float shownH);
    void ReleaseBackdropTextures();
    void WriteWindowShot(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *texture, uint32_t width, uint32_t height);
    std::unordered_map<uint32_t, SDL_GPUSampler *> m_samplers;
    SDL_GPUSampler *m_presentSampler = nullptr, *m_sharpSampler = nullptr;
    SDL_GPUTexture *m_depth = nullptr;
    // (with a stencil, which the modifier volumes are counted in; without one, where a GPU has no such format, none is drawn)
    SDL_GPUTextureFormat m_depthFormat = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
    uint32_t m_depthWidth = 0, m_depthHeight = 0;
    SDL_GPUTexture *m_white = nullptr;
    SDL_GPUTexture *m_fallback = nullptr;
    // The readout's panels (PlacePanels): their texture, what is in it, and the place the next one goes
    struct KeptPanel {
        std::shared_ptr<const std::vector<uint32_t>> pixels; // (held, so that its address stays its own)
        std::pair<int, int> at;
    };
    SDL_GPUTexture *m_hud = nullptr;
    uint32_t m_hudWidth = 0, m_hudHeight = 0;
    std::unordered_map<const void *, KeptPanel> m_hudKept;
    std::unordered_map<uint32_t, std::pair<int, int>> m_hudColours;
    uint32_t m_hudX = 0, m_hudY = 0, m_hudRow = 0;
    bool m_hudFresh = false;
    SDL_GPUTransferBuffer *m_hudUpload = nullptr;
    uint32_t m_hudUploadSize = 0;
    bool PlacePanels(SDL_GPUCommandBuffer *cmd, const std::vector<HudPanel> &panels);
    bool m_sidesSharp = false;
    SDL_GPUTexture *m_sides = nullptr; // (SetSides's, sent to the GPU by the next Present)
    std::vector<uint32_t> m_sidesPixels; // (kept: its parts change in it, m_sidesParts still to be sent)
    port::LayerParts m_sidesParts;
    uint32_t m_sidesWidth = 0, m_sidesHeight = 0;
    bool m_sidesStale = false;
    std::vector<std::pair<int, int>> m_hudSpots; // (each panel's place in m_hud; -1: left out)
    int m_fallbackWidth = 0, m_fallbackHeight = 0;
    // (kept from one render to the next for their memory: the scene's triangles by list, the translucent ones' order by
    // depth, the vertices made of them)
    std::vector<ta::Triangle> m_lists[5];
    std::vector<ta::Triangle> m_shadowed; // (those a modifier volume changes, as they are inside it)
    std::vector<std::pair<float, uint32_t>> m_order;
    SDL_GPUBuffer *m_vertexBuffer = nullptr;
    SDL_GPUBuffer *m_indexBuffer = nullptr;
    uint32_t m_indexCapacity = 0;
    uint32_t m_vertexCapacity = 0;
    SDL_GPUTransferBuffer *m_upload = nullptr;
    std::unordered_map<uint64_t, Decoded> m_decoded;
    size_t m_decodedBytes = 0;
    // Textures let go, by shape, for the next of the same one: making one takes some drivers most of a millisecond
    // (AMD's Direct3D 12 on an R9 380X: 0.8 ms), and Marvel vs. Capcom 2's fights ask for 25 new ones a picture
    struct Spare {
        SDL_GPUTexture *texture = nullptr;
        size_t bytes = 0;    // (as counted in m_spareBytes)
        uint64_t since = 0;  // (the picture it was let go at: the newest is taken first, and one nobody took for long is given back)
    };
    std::unordered_map<uint64_t, std::vector<Spare>> m_spare;
    size_t m_spareBytes = 0, m_spareMost = 0;
    std::unordered_map<uint64_t, CachedTexture> m_textures;
    std::map<uint32_t, Target> m_targets; // by FB_W_SOF1
    uint64_t m_frame = 0;
    SoftRenderer::Picture m_boardPixels; // (before the renderer that draws into it)
    SoftRenderer m_board;
    void RenderBoard(Pvr &pvr);
    void Settle(Pvr &pvr);
    void SettleShown(Pvr &pvr);
    uint32_t ShownBuffer(const Pvr &pvr) const; // the frame buffer whose picture is shown: FB_R_SOF1, or One frame less's
    uint32_t m_newest = 0;    // (the last picture drawn: its frame buffer, and the frame it was drawn in)
    uint64_t m_newestRun = 0;
    bool m_boardDrawing = false;
    // The picture being drawn, until it is done: by Settle on the game's thread, or before that by who shows it (BoardLater)
    struct BoardPicture {
        std::mutex lock;
        Pvr *pvr = nullptr;
        bool done = false;
        uint32_t width = 0, height = 0, side = 0;
        std::shared_ptr<const std::vector<uint32_t>> pixels;
    };
    std::shared_ptr<BoardPicture> m_boardNow;
    void FinishBoard(BoardPicture &picture);
    bool ShownAhead(Pvr &pvr, int &width, int &height, int &side) const;
    uint32_t m_boardBuffer = 0;
    uint64_t m_boardFrame = 0, m_boardWait = 0;
    uint64_t m_boardRun = 0;
    // (a read-back's: its own buffer, and the small texture the picture is made smaller in, kept for the next)
    struct ReadBack {
        std::atomic<bool> busy{false};
        SDL_GPUTransferBuffer *buffer = nullptr;
        uint32_t bufferSize = 0;
        SDL_GPUTexture *steps[4] = {}; // (each half of the one before, or the size wanted)
        uint32_t stepWidth[4] = {}, stepHeight[4] = {};
    };
    ReadBack m_reads[kMostReads];
    static void Widened(std::vector<uint32_t> &rgba, uint32_t &width, uint32_t &height, uint32_t side, uint32_t &boardLeft, bool wide);
    Target &TargetFor(uint32_t buffer, uint32_t width, uint32_t height, uint32_t side);
    // A render at more than the board's resolution: what Render read of the board, and what the lists' thread made of it
    // (a batch's state as numbers: Pipeline's and Sampler's, and the texture's TSP and TCW words)
    struct Batch {
        uint32_t first = 0, count = 0;
        uint32_t pipeline = 0, sampler = 0; // (pipeline: its state in bits, kStage on: what it does with the stencil)
        bool textured = false;
        bool hides = false; // (a see-through one drawn into the depth buffer first: MakeLists)
        bool indexed = false; // (`first` and `count` are of the indices, counted from the vertex `base`: Strips)
        uint32_t base = 0;
        uint64_t texture = 0;
    };
    // A list's strips as the GPU draws them best: each vertex once, and three numbers a triangle (NAOMI 2, whose scenes are a
    // hundred thousand triangles; a board with fineDepth on has something of its own in each triangle's vertices). The memory is
    // kept, and not cleared
    struct Strips {
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;
        size_t vertexCount = 0, indexCount = 0;
        std::vector<Batch> batches;
        uint32_t firstIndex = 0; // (its first index among all)
    };
    Strips m_strips[3]; // (the opaque list's, the punch-through one's, and the opaque ones darker, for where they are in a volume)
    // (the opaque polygons a volume darkens: which indices and vertices of theirs, and what they are drawn with)
    struct Shaded {
        size_t index, indexEnd, vertex, vertexEnd;
        Batch batch;
    };
    std::vector<Shaded> m_shaded;
    // (a vertex of a triangle cut to size, as it is darker: the cut is made after the darkening)
    struct Dark {
        size_t vertex;
        float base[3], offs[3];
    };
    std::vector<Dark> m_darkOnes;
    std::vector<ta::Triangle> m_insideOnes; // (the opaque triangles with second colours, when they are not kept in the scene's list)
    // A stretch of the picture's triangles made into vertices, on whichever thread: MakeLists puts them one behind the other
    struct Part {
        std::vector<Vertex> vertices;
        std::vector<Plane> planes;
        std::vector<Batch> batches; // (`first` within the part)
        uint32_t first = 0;         // (its first vertex among all)
        Strips *strips = nullptr;   // (in place of all that: the list's strips)
    };
    Part m_onePart; // (a triangle by itself among strips)
    std::vector<ta::Triangle> m_oneTriangle;
    struct Lists {
        Pvr *pvr = nullptr;
        const std::vector<uint32_t> *data = nullptr; // (the board's, read where it is until ReleaseScene)
        Pvr::WideView view;
        std::vector<ta::Span> passesLeftOut; // (the passes of the lists this render does not draw)
        uint32_t textControl = 0, buffer = 0, background = 0, xclip = 0, yclip = 0;
        uint32_t width = 0, height = 0, side = 0, tw = 0, th = 0;
        unsigned scale = 1;
        int rounding = 0;
        uint32_t backgroundWords[3] = {};    // (its ISP, TSP and TCW words)
        ta::Vertex backgroundCorners[3];     // (as the board has them)
        bool backgroundPlane = false;        // (more than one colour: painted as a polygon)
        float backgroundZ = 0, depthScale = 1; // (1/w; what every 1/w is multiplied by for the depth buffer: DepthScale)
        struct Pixel { // (the pixel shader's uniforms)
            float params[4], fogColour[4], fogVertex[4], clampMost[4], clampLeast[4];
            uint32_t fogTable[128];
            float pass[4];
        } pixel{};
        // (a modifier volume makes a polygon's own colours this much darker, or else gives it its second ones)
        bool darker = false;
        float shadowScale = 1;
        bool sorted = false, fineDepth = true;
        size_t seeThrough = 0; // (the first batch of the see-through list)
        std::unordered_map<uint64_t, SDL_GPUTexture *> textures; // (by TSP and TCW)
        std::vector<Batch> batches;
    };
    Lists m_listsNow;
    bool m_listsDrawing = false; // (made on m_listsMaker, and not yet drawn)
    struct Draw {
        uint32_t first, count;
        SDL_GPUGraphicsPipeline *pipeline;
        SDL_GPUTexture *texture;
        SDL_GPUSampler *sampler;
        bool depthOnly;
        bool indexed;
        uint32_t base;
    };
    std::vector<Draw> m_draws;
    void TexturesOf(Pvr &pvr, SDL_GPUCommandBuffer *cmd);
    void BackgroundOf(Pvr &pvr);
    static void PlaneOf(const ta::Vertex (&v)[3], float width, float height, Plane &out);
    bool BackgroundPolygon(ta::Triangle (&out)[2]) const;
    video::SeeThroughOrder m_seeThroughOrder;
    void PixelsOf(Pvr &pvr);
    static float DepthScale(float least, float most, float background);
    // `work` done for 0 to count - 1, by this thread and the two beside it (`few`: by this one alone)
    void Together(size_t count, bool few, const std::function<void(size_t)> &work);
    std::vector<Part> m_parts; // (kept from one render to the next, m_partCount of them now)
    size_t m_partCount = 0, m_vertexCount = 0, m_indexCount = 0;
    Beside m_helpers[2];
    void MakeLists();
    void DrawLists();
    Beside m_listsMaker; // (last: gone first, its work done)

    SDL_GPUShader *Shader(SDL_GPUShaderStage stage, const unsigned char *spirv, size_t spirvSize, const char *msl,
                          const unsigned char *dxbc, size_t dxbcSize, // (Direct3D 12's: Windows only, null elsewhere)
                          uint32_t samplers, uint32_t uniforms);
    // (state: bits 0-2 and 3-5 the blend's source and destination, 6-8 the depth mode, 9 the depth written, 10 blended, kStage
    // on a Stage)
    enum Stage : uint32_t { kPolygons, kVolumeSide, kVolumeEnd, kVolumeDropped, kInVolume, kDepthFirst };
    static constexpr unsigned kStage = 11;
    SDL_GPUGraphicsPipeline *Pipeline(uint32_t state);
    // (state: bit 0 linear, 1-2 and 3-4 how it goes on across and down, 5 mipmapped)
    SDL_GPUSampler *Sampler(uint32_t state);
    SDL_GPUTexture *TextureFor(Pvr &pvr, const struct TextureKey &key, SDL_GPUCommandBuffer *cmd);
    void UploadParts(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *texture, const uint32_t *pixels, uint32_t width, const port::LayerParts &parts);
    void Upload(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *texture, const void *pixels, uint32_t width, uint32_t height, uint32_t level = 0);
    // (the new textures of the picture being read: their pixels in one buffer, copied together)
    struct Staged {
        SDL_GPUTexture *texture;
        uint32_t at, row, width, height, level; // (at: bytes into the buffer; row: pixels from one row to the next)
    };
    void Stage(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *texture, const uint32_t *pixels, uint32_t width, uint32_t height, uint32_t level);
    void SendStaged(SDL_GPUCommandBuffer *cmd);
    std::vector<Staged> m_staged;
    SDL_GPUTransferBuffer *m_stage = nullptr;
    uint8_t *m_stagedMap = nullptr;
    uint32_t m_stageSize = 0, m_stagedBytes = 0;
};

} // namespace naomicomp
