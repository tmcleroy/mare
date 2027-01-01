#version 450
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// A rectangle over the picture's place in the window, or a readout panel's (two triangles from the vertex index)
layout(set = 1, binding = 0) uniform Place {
    vec4 rect; // left, top, right, bottom in clip space
    vec4 uv;   // the part of the texture drawn there: left, top, right, bottom
    vec4 turn; // x: quarter turns clockwise the texture is shown at (a game made for a monitor on its side: port/turn.h)
};
layout(location = 0) out vec2 vUv;

void main() {
    vec2 corners[6] = vec2[](vec2(0, 0), vec2(1, 0), vec2(0, 1), vec2(1, 0), vec2(1, 1), vec2(0, 1));
    vec2 c = corners[gl_VertexIndex];
    gl_Position = vec4(mix(rect.x, rect.z, c.x), mix(rect.y, rect.w, c.y), 0.0, 1.0);
    int q = int(turn.x + 0.5);
    vec2 t = q == 1 ? vec2(c.y, 1.0 - c.x) : q == 2 ? vec2(1.0) - c : q == 3 ? vec2(1.0 - c.y, c.x) : c;
    vUv = mix(uv.xy, uv.zw, t);
}
