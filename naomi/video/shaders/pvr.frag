#version 450
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// A PowerVR2 pixel: the user clip, the texture and shading instruction, the offset colour, the colour clamp, the fog, the
// punch-through alpha test. The depth written is 1/w made to fit 0-1 (keeping its order: the ISP's compare modes become
// the GPU's) by a power of two, the scene's own (GpuRenderer::DepthScale), so that a depth buffer of floats tells it
// apart as finely near as far: a game's 1/w can be millionths in the distance and 10 to the 30th for its fighters.
layout(location = 0) in vec2 vUv;
layout(location = 1) in vec4 vBase;
layout(location = 2) in vec4 vOffs;
layout(location = 3) noperspective in float vZ;
layout(location = 4) flat in uint vFlags;
layout(location = 5) flat in uint vClip;
layout(location = 6) flat in vec4 vPlane; // (video/shaders/pvr.vert)
layout(location = 7) flat in vec3 vPlane2;

layout(set = 2, binding = 0) uniform sampler2D tex;
layout(set = 3, binding = 0) uniform Pixel {
    vec4 params;    // alpha reference, fog density, the board's pixels as the target's, the columns before the board's first
    vec4 fogColour; // (the table's fog; a: the board's last column of tiles)
    vec4 fogVertex;
    vec4 clampMost, clampLeast;
    uvec4 fogTable[32]; // (128 entries, FOG_TABLE's words)
    vec4 pass;      // (x: 1 while only the depth of what hides all behind it is written, before the see-through polygons;
                    // y: what this scene's 1/w is multiplied by for the depth buffer, a power of two)
};

layout(location = 0) out vec4 colour;

// The tiles it is drawn in: clip's bits 0-5, 6-9, 10-15, 16-19 the first and last column and row, 20-21 the mode (2 inside
// them, 3 outside), 22 and 23 whether it goes on left and right of the board's columns (widescreen)
bool clipped() {
    uint mode = (vClip >> 20) & 3u;
    if (mode < 2u) {
        return false;
    }
    ivec2 at = ivec2(floor((gl_FragCoord.xy / params.z - vec2(params.w, 0.0)) / 32.0));
    int last = int(fogColour.a);
    if (at.x < 0) {
        if ((vClip & (1u << 22)) == 0u) return true;
        at.x = 0;
    } else if (at.x > last) {
        if ((vClip & (1u << 23)) == 0u) return true;
        at.x = last;
    }
    bool inside = at.x >= int(vClip & 63u) && at.y >= int((vClip >> 6) & 15u) && at.x <= int((vClip >> 10) & 63u) && at.y <= int((vClip >> 16) & 15u);
    return inside != (mode == 2u);
}

// The table's fog at this depth: 1/w times the density, from 1 to 256, its exponent and 4 bits the entry
float fog() {
    float s = clamp(vZ * params.y, 1.0, 255.9999);
    float e = floor(log2(s));
    float m = (s * exp2(-e) - 1.0) * 16.0;
    uint i = min(uint(e) * 16u + uint(m), 127u);
    uint entry = fogTable[i >> 2][i & 3u];
    return mix(float((entry >> 8) & 255u), float(entry & 255u), fract(m)) / 255.0;
}

// A mipmapped texture, by the chip's own rule (video/board_raster.cpp's levelScale and Shade): how many texels a pixel goes
// over, the larger of right and down, times the D adjust in quarters; the level is that rounded down to a power of two (a
// GPU's own choice is half a level blurrier), and the part of the next one goes evenly from one power to the next. Every
// level is read half a texel of the largest one up and left, not of its own
float along(vec2 d) {
    d = abs(d);
    return max(d.x, d.y) + 0.41421 * min(d.x, d.y);
}
vec4 ofLevels(vec2 uv, vec2 right, vec2 down) {
    float size = float(textureSize(tex, 0).x);
    uint adjust = (vFlags >> 11) & 15u;
    float over = max(along(right), along(down)) * size * float(adjust == 0u ? 4u : adjust) / 4.0;
    float level = 0.0, next = 0.0;
    if (over >= 1.0) {
        level = min(floor(log2(over)), 16.0);
        next = clamp(over * exp2(-level) - 1.0, 0.0, 1.0);
    }
    float last = log2(size) + 0.01;
    level = min(level, floor(last));
    float each = exp2(level), half_ = (vFlags & (1u << 17)) != 0u ? 0.5 / size : 0.0;
    vec4 c = textureLod(tex, uv + half_ * (each - 1.0), level);
    if ((vFlags & (1u << 16)) != 0u && level + 1.0 <= last) {
        c = mix(c, textureLod(tex, uv + half_ * (2.0 * each - 1.0), level + 1.0), next);
    }
    return c;
}

