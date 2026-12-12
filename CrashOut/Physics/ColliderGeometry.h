#pragma once
#include <box3d/box3d.h>
#include <DirectXCollision.h>
#include <vector>
#include <cstdint>
#include "Terrain/TerrainData.h"
#include <memory>

namespace CrashOut::ColliderGeometry
{
    // Geometry is immutable after creation. Triangle/heightfield blobs must
    // outlive every shape that references them.
    using MeshData = std::unique_ptr<b3MeshData,decltype(&b3DestroyMesh)>;
    using HeightData = std::unique_ptr<b3HeightFieldData,decltype(&b3DestroyHeightField)>;
    using HullData = std::unique_ptr<b3HullData,decltype(&b3DestroyHull)>;

    float SphereRadius(float radius, const DirectX::XMFLOAT3& scale);
    b3BoxHull BoundsHull(const DirectX::BoundingBox& bounds, const DirectX::XMFLOAT3& scale);
    HullData SimplifiedHull(const std::vector<DirectX::XMFLOAT3>& vertices, const DirectX::XMFLOAT3& scale);
    MeshData TriangleMesh(const std::vector<DirectX::XMFLOAT3>& vertices, const std::vector<uint32_t>& indices, const DirectX::XMFLOAT3& scale);
    HeightData TerrainHeightField(const TerrainData& terrain, const DirectX::XMFLOAT3& scale);
}
