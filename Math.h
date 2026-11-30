#pragma once
#include "imgui.h"
#include <cmath>
#include <algorithm>

namespace Math {

struct Vector2 {
    float x = 0.0f;
    float y = 0.0f;

    bool IsFinite() const {
        return std::isfinite(x) && std::isfinite(y);
    }
};

struct Vector3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    bool IsFinite() const {
        return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);
    }

    float DistanceTo(const Vector3& o) const {
        const float dx = x - o.x;
        const float dy = y - o.y;
        const float dz = z - o.z;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    }
};

// Column-major 4x4 matrix (standard Unity Matrix4x4 layout)
struct Matrix4x4 {
    float m[16] = {0};

    bool IsFinite() const {
        for (int i = 0; i < 16; ++i) {
            if (!std::isfinite(m[i])) return false;
        }
        return true;
    }

    static Matrix4x4 Multiply(const Matrix4x4& a, const Matrix4x4& b) {
        Matrix4x4 r{};
        for (int col = 0; col < 4; ++col) {
            for (int row = 0; row < 4; ++row) {
                r.m[col * 4 + row] =
                    a.m[0 * 4 + row] * b.m[col * 4 + 0] +
                    a.m[1 * 4 + row] * b.m[col * 4 + 1] +
                    a.m[2 * 4 + row] * b.m[col * 4 + 2] +
                    a.m[3 * 4 + row] * b.m[col * 4 + 3];
            }
        }
        return r;
    }
};

// Unity View-Projection WorldToScreen (column-major VP matrix: proj * view)
inline bool WorldToScreen(const Vector3& worldPos,
                          const Matrix4x4& viewMatrix,
                          ImVec2 screenSize,
                          ImVec2& outScreen) {
    if (!worldPos.IsFinite() || !viewMatrix.IsFinite()) return false;
    if (screenSize.x <= 1.0f || screenSize.y <= 1.0f) return false;

    const float* m = viewMatrix.m;
    const float clipX = m[0] * worldPos.x + m[4] * worldPos.y + m[8]  * worldPos.z + m[12];
    const float clipY = m[1] * worldPos.x + m[5] * worldPos.y + m[9]  * worldPos.z + m[13];
    const float clipW = m[3] * worldPos.x + m[7] * worldPos.y + m[11] * worldPos.z + m[15];

    if (!std::isfinite(clipW) || clipW < 0.001f) {
        return false;
    }

    const float invW = 1.0f / clipW;
    const float ndcX = clipX * invW;
    const float ndcY = clipY * invW;

    const float sx = (screenSize.x * 0.5f) * (1.0f + ndcX);
    const float sy = (screenSize.y * 0.5f) * (1.0f - ndcY);

    if (!std::isfinite(sx) || !std::isfinite(sy)) return false;

    // Reject far off-screen garbage coordinates
    const float margin = 200.0f;
    if (sx < -margin || sx > screenSize.x + margin ||
        sy < -margin || sy > screenSize.y + margin) {
        return false;
    }

    outScreen = ImVec2(sx, sy);
    return true;
}

// Map world (X, Z) to 2D minimap coordinates with Blue/Red side flip
inline ImVec2 MapToMinimap(const Vector3& worldPos,
                           float mapMinX, float mapMaxX,
                           float mapMinZ, float mapMaxZ,
                           ImVec2 minimapPos,
                           float minimapSize,
                           bool flipRedSide) {
    const float spanX = (mapMaxX - mapMinX);
    const float spanZ = (mapMaxZ - mapMinZ);
    if (spanX <= 0.001f || spanZ <= 0.001f) return minimapPos;

    float nx = (worldPos.x - mapMinX) / spanX;
    float nz = (worldPos.z - mapMinZ) / spanZ;

    nx = std::clamp(nx, 0.0f, 1.0f);
    nz = std::clamp(nz, 0.0f, 1.0f);

    if (flipRedSide) {
        nx = 1.0f - nx;
        nz = 1.0f - nz;
    }

    // Screen Y grows downward while world Z grows upward
    const float px = minimapPos.x + nx * minimapSize;
    const float py = minimapPos.y + (1.0f - nz) * minimapSize;
    return ImVec2(px, py);
}

} // namespace Math
