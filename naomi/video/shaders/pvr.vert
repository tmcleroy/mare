#version 450
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// A PowerVR2 vertex: its screen position in pixels and its 1/w. The clip w is w itself, so the GPU interpolates the
// texture coordinates and colours with perspective as the PowerVR2 does. 1/w goes on as it is (screen-linear) for the
// fog, and as its plane for the depth test: worked out at each pixel, as the chip does. The GPU's own mixing of the three
// corners is too rough where two planes nearly touch (Crazy Taxi's shadows, their volumes' floor just under the road).
layout(location = 0) in vec3 position; // x, y (pixels), z = 1/w
layout(location = 1) in vec2 uv;
layout(location = 2) in vec4 base;
layout(location = 3) in vec4 offs;
layout(location = 4) in uint flags;
layout(location = 5) in uint clip;
layout(location = 6) in vec4 plane;  // its 1/w's plane: a place on the board's picture, 1/w there, and how much more a pixel right
layout(location = 7) in vec3 plane2; // and a pixel down; its corners' least and most

layout(set = 1, binding = 0) uniform Frame {
    vec4 size; // render width and height in pixels, 1/width, 1/height
};

layout(location = 0) out vec2 vUv;
layout(location = 1) out vec4 vBase;
layout(location = 2) out vec4 vOffs;
layout(location = 3) noperspective out float vZ;
layout(location = 4) flat out uint vFlags;
layout(location = 5) flat out uint vClip;
layout(location = 6) flat out vec4 vPlane;
layout(location = 7) flat out vec3 vPlane2;

void main() {
    // w as a part of the triangle's nearest corner's (plane2.z; 0: NAOMI 2), for only its corners' ratios count. 1/w itself goes
    // to 4e30 in Samurai Shodown VI: a card that multiplies two such w's has 0, and left out all but the far scenery
    float nearest = plane2.z > 0.0 && plane2.z < 3e38 ? max(plane2.z, 1e-7) : 1.0;
    float z = max(position.z, max(nearest * 1e-20, 1e-7));
    float w = nearest / z;
    vec2 ndc = vec2(position.x * size.z * 2.0 - 1.0, 1.0 - position.y * size.w * 2.0);
    gl_Position = vec4(ndc * w, 0.5 * w, w);
    vUv = uv;
    vBase = base;
    vOffs = offs;
    vZ = position.z;
    vPlane = plane;
    vPlane2 = plane2;
    vFlags = flags;
    vClip = clip;
}
