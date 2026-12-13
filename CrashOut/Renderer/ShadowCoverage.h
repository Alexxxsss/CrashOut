#pragma once
#include <algorithm>
#include <cmath>

namespace CrashOut
{
    // Platform-independent fitting math for directional light-space bounds.
    struct ShadowAxis
    {
        float center, span;
        bool Overlaps(float boxCenter,float extent) const
        {
            return std::abs(boxCenter-center)<=span*.5f+extent;
        }
    };
    inline ShadowAxis FitShadowAxis(float lo,float hi,float minSpan,float mapSize)
    {
        // Extra padding keeps the visible slice away from the border fade.
        float span=std::ceil((std::max)(minSpan,(hi-lo)*1.1f+8.f)/8.f)*8.f;
        float texel=span/mapSize;
        return {std::round((lo+hi)*.5f/texel)*texel,span};
    }
    inline float ShadowViewDistance(float distance,float nearPlane,float farPlane,float nearestTerrain)
    {
        float shadowFar=(std::min)(farPlane,(std::max)(distance,nearPlane+1.f));
        if(std::isfinite(nearestTerrain)&&nearestTerrain>distance*.5f)
            shadowFar=(std::min)(farPlane,(std::max)(shadowFar,nearestTerrain+distance*.5f));
        return shadowFar;
    }
}
