// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// A board's picture in the window, turned. turn.y = 0: each of the window's pixels is the nearest of the picture's. 1 (a picture with more
// pixels than the board's, the Internal resolution setting): the mean of those it covers, so that a window with fewer loses none
#version 450
layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 o_colour;
layout(set = 2, binding = 0) uniform sampler2D picture;
layout(set = 3, binding = 0, std140) uniform Params {
    ivec4 turn;
} u;

vec3 at(ivec2 t, ivec2 size, ivec2 own) {
    t = clamp(t, ivec2(0), size - 1);
    ivec2 p = t;
    if (u.turn.x == 1) {
        p = ivec2(t.y, own.y - 1 - t.x);
    } else if (u.turn.x == 2) {
        p = own - 1 - t;
    } else if (u.turn.x == 3) {
        p = ivec2(own.x - 1 - t.y, t.x);
    }
    return texelFetch(picture, p, 0).rgb;
}

void main() {
    ivec2 own = textureSize(picture, 0);
    ivec2 size = (u.turn.x & 1) != 0 ? own.yx : own;
    vec2 place = v_uv * vec2(size);
    if (u.turn.y == 0) {
        o_colour = vec4(at(ivec2(place), size, own), 1.0);
        return;
    }
    vec2 covers = max(abs(vec2(dFdx(place.x), dFdy(place.y))), vec2(0.0001));
    vec2 from = place - covers * 0.5, to = place + covers * 0.5;
    ivec2 first = ivec2(floor(from)), last = min(ivec2(floor(to)), first + 7);
    vec3 sum = vec3(0.0);
    float weights = 0.0;
    for (int y = first.y; y <= last.y; y++) {
        for (int x = first.x; x <= last.x; x++) {
            vec2 part = min(to, vec2(x + 1, y + 1)) - max(from, vec2(x, y));
            float weight = max(part.x, 0.0) * max(part.y, 0.0);
            sum += at(ivec2(x, y), size, own) * weight;
            weights += weight;
        }
    }
    o_colour = vec4(sum / max(weights, 0.000001), 1.0);
}