// flags: bits 0-1 shading instruction, 2 textured, 3 offset colour, 4 ignore texture alpha, 5 punch-through, 6-7 the fog
// (0 the table's, 1 the vertices', 2 none, 3 the table's as the colour), 8 colour clamp, 9 the second pass of a trilinear
// texture (nothing: the GPU mixes the levels in the first), 10 hides what is behind it whatever its alpha,
// 11-14 the D adjust, 15 mipmapped, 16 mixed between two levels, 17 smooth
void main() {
    vec2 right = dFdx(vUv), down = dFdy(vUv);
    if (clipped() || (vFlags & 512u) != 0u) {
        discard;
    }
    vec4 base = vBase;
    vec4 c = base;
    if ((vFlags & 4u) != 0u) {
        // (a place on the very edge between two texels is the one's that the texture goes on to: never one outside the piece
        // of it a panel shows, which is another panel's. Project Justice's came out a line off, with such a line beside them)
        vec2 onwards = mix(vec2(1.0), vec2(-1.0), lessThan(right + down, vec2(0.0))) / (512.0 * vec2(textureSize(tex, 0)));
        vec2 uv = (vFlags & (1u << 17)) != 0u ? vUv : vUv + onwards;
        vec4 t = (vFlags & (1u << 15)) != 0u ? ofLevels(uv, right, down) : textureGrad(tex, uv, right, down);
        if ((vFlags & 16u) != 0u) {
            t.a = 1.0;
        }
        uint shading = vFlags & 3u;
        if (shading == 0u) {
            c = t;
        } else if (shading == 1u) {
            c = vec4(t.rgb * base.rgb, t.a);
        } else if (shading == 2u) {
            c = vec4(mix(base.rgb, t.rgb, t.a), base.a);
        } else {
            c = t * base;
        }
        if ((vFlags & 8u) != 0u) {
            c.rgb += vOffs.rgb;
        }
    }
    c = clamp(c, 0.0, 1.0);
    if ((vFlags & 256u) != 0u) {
        c = max(min(c, clampMost), clampLeast);
    }
    uint fogged = (vFlags >> 6) & 3u;
    if (fogged == 0u) {
        c.rgb = mix(c.rgb, fogColour.rgb, fog());
    } else if (fogged == 1u && (vFlags & 8u) != 0u) {
        c.rgb = mix(c.rgb, fogVertex.rgb, clamp(vOffs.a, 0.0, 1.0));
    } else if (fogged == 3u) {
        c = vec4(fogColour.rgb, fog());
    }
    if ((vFlags & 32u) != 0u && c.a < params.x) {
        discard;
    }
    bool depthOnly = pass.x != 0.0;
    if (depthOnly && (vFlags & 1024u) == 0u && c.a < 0.998) {
        discard;
    }
    colour = c;
    vec2 from = gl_FragCoord.xy / params.z - vPlane.xy;
    float z = vPlane2.z == 0.0 ? vZ : clamp(vPlane.z + vPlane.w * from.x + vPlane2.x * from.y, vPlane2.y, vPlane2.z); // (none: NAOMI 2)
    float at = z > 0.0 ? min(z * pass.y, 1.0) : 0.0; // (what is no number is behind all)
    // (a hair farther for that pass, so that rounding never hides a pixel behind itself)
    gl_FragDepth = depthOnly ? at * 0.999999 : at;
}
