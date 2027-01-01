// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "front_flow.h"

#include <algorithm>
#include <cmath>

namespace mare {

ImVec2 posed(const Pose &pose, ImVec2 flat) {
    const float x = (flat.x - pose.size.x / 2) * pose.scale, y = (flat.y - pose.size.y / 2) * pose.scale;
    const float across = pose.centre.x - pose.eye.x + x * std::cos(pose.turn), near = -x * std::sin(pose.turn);
    const float grow = pose.distance / std::max(pose.distance * .1f, pose.distance - near);
    return ImVec2(pose.eye.x + across * grow, pose.eye.y + (pose.centre.y - pose.eye.y + y) * grow);
}

namespace {

ImU32 between(ImU32 a, ImU32 b, float t) { return ImGui::ColorConvertFloat4ToU32(ImLerp(ImGui::ColorConvertU32ToFloat4(a), ImGui::ColorConvertU32ToFloat4(b), t)); }

ImDrawVert between(const ImDrawVert &a, const ImDrawVert &b, float t) {
    ImDrawVert v;
    v.pos = ImLerp(a.pos, b.pos, t);
    v.uv = ImLerp(a.uv, b.uv, t);
    v.col = a.col == b.col ? a.col : between(a.col, b.col, t);
    return v;
}

} // namespace

void put(ImDrawList *list, const ImDrawList &flat, const Pose &pose) {
    const auto colour = [&](ImU32 c) {
        const auto part = [&](int shift, float by) { return static_cast<ImU32>(static_cast<float>((c >> shift) & 255) * by) << shift; };
        return part(IM_COL32_R_SHIFT, pose.light) | part(IM_COL32_G_SHIFT, pose.light) | part(IM_COL32_B_SHIFT, pose.light) | part(IM_COL32_A_SHIFT, pose.alpha);
    };
    for (const ImDrawCmd &cmd : flat.CmdBuffer) {
        const float edge[4] = {std::max(cmd.ClipRect.x, 0.0f), std::max(cmd.ClipRect.y, 0.0f), std::min(cmd.ClipRect.z, pose.size.x), std::min(cmd.ClipRect.w, pose.size.y)};
        if (cmd.ElemCount == 0 || edge[0] >= edge[2] || edge[1] >= edge[3]) {
            continue;
        }
        list->PushTexture(cmd.TexRef);
        for (unsigned at = cmd.IdxOffset; at + 2 < cmd.IdxOffset + cmd.ElemCount; at += 3) {
            // (a triangle cut at four edges has at most seven corners)
            ImDrawVert shape[2][12];
            int count = 3, now = 0;
            for (int n = 0; n < 3; n++) {
                shape[0][n] = flat.VtxBuffer[static_cast<int>(cmd.VtxOffset + flat.IdxBuffer[static_cast<int>(at) + n])];
            }
            for (int side = 0; side < 4 && count; side++) {
                const auto inside = [&](const ImDrawVert &v) { // (how far)
                    const float place = side % 2 ? v.pos.y : v.pos.x;
                    return side < 2 ? place - edge[side] : edge[side] - place;
                };
                const ImDrawVert *from = shape[now];
                if (std::all_of(from, from + count, [&](const ImDrawVert &v) { return inside(v) >= 0; })) {
                    continue;
                }
                ImDrawVert *to = shape[1 - now];
                int kept = 0;
                for (int n = 0; n < count; n++) {
                    const ImDrawVert &a = from[n], &b = from[(n + 1) % count];
                    const float in_a = inside(a), in_b = inside(b);
                    if (in_a >= 0) {
                        to[kept++] = a;
                    }
                    if ((in_a >= 0) != (in_b >= 0)) {
                        to[kept++] = between(a, b, in_a / (in_a - in_b));
                    }
                }
                count = kept;
                now = 1 - now;
            }
            if (count < 3) {
                continue;
            }
            list->PrimReserve((count - 2) * 3, count);
            const unsigned first = list->_VtxCurrentIdx;
            for (int n = 0; n < count; n++) {
                const ImDrawVert &v = shape[now][n];
                list->PrimWriteVtx(posed(pose, v.pos), v.uv, colour(v.col));
            }
            for (int n = 2; n < count; n++) {
                list->PrimWriteIdx(static_cast<ImDrawIdx>(first));
                list->PrimWriteIdx(static_cast<ImDrawIdx>(first + static_cast<unsigned>(n) - 1));
                list->PrimWriteIdx(static_cast<ImDrawIdx>(first + static_cast<unsigned>(n)));
            }
        }
        list->PopTexture();
    }
}

void card_picture(ImDrawList &flat, ImTextureRef texture, float w, float h, ImVec2 size, float rounding, ImU32 tint, bool fit) {
    const float own = w / std::max(1.0f, h), box = size.x / size.y;
    ImVec2 a(0, 0), b(1, 1), from(0, 0), to = size;
    if (fit) {
        const ImVec2 shown = own > box ? ImVec2(size.x, size.x / own) : ImVec2(size.y * own, size.y);
        from = (size - shown) / 2;
        to = from + shown;
        rounding = 0;
    } else if (own > box) {
        a.x = (1 - box / own) / 2;
        b.x = 1 - a.x;
    } else {
        a.y = (1 - own / box) / 2;
        b.y = 1 - a.y;
    }
    // Where the strips meet: close together at the round corners, then even
    constexpr int kCorner = 7, kEven = 20;
    float cuts[2 * kCorner + kEven + 2];
    int count = 0;
    cuts[count++] = from.x;
    for (int n = 1; rounding > 0 && n <= kCorner; n++) {
        cuts[count++] = from.x + rounding * (1 - std::cos(IM_PI / 2 * static_cast<float>(n) / kCorner));
    }
    const float start = cuts[count - 1], end = to.x - (start - from.x);
    for (int n = 1; n <= kEven; n++) {
        cuts[count++] = start + (end - start) * static_cast<float>(n) / kEven;
    }
    for (int n = kCorner - 1; rounding > 0 && n >= 0; n--) {
        cuts[count++] = to.x - rounding * (1 - std::cos(IM_PI / 2 * static_cast<float>(n) / kCorner));
    }
    // Each strip's top and bottom, with an edge that fades over a pixel: slanted lines are smooth
    const auto inset = [&](float x) {
        const float in = std::min(x - from.x, to.x - x);
        return in >= rounding ? 0.0f : rounding - std::sqrt(std::max(0.0f, rounding * rounding - (rounding - in) * (rounding - in)));
    };
    const ImU32 none = tint & ~IM_COL32_A_MASK;
    flat.PushTexture(texture);
    flat.PrimReserve((count - 1) * 18, count * 4);
    const unsigned first = flat._VtxCurrentIdx;
    for (int n = 0; n < count; n++) {
        const float x = cuts[n], in = inset(x), high = (to.y - from.y) / 2 - in;
        const bool side = n == 0 || n == count - 1;
        const float ys[4] = {from.y + in, from.y + in + std::min(1.5f, high), to.y - in - std::min(1.5f, high), to.y - in};
        for (int k = 0; k < 4; k++) {
            const ImVec2 uv = a + (b - a) * ((ImVec2(x, ys[k]) - from) / (to - from));
            flat.PrimWriteVtx(ImVec2(x, ys[k]), uv, k == 0 || k == 3 || (side && rounding > 0) ? none : tint);
        }
    }
    for (int n = 0; n + 1 < count; n++) {
        for (int k = 0; k < 3; k++) {
            const unsigned v = first + static_cast<unsigned>(n * 4 + k);
            for (const unsigned i : {v, v + 4, v + 5, v, v + 5, v + 1}) {
                flat.PrimWriteIdx(static_cast<ImDrawIdx>(i));
            }
        }
    }
    flat.PopTexture();
}

} // namespace mare
