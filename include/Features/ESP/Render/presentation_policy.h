#pragma once

#include "Game/Schema/structs.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <emmintrin.h>
#include <string>
#include <string_view>

namespace esp::render {
    struct DistanceReadout {
        uintptr_t pawn=0;
        uint32_t handle=0;
        uint64_t scene=0;
        int meters=-1;
        int Update(uintptr_t nextPawn, uint32_t nextHandle, uint64_t epoch, float distance) {
            if (!std::isfinite(distance) || distance<0 || distance>10000) return -1;
            if (pawn!=nextPawn || handle!=nextHandle || scene!=epoch || meters<0 ||
                std::fabs(distance-static_cast<float>(meters))>0.75f)
                meters=static_cast<int>(std::round(distance));
            pawn=nextPawn; handle=nextHandle; scene=epoch;
            return meters;
        }
    };
    inline std::string FormatAmmo(int clip, int reserve, bool unitsKnown, bool asMagazines, uint16_t weapon) {
        if (clip < 0 || clip > 1000) return {};
        char text[64]{};
        if (!unitsKnown || reserve < 0 || reserve > 10000) std::snprintf(text,sizeof(text),"%d",clip);
        else {
            const bool shells=weapon==25 || weapon==27 || weapon==29 || weapon==35;
            const char* unit=asMagazines ? "mags" : shells ? "shells" : "rounds";
            std::snprintf(text,sizeof(text),"%d | %d %s",clip,reserve,unit);
        }
        return text;
    }
    inline int ValueMode(int mode, bool legacy) {
        return mode < 0 ? (legacy ? 1 : 2) : std::clamp(mode, 0, 2);
    }

    inline bool ShowBarValue(int mode, int value, bool legacy) {
        return value >= 0 && (ValueMode(mode, legacy) == 0 ||
            (ValueMode(mode, legacy) == 1 && value != 100));
    }

    inline int VisibilityState(bool visible, uint64_t sample, uint64_t now) {
        return sample && now >= sample && now - sample <= 150000u ? (visible ? 1 : 0) : 2;
    }

    struct HealthTrail {
        uint64_t identity = 0;
        uint64_t scene = 0;
        uint64_t lastUs = 0;
        uint64_t changedUs = 0;
        int value = 0;
        float peak = 0;

        float Update(uint64_t key, uint64_t epoch, int health, uint64_t now) {
            if (key == 0 || key != identity || epoch != scene || now < lastUs ||
                now - lastUs > 500000u || health <= 0 || health > value) {
                identity = key; scene = epoch; value = health;
                peak = static_cast<float>(health); changedUs = now;
            } else if (health < value) {
                peak = std::max(peak, static_cast<float>(value));
                value = health; changedUs = now;
            }
            const float dt = static_cast<float>(now - std::min(now, lastUs)) / 1000000.0f;
            if (now >= changedUs && now - changedUs > 90000u)
                peak = std::max(static_cast<float>(health), peak - 220.0f * std::min(dt, 0.05f));
            lastUs = now;
            return std::clamp(peak / 100.0f, 0.0f, 1.0f);
        }
    };

    inline bool ProjectUnclippedPoint(const Vector3& point, const view_matrix_t& matrix,
        float width, float height, ScreenPos& screen) noexcept {
        screen = {};
        if (!IsFiniteVec(point) || !std::isfinite(width) || !std::isfinite(height) ||
            width <= 1 || height <= 1) return false;
        const double w = static_cast<double>(matrix[3][0])*point.x +
            static_cast<double>(matrix[3][1])*point.y + static_cast<double>(matrix[3][2])*point.z + matrix[3][3];
        if (!std::isfinite(w) || w < 0.001) return false;
        const double x = static_cast<double>(matrix[0][0])*point.x +
            static_cast<double>(matrix[0][1])*point.y + static_cast<double>(matrix[0][2])*point.z + matrix[0][3];
        const double y = static_cast<double>(matrix[1][0])*point.x +
            static_cast<double>(matrix[1][1])*point.y + static_cast<double>(matrix[1][2])*point.z + matrix[1][3];
        screen = {static_cast<float>((1 + x/w)*width*0.5),
            static_cast<float>((1 - y/w)*height*0.5), true};
        return std::isfinite(screen.x) && std::isfinite(screen.y);
    }

    inline bool ProjectPlayerExtent(const Vector3& head, const Vector3& feet,
        const view_matrix_t& matrix, float width, float height,
        ScreenPos& screenHead, ScreenPos& screenFeet) noexcept {
        if (!ProjectUnclippedPoint(head,matrix,width,height,screenHead) ||
            !ProjectUnclippedPoint(feet,matrix,width,height,screenFeet)) return false;
        const float projectedHeight = screenFeet.y-screenHead.y;
        const float halfWidth = projectedHeight*0.25f;
        return std::isfinite(projectedHeight) && projectedHeight > 0 &&
            screenFeet.y >= 0 && screenHead.y <= height &&
            screenHead.x+halfWidth >= 0 && screenHead.x-halfWidth <= width;
    }

