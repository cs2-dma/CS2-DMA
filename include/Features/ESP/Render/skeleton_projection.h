#pragma once

#include "Features/ESP/esp.h"
#include "Features/ESP/Render/presentation_policy.h"
#include <imgui.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace esp::render {
    inline void DrawHeadContour(ImDrawList& draw, const PlayerData& player, const Vector3& offset,
        const Vector3& fallbackHead, uint64_t now, const view_matrix_t& matrix,
        float width, float height, float scale, float thickness, ImU32 color) {
        if (!std::isfinite(width) || !std::isfinite(height) || width <= 1.0f || height <= 1.0f)
            return;

        Vector3 ends[2] = {fallbackHead, fallbackHead};
        float radius = 3.5f;
        const uint64_t poseDelta = player.hitboxesUpdatedAtUs > player.bonesUpdatedAtUs
            ? player.hitboxesUpdatedAtUs - player.bonesUpdatedAtUs
            : player.bonesUpdatedAtUs - player.hitboxesUpdatedAtUs;
        if (player.hasHitboxes && player.bonesUpdatedAtUs && poseDelta <= 50000u &&
            player.hitboxesUpdatedAtUs && now >= player.hitboxesUpdatedAtUs && now - player.hitboxesUpdatedAtUs <= 150000u) {
            for (int i = 0; i < (std::min)(static_cast<int>(player.hitboxCount), static_cast<int>(kMaximumPlayerHitboxes)); ++i) {
                const auto& capsule = player.hitboxes[i];
                if (capsule.valid && capsule.hitgroup == 1 && IsFiniteVec(capsule.start) &&
                    IsFiniteVec(capsule.end) && capsule.radius > 0.0f && capsule.radius < 16.0f &&
                    ((capsule.start + capsule.end) * 0.5f + offset - fallbackHead).Length() < 24.0f) {
                    ends[0] = capsule.start + offset;
                    ends[1] = capsule.end + offset;
                    radius = capsule.radius;
                    break;
                }
            }
        }
        radius *= std::isfinite(scale) ? std::clamp(scale, 0.5f, 2.0f) : 1.0f;
        if (!std::isfinite(radius) || radius <= 0.0f)
            return;

        const float row0Scale = std::sqrt(
            matrix[0][0] * matrix[0][0] +
            matrix[0][1] * matrix[0][1] +
            matrix[0][2] * matrix[0][2]);
        const float row1Scale = std::sqrt(
            matrix[1][0] * matrix[1][0] +
            matrix[1][1] * matrix[1][1] +
            matrix[1][2] * matrix[1][2]);
        if (!std::isfinite(row0Scale) || !std::isfinite(row1Scale))
            return;

        const auto projectEnd = [&](const Vector3& world, ImVec2& outScreen, float& outRx, float& outRy) noexcept -> bool {
            if (!IsFiniteVec(world))
                return false;
            const float w = matrix[3][0] * world.x + matrix[3][1] * world.y + matrix[3][2] * world.z + matrix[3][3];
            if (w < 0.01f || !std::isfinite(w))
                return false;
            const float cx = matrix[0][0] * world.x + matrix[0][1] * world.y + matrix[0][2] * world.z + matrix[0][3];
            const float cy = matrix[1][0] * world.x + matrix[1][1] * world.y + matrix[1][2] * world.z + matrix[1][3];
            const float invW = 1.0f / w;
            const float sx = (1.0f + cx * invW) * (width * 0.5f);
            const float sy = (1.0f - cy * invW) * (height * 0.5f);
            if (!std::isfinite(sx) || !std::isfinite(sy))
                return false;
            outScreen = ImVec2(sx, sy);
            outRx = row0Scale * radius * invW * (width * 0.5f);
            outRy = row1Scale * radius * invW * (height * 0.5f);
            return std::isfinite(outRx) && std::isfinite(outRy) && outRx >= 0.0f && outRy >= 0.0f;
        };

        ImVec2 s0{}, s1{};
        float rx0 = 0.0f, ry0 = 0.0f, rx1 = 0.0f, ry1 = 0.0f;
        const bool valid0 = projectEnd(ends[0], s0, rx0, ry0);
        const Vector3 endDelta = ends[1] - ends[0];
        const bool sameEnds =
            (endDelta.x * endDelta.x + endDelta.y * endDelta.y + endDelta.z * endDelta.z) <= 0.01f;
        const bool valid1 = sameEnds ? false : projectEnd(ends[1], s1, rx1, ry1);
        if (!valid0 && !valid1)
            return;

        // Precomputed 16-segment unit circle avoids per-player std::cos/std::sin calls.
        static constexpr std::array<ImVec2, 16> kUnitCircle16 = {{
            { 1.0000000f,  0.0000000f}, { 0.9238795f,  0.3826834f},
            { 0.7071068f,  0.7071068f}, { 0.3826834f,  0.9238795f},
            { 0.0000000f,  1.0000000f}, {-0.3826834f,  0.9238795f},
            {-0.7071068f,  0.7071068f}, {-0.9238795f,  0.3826834f},
            {-1.0000000f,  0.0000000f}, {-0.9238795f, -0.3826834f},
            {-0.7071068f, -0.7071068f}, {-0.3826834f, -0.9238795f},
            { 0.0000000f, -1.0000000f}, { 0.3826834f, -0.9238795f},
            { 0.7071068f, -0.7071068f}, { 0.9238795f, -0.3826834f}
        }};
        // Precomputed 9-step half-circle from -pi/2 to +pi/2 around local +X axis.
        static constexpr std::array<ImVec2, 9> kHalfCircle9 = {{
            { 0.0000000f, -1.0000000f}, { 0.3826834f, -0.9238795f},
            { 0.7071068f, -0.7071068f}, { 0.9238795f, -0.3826834f},
            { 1.0000000f,  0.0000000f}, { 0.9238795f,  0.3826834f},
            { 0.7071068f,  0.7071068f}, { 0.3826834f,  0.9238795f},
            { 0.0000000f,  1.0000000f}
        }};

        if (valid0 && valid1) {
            const float dx = s1.x - s0.x;
            const float dy = s1.y - s0.y;
            const float distSq = dx * dx + dy * dy;
            if (distSq >= 0.25f) {
                const float invDist = 1.0f / std::sqrt(distSq);
                const float ux = dx * invDist;
                const float uy = dy * invDist;
                const float px = -uy;
                const float py = ux;
                std::array<ImVec2, 18> contour{};
                for (int i = 0; i < 9; ++i) {
                    const float lx = kHalfCircle9[i].x;
                    const float ly = kHalfCircle9[i].y;
                    const float vx = ux * lx + px * ly;
                    const float vy = uy * lx + py * ly;
                    contour[i] = ImVec2(s1.x + vx * rx1, s1.y + vy * ry1);
                    contour[9 + i] = ImVec2(s0.x - vx * rx0, s0.y - vy * ry0);
                }
                draw.AddPolyline(contour.data(), 18, IM_COL32(0, 0, 0, 180), thickness + 1.4f, ImDrawFlags_Closed);
                draw.AddPolyline(contour.data(), 18, color, thickness, ImDrawFlags_Closed);
                return;
            }
        }

        const ImVec2 center = valid0 ? s0 : s1;
        const float rx = valid0 ? rx0 : rx1;
        const float ry = valid0 ? ry0 : ry1;
        std::array<ImVec2, 16> contour{};
        for (int i = 0; i < 16; ++i)
            contour[i] = ImVec2(center.x + kUnitCircle16[i].x * rx, center.y + kUnitCircle16[i].y * ry);
        draw.AddPolyline(contour.data(), 16, IM_COL32(0, 0, 0, 180), thickness + 1.4f, ImDrawFlags_Closed);
        draw.AddPolyline(contour.data(), 16, color, thickness, ImDrawFlags_Closed);
    }
}
