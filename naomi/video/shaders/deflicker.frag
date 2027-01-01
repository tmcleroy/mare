#version 450
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Flicker blend (port/gpu_render.cpp: Deflicker): a pixel that changed since the picture before and is back to what it
// was the picture before that (A, B, A: something the game draws every other frame) shown as the mean of the last two;
// any other pixel as it is. The three are the same size, read texel for texel
layout(location = 0) in vec2 vUv;
layout(set = 2, binding = 0) uniform sampler2D now;
layout(set = 2, binding = 1) uniform sampler2D before;
layout(set = 2, binding = 2) uniform sampler2D twoBefore;
layout(location = 0) out vec4 colour;

void main() {
    const vec3 a = texture(now, vUv).rgb, b = texture(before, vUv).rgb, c = texture(twoBefore, vUv).rgb;
    // (changed: by more than an eighth; back: to within a quarter of that change, so a background that shimmers a little
    // under what comes and goes still counts)
    const vec3 ab = abs(a - b), ac = abs(a - c);
    const float change = max(ab.r, max(ab.g, ab.b)), back = max(ac.r, max(ac.g, ac.b));
    const bool flicker = change > 32.0 / 255.0 && back * 4.0 < change;
    colour = vec4(flicker ? (a + b) * 0.5 : a, 1.0);
}
