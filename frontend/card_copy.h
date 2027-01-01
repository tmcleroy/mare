// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// A G-Net's first start, on the screen: the board copying its card into its flash chips, which a real one takes two minutes or
// more over, run as fast as it goes. The game's own "Loading now" picture and bar, in a plain window of its own.
#pragma once

#include "../boards/zn/gpu.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace port {

class CardCopy {
public:
    CardCopy(const std::string &title, bool fullscreen, bool hidden)
        : m_title(title)
        , m_fullscreen(fullscreen)
        , m_hidden(hidden) {
    }
    ~CardCopy() {
        Close();
    }
    // After each of its frames; false once the player has closed it
    bool Show(const mare::zn::Gpu &gpu) {
        const uint64_t now = SDL_GetTicks();
        if (m_hidden || (m_window && now < m_next)) {
            return !m_left;
        }
        if (!m_window) {
            if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
                m_hidden = true;
                return true;
            }
            m_window = SDL_CreateWindow(m_title.c_str(), 960, 720, m_fullscreen ? SDL_WINDOW_FULLSCREEN : 0);
            m_renderer = m_window ? SDL_CreateRenderer(m_window, nullptr) : nullptr;
            if (!m_renderer) {
                Close();
                m_hidden = true;
                return true;
            }
        }
        m_next = now + 33;
        for (SDL_Event e; SDL_PollEvent(&e);) {
            m_left |= e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED;
        }
        std::vector<uint32_t> pixels;
        int w = 0, h = 0;
        gpu.Show(pixels, w, h);
        if (w != m_wide || h != m_high) {
            SDL_DestroyTexture(m_texture);
            m_texture = SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_XBGR8888, SDL_TEXTUREACCESS_STREAMING, w, h);
            m_wide = w;
            m_high = h;
        }
        SDL_UpdateTexture(m_texture, nullptr, pixels.data(), w * 4);
        int across = 0, down = 0;
        SDL_GetRenderOutputSize(m_renderer, &across, &down);
        const float tall = std::min(static_cast<float>(down), static_cast<float>(across) * 3 / 4), wide = tall * 4 / 3;
        const SDL_FRect to = {(static_cast<float>(across) - wide) / 2, (static_cast<float>(down) - tall) / 2, wide, tall};
        SDL_SetRenderDrawColor(m_renderer, 0, 0, 0, 255);
        SDL_RenderClear(m_renderer);
        SDL_RenderTexture(m_renderer, m_texture, nullptr, &to);
        SDL_RenderPresent(m_renderer);
        return !m_left;
    }
    bool Left() const {
        return m_left;
    }
    void Close() {
        if (m_texture) {
            SDL_DestroyTexture(m_texture);
        }
        if (m_renderer) {
            SDL_DestroyRenderer(m_renderer);
        }
        if (m_window) {
            SDL_DestroyWindow(m_window);
        }
        m_texture = nullptr;
        m_renderer = nullptr;
        m_window = nullptr;
    }

private:
    std::string m_title;
    bool m_fullscreen, m_hidden, m_left = false;
    SDL_Window *m_window = nullptr;
    SDL_Renderer *m_renderer = nullptr;
    SDL_Texture *m_texture = nullptr;
    int m_wide = 0, m_high = 0;
    uint64_t m_next = 0;
};

} // namespace port
