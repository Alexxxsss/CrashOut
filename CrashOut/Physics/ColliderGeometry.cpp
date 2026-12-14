#include "ColliderGeometry.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace CrashOut::ColliderGeometry
{
    namespace
    {
        b3Vec3 Scaled(const DirectX::XMFLOAT3& v, const DirectX::XMFLOAT3& s)
        {
            return {v.x*s.x,v.y*s.y,v.z*s.z};
        }
        bool Finite(b3Vec3 v)
        {
            return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
        }
    }

    float SphereRadius(float radius,const DirectX::XMFLOAT3& scale)
    {
        // A sphere stays spherical even if the visual mesh is stretched.
        return radius*(std::max)({std::abs(scale.x),std::abs(scale.y),std::abs(scale.z)});
    }

    b3BoxHull BoundsHull(const DirectX::BoundingBox& bounds,const DirectX::XMFLOAT3& scale)
    {
        const auto center=Scaled(bounds.Center,scale);
        const auto e=Scaled(bounds.Extents,scale);
        // Flat models still have a thin solid collision shape.
        return b3MakeOffsetBoxHull((std::max)(std::abs(e.x),0.01f),
            (std::max)(std::abs(e.y),0.01f),(std::max)(std::abs(e.z),0.01f),center);
    }

    HullData SimplifiedHull(const std::vector<DirectX::XMFLOAT3>& vertices,const DirectX::XMFLOAT3& scale)
    {
        if(vertices.size()<4) return {nullptr,b3DestroyHull};
        // At most 26 support points, one per principal/diagonal direction.
        // This is a fixed-size convex approximation, not a triangle-by-triangle
        // collider, so collision cost is independent of the source poly count.
        std::array<b3Vec3,26> directions{};
        size_t count=0;
        for(int x=-1;x<=1;++x) for(int y=-1;y<=1;++y) for(int z=-1;z<=1;++z)
            if(x||y||z) directions[count++]={float(x),float(y),float(z)};
        std::array<float,26> best;
        best.fill((std::numeric_limits<float>::lowest)());
        std::array<size_t,26> support{};
        for(size_t i=0;i<vertices.size();++i)
        {
            const auto v=Scaled(vertices[i],scale);
            if(!Finite(v)) return {nullptr,b3DestroyHull};
            for(size_t j=0;j<count;++j)
            {
                const auto projection=b3Dot(v,directions[j]);
                if(projection>best[j]) { best[j]=projection; support[j]=i; }
            }
        }
        std::sort(support.begin(),support.end());
        auto end=std::unique(support.begin(),support.end());
        std::vector<b3Vec3> points;
        for(auto it=support.begin();it!=end;++it) points.push_back(Scaled(vertices[*it],scale));
        return {b3CreateHull(points.data(),static_cast<int>(points.size()),26),b3DestroyHull};
    }

    MeshData TriangleMesh(const std::vector<DirectX::XMFLOAT3>& source,const std::vector<uint32_t>& sourceIndices,
        const DirectX::XMFLOAT3& scale)
    {
        if(source.size()<3 || sourceIndices.size()<3 || sourceIndices.size()%3 ||
            source.size()>static_cast<size_t>((std::numeric_limits<int>::max)()) ||
            sourceIndices.size()>static_cast<size_t>((std::numeric_limits<int>::max)()))
            return {nullptr,b3DestroyMesh};
        std::vector<b3Vec3> vertices;
        vertices.reserve(source.size());
        for(const auto& v:source)
        {
            const auto p=Scaled(v,scale);
            if(!Finite(p)) return {nullptr,b3DestroyMesh};
            vertices.push_back(p);
        }
        std::vector<int32_t> indices;
        indices.reserve(sourceIndices.size());
        // Negative scale reverses winding. Preserve the outward-facing side.
        const bool mirrored=(scale.x<0)^(scale.y<0)^(scale.z<0);
        for(size_t i=0;i<sourceIndices.size();i+=3)
        {
            const auto a=sourceIndices[i],b=sourceIndices[i+1],c=sourceIndices[i+2];
            if(a>=vertices.size() || b>=vertices.size() || c>=vertices.size()) return {nullptr,b3DestroyMesh};
            indices.push_back(static_cast<int32_t>(a));
            indices.push_back(static_cast<int32_t>(mirrored?c:b));
            indices.push_back(static_cast<int32_t>(mirrored?b:c));
        }
        b3MeshDef def{};
        def.vertices=vertices.data();
        def.indices=indices.data();
        def.vertexCount=static_cast<int>(vertices.size());
        def.triangleCount=static_cast<int>(indices.size()/3);
        // Weld duplicate position-only vertices (FBX UV/normal seams), then
        // let the native BVH and shared-edge information handle collision.
        def.weldVertices=true;
        def.weldTolerance=0.0001f;
        def.identifyEdges=true;
        // Already CCW in engine coordinates.
        def.clockWiseWinding=false;
        return {b3CreateMesh(&def,nullptr,0),b3DestroyMesh};
    }

    HeightData TerrainHeightField(const TerrainData& terrain,const DirectX::XMFLOAT3& scale)
    {
        if(scale.x<=0 || scale.y<=0 || scale.z<=0) return {nullptr,b3DestroyHeightField};
        terrain.Validate();
        const int width=terrain.Width()+1,depth=terrain.Depth()+1;
        std::vector<float> heights;
        heights.reserve(size_t(width)*depth);
        float minimum=(std::numeric_limits<float>::max)(),maximum=(std::numeric_limits<float>::lowest)();
        for(int z=0;z<depth;++z) for(int x=0;x<width;++x)
        {
            const float h=terrain.Get(x,z).height;
            heights.push_back(h);
            minimum=(std::min)(minimum,h); maximum=(std::max)(maximum,h);
        }
        b3HeightFieldDef def{};
        def.heights=heights.data();
        def.countX=width;
        def.countZ=depth;
        def.scale={terrain.HeightCellSize()*scale.x,scale.y,terrain.HeightCellSize()*scale.z};
        if(!Finite(def.scale)) return {nullptr,b3DestroyHeightField};
        def.globalMinimumHeight=minimum;
        def.globalMaximumHeight=maximum;
        // Both TerrainData and Box3D use the same diagonal and upward normal.
        def.clockwiseWinding=false;
        return {b3CreateHeightField(&def),b3DestroyHeightField};
    }
}
