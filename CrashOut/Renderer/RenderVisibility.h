#pragma once
#include <DirectXCollision.h>

namespace CrashOut
{
    // Transform the local AABB to a conservative view-space AABB. This works
    // with non-uniform/negative scales and parent transforms (including shear).
    // Only use this for models whose vertices stay within their local bounds.
    inline bool IsStaticMeshVisible(const DirectX::BoundingFrustum& frustum,
        const DirectX::BoundingBox& localBounds, DirectX::FXMMATRIX worldView)
    {
        DirectX::BoundingBox viewBounds;
        localBounds.Transform(viewBounds, worldView);
        return frustum.Contains(viewBounds) != DirectX::DISJOINT;
    }
}
