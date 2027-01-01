#version 450
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The readouts over the picture: their own alpha, for the Overlay opacity (port/hud.cpp)
layout(location = 0) in vec2 vUv;
layout(set = 2, binding = 0) uniform sampler2D panels;
layout(location = 0) out vec4 colour;

void main() {
    colour = texture(panels, vUv);
}
