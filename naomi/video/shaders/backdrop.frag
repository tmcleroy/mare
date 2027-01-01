#version 450
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; from spelunkomp.
// The live blurred backdrop beside the picture (Side art: Blurred game, port/backdrop.h): the game's picture smaller and
// smaller, then blurred, then stretched over the window to cover it. One pass of it (the part of the source drawn is
// the vertex stage's uv, video/shaders/present.vert):
//   blur: xy the distance between the taps in the source's uv (0, 0: one tap, a plain smaller copy: a linear tap
//         between four texels is their mean), z how bright (the dimming)
layout(location = 0) in vec2 vUv;
layout(set = 2, binding = 0) uniform sampler2D picture;
layout(set = 3, binding = 0) uniform Params {
    vec4 blur;
} u;
layout(location = 0) out vec4 colour;

void main() {
    vec3 c = texture(picture, vUv).rgb;
    if (u.blur.x != 0.0 || u.blur.y != 0.0) {
        const float w[5] = float[](0.2270270270, 0.1945945946, 0.1216216216, 0.0540540541, 0.0162162162);
        c *= w[0];
        for (int i = 1; i < 5; i++) {
            const vec2 d = u.blur.xy * float(i);
            c += (texture(picture, vUv + d).rgb + texture(picture, vUv - d).rgb) * w[i];
        }
    }
    colour = vec4(c * u.blur.z, 1.0);
}