    inline bool ProjectWorldBounds(const Vector3& origin, const Vector3& mins,
        const Vector3& maxs, const view_matrix_t& matrix, float width, float height,
        ScreenPos& lower, ScreenPos& upper) noexcept {
        if (!IsFiniteVec(origin) || !IsFiniteVec(mins) || !IsFiniteVec(maxs) ||
            mins.x >= maxs.x || mins.y >= maxs.y || mins.z >= maxs.z ||
            !std::isfinite(width) || !std::isfinite(height) || width <= 1 || height <= 1) return false;
        std::array<std::array<double,3>,8> corners{};
        for (int i=0; i<8; ++i) {
            const Vector3 p = origin + Vector3{(i&1) ? maxs.x : mins.x,
                (i&2) ? maxs.y : mins.y, (i&4) ? maxs.z : mins.z};
            for (int j=0; j<3; ++j) {
                const int row = j==2 ? 3 : j;
                corners[i][j] = static_cast<double>(matrix[row][0])*p.x +
                    static_cast<double>(matrix[row][1])*p.y +
                    static_cast<double>(matrix[row][2])*p.z + matrix[row][3];
                if (!std::isfinite(corners[i][j])) return false;
            }
        }
        double minX=width, minY=height, maxX=0, maxY=0;
        bool projected=false;
        const auto accumulate = [&](const std::array<double,3>& p) {
            const double x=(1+p[0]/p[2])*width*0.5, y=(1-p[1]/p[2])*height*0.5;
            minX=std::min(minX,x); minY=std::min(minY,y);
            maxX=std::max(maxX,x); maxY=std::max(maxY,y); projected=true;
        };
        constexpr double nearW=0.001;
        for (int i=0; i<8; ++i) {
            const auto& a=corners[i];
            if (a[2]>=nearW) accumulate(a);
            for (int bit=1; bit<=4; bit*=2) {
                if ((i&bit)!=0) continue;
                const auto& b=corners[i|bit];
                if ((a[2]<nearW)==(b[2]<nearW)) continue;
                const double t=(nearW-a[2])/(b[2]-a[2]);
                accumulate({a[0]+(b[0]-a[0])*t,a[1]+(b[1]-a[1])*t,nearW});
            }
        }
        if (!projected || maxX<=0 || minX>=width || maxY<=0 || minY>=height) return false;
        lower={static_cast<float>(std::max(0.0,minX)),static_cast<float>(std::max(0.0,minY)),true};
        upper={static_cast<float>(std::min<double>(width,maxX)),static_cast<float>(std::min<double>(height,maxY)),true};
        return upper.x>lower.x && upper.y>lower.y;
    }

    struct ClipSpacePoint {
        float x = 0.0f;
        float y = 0.0f;
        float w = 0.0f;
        bool valid = false;
    };

    struct ViewMatrixColumns {
        __m128 col0{};
        __m128 col1{};
        __m128 col2{};
        __m128 col3{};

        static ViewMatrixColumns FromMatrix(const view_matrix_t& m) noexcept {
            ViewMatrixColumns cols;
            cols.col0 = _mm_set_ps(m[3][0], 0.0f, m[1][0], m[0][0]);
            cols.col1 = _mm_set_ps(m[3][1], 0.0f, m[1][1], m[0][1]);
            cols.col2 = _mm_set_ps(m[3][2], 0.0f, m[1][2], m[0][2]);
            cols.col3 = _mm_set_ps(m[3][3], 0.0f, m[1][3], m[0][3]);
            return cols;
        }
    };

