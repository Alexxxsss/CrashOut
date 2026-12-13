#pragma once
#include <DirectXCollision.h>
#include <algorithm>
#include <cmath>

namespace CrashOut
{
    // The camera is at the origin in view space. A group can bypass further
    // distance checks only when its farthest AABB corner is within range.
    // 0 is the explicit unlimited-distance setting.
    inline bool FoliageCompletelyWithinDistance(const DirectX::BoundingBox& viewBounds, float distance)
    {
        if (distance <= 0) return true;
        const auto& c = viewBounds.Center;
        const auto& e = viewBounds.Extents;
        const float x = std::abs(c.x) + e.x;
        const float y = std::abs(c.y) + e.y;
        const float z = std::abs(c.z) + e.z;
        return x*x + y*y + z*z <= distance*distance;
    }

    // Reject only if the nearest AABB point lies outside range.
    inline bool FoliageWithinDistance(const DirectX::BoundingBox& viewBounds, float distance)
    {
        if (distance <= 0) return true;
        const auto& c = viewBounds.Center;
        const auto& e = viewBounds.Extents;
        const float x = (std::max)(0.f, std::abs(c.x) - e.x);
        const float y = (std::max)(0.f, std::abs(c.y) - e.y);
        const float z = (std::max)(0.f, std::abs(c.z) - e.z);
        return x*x + y*y + z*z <= distance*distance;
    }
}
