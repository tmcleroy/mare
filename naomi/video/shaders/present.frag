#version 450
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
layout(location = 0) in vec2 vUv;
layout(set = 2, binding = 0) uniform sampler2D picture;
layout(location = 0) out vec4 colour;

void main() {
    colour = vec4(texture(picture, vUv).rgb, 1.0);
}