    inline void ProjectBoneClipAndScreen(const Vector3& point, const ViewMatrixColumns& cols,
        float width, float height, ClipSpacePoint& outClip, ScreenPos& outScreen) noexcept {
        outClip = {};
        outScreen = {};
        if (!IsFiniteVec(point))
            return;
        const __m128 px = _mm_set1_ps(point.x);
        const __m128 py = _mm_set1_ps(point.y);
        const __m128 pz = _mm_set1_ps(point.z);
        __m128 clip = _mm_mul_ps(cols.col0, px);
        clip = _mm_add_ps(clip, _mm_mul_ps(cols.col1, py));
        clip = _mm_add_ps(clip, _mm_mul_ps(cols.col2, pz));
        clip = _mm_add_ps(clip, cols.col3);
        alignas(16) float v[4];
        _mm_store_ps(v, clip);
        if (!std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[3]))
            return;
        outClip = {v[0], v[1], v[3], true};
        if (v[3] >= 0.001f && std::isfinite(width) && std::isfinite(height)) {
            const float invW = 1.0f / v[3];
            const float sx = width * 0.5f + 0.5f * (v[0] * invW) * width;
            const float sy = height * 0.5f - 0.5f * (v[1] * invW) * height;
            if (std::isfinite(sx) && std::isfinite(sy)) {
                outScreen = {
                    sx,
                    sy,
                    sx >= -64.0f && sx <= (width + 64.0f) &&
                        sy >= -64.0f && sy <= (height + 64.0f)
                };
            }
        }
    }

    inline bool ClipProjectedClipPoints(const ClipSpacePoint& ca, const ClipSpacePoint& cb,
        float width, float height, ScreenPos& pa, ScreenPos& pb) noexcept {
        if (!ca.valid || !cb.valid || !std::isfinite(width) || !std::isfinite(height) ||
            width <= 1.0f || height <= 1.0f) {
            return false;
        }
        const double ax = ca.x, ay = ca.y, aw = ca.w;
        const double bx = cb.x, by = cb.y, bw = cb.w;
        const double da[5] = {aw - 0.001, aw + ax, aw - ax, aw + ay, aw - ay};
        const double db[5] = {bw - 0.001, bw + bx, bw - bx, bw + by, bw - by};
        double lo = 0.0, hi = 1.0;
        for (int n = 0; n < 5; ++n) {
            if (da[n] < 0.0 && db[n] < 0.0) return false;
            if ((da[n] < 0.0) != (db[n] < 0.0)) {
                const double t = da[n] / (da[n] - db[n]);
                if (da[n] < 0.0) lo = std::max(lo, t); else hi = std::min(hi, t);
            }
        }
        if (lo > hi) return false;
        const auto project = [&](double t) {
            const double w = aw + (bw - aw) * t;
            return ScreenPos{
                static_cast<float>((1.0 + (ax + (bx - ax) * t) / w) * width * 0.5),
                static_cast<float>((1.0 - (ay + (by - ay) * t) / w) * height * 0.5),
                true
            };
        };
        pa = project(lo);
        pb = project(hi);
        return std::isfinite(pa.x) && std::isfinite(pa.y) && std::isfinite(pb.x) && std::isfinite(pb.y);
    }

    inline bool ClipProjectedSegment(const Vector3& a, const Vector3& b,
        const view_matrix_t& matrix, float width, float height, ScreenPos& pa, ScreenPos& pb) {
        if (!IsFiniteVec(a) || !IsFiniteVec(b) || !std::isfinite(width) || !std::isfinite(height) ||
            width <= 1 || height <= 1) return false;
        const auto clip = [&](const Vector3& p) {
            return ClipSpacePoint{
                static_cast<float>(static_cast<double>(matrix[0][0]) * p.x +
                    static_cast<double>(matrix[0][1]) * p.y +
                    static_cast<double>(matrix[0][2]) * p.z + matrix[0][3]),
                static_cast<float>(static_cast<double>(matrix[1][0]) * p.x +
                    static_cast<double>(matrix[1][1]) * p.y +
                    static_cast<double>(matrix[1][2]) * p.z + matrix[1][3]),
                static_cast<float>(static_cast<double>(matrix[3][0]) * p.x +
                    static_cast<double>(matrix[3][1]) * p.y +
                    static_cast<double>(matrix[3][2]) * p.z + matrix[3][3]),
                true};
        };
        const ClipSpacePoint ca = clip(a);
        const ClipSpacePoint cb = clip(b);
        if (!std::isfinite(ca.x) || !std::isfinite(ca.y) || !std::isfinite(ca.w) ||
            !std::isfinite(cb.x) || !std::isfinite(cb.y) || !std::isfinite(cb.w)) {
            return false;
        }
        return ClipProjectedClipPoints(ca, cb, width, height, pa, pb);
    }

    inline Vector3 PoseRenderOffset(const Vector3& anchor, bool valid,
        const Vector3& core, const Vector3& render, uint64_t poseUs, uint64_t coreUs) {
        if (!valid || !IsFiniteVec(anchor) || !poseUs || !coreUs) return render - core;
        const uint64_t delta = poseUs > coreUs ? poseUs-coreUs : coreUs-poseUs;
        const Vector3 shift = render - anchor;
        return delta <= 150000u && shift.Length() < 128.0f ? shift : render - core;
    }

    inline std::array<int, 8> NormalizeFlagOrder(std::array<int, 8> input) {
        std::array<int, 8> result{};
        std::array<bool, 8> used{};
        int count = 0;
        used[5] = true;
        for (int id : input) if (id >= 0 && id < 8 && !used[id]) { result[count++] = id; used[id] = true; }
        for (int id = 0; id < 8; ++id) if (!used[id]) result[count++] = id;
        result[7] = 5;
        return result;
    }
}
