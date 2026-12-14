#include "TestSupport.h"
#include "Physics/ColliderGeometry.h"
#include <iostream>

using namespace CrashOut;
using namespace CrashOut::ColliderGeometry;
using DirectX::XMFLOAT3;

namespace
{
    struct World
    {
        b3WorldId id;
        World()
        {
            auto def=b3DefaultWorldDef();
            def.gravity={0,-9.81f,0};
            id=b3CreateWorld(&def);
        }
        ~World() { b3DestroyWorld(id); }
        b3BodyId StaticBody()
        {
            auto def=b3DefaultBodyDef(); def.type=b3_staticBody;
            return b3CreateBody(id,&def);
        }
        float DropSphere(float x,float z)
        {
            auto def=b3DefaultBodyDef(); def.type=b3_dynamicBody;
            def.position={x,5,z};
            const auto body=b3CreateBody(id,&def);
            auto shapeDef=b3DefaultShapeDef(); shapeDef.density=1.f;
            const b3Sphere sphere{{0,0,0},.5f};
            CHECK(b3Shape_IsValid(b3CreateSphereShape(body,&shapeDef,&sphere)));
            for(int i=0;i<240;++i) b3World_Step(id,1.f/60.f,4);
            return static_cast<float>(b3Body_GetPosition(body).y);
        }
    };
}

int main()
{
    try
    {
        CHECK(SphereRadius(.5f,{-2,1,3})==1.5f);
        DirectX::BoundingBox bounds({0,0,0},{2,0,2});
        const auto low=BoundsHull(bounds,{1,1,1});
        CHECK(low.base.vertexCount==8);
        {
            World world;
            auto shapeDef=b3DefaultShapeDef(); shapeDef.density=0;
            auto body=world.StaticBody();
            CHECK(b3Shape_IsValid(b3CreateHullShape(body,&shapeDef,&low.base)));
            CHECK(b3Body_GetShapeCount(body)==1);
            const float y=world.DropSphere(0,0);
            CHECK(y>.45f && y<.65f);
        }
        // Medium is one convex hull, limited to 26 support points even with many source vertices.
        std::vector<XMFLOAT3> points;
        for(int x=-5;x<=5;++x) for(int y=-5;y<=5;++y) for(int z=-5;z<=5;++z)
            points.push_back({x*.2f,y*.2f,z*.2f});
        auto medium=SimplifiedHull(points,{1,1,1});
        CHECK(bool(medium));
        CHECK(medium->vertexCount<=26);
        std::vector<XMFLOAT3> flat={{-2,0,-2},{-2,0,2},{2,0,-2},{2,0,2}};
        std::vector<uint32_t> indices={0,1,2,2,1,3};
        CHECK(!SimplifiedHull(flat,{1,1,1}));
        // High retains the two source triangles. Mirrored scale preserves upward winding.
        auto high=TriangleMesh(flat,indices,{-1,1,1});
        CHECK(bool(high));
        CHECK(high->triangleCount==2);
        {
            World world;
            auto shapeDef=b3DefaultShapeDef(); shapeDef.density=0;
            auto body=world.StaticBody();
            auto shape=b3CreateMeshShape(body,&shapeDef,high.get(),{1,1,1});
            CHECK(b3Shape_IsValid(shape) && b3Shape_GetType(shape)==b3_meshShape);
            CHECK(b3Body_GetShapeCount(body)==1);
            const float y=world.DropSphere(.3f,.2f);
            CHECK(y>.45f && y<.6f);
        } // World/shape destroyed before high's borrowed mesh memory.

        TerrainData terrain;
        terrain.chunksX=terrain.chunksZ=1;
        for(int z=0;z<=terrain.Depth();++z) for(int x=0;x<=terrain.Width();++x)
            terrain.samples[z*TerrainStride+x].height=2.f;
        auto height=TerrainHeightField(terrain,{1,1.5f,1});
        CHECK(bool(height));
        CHECK(height->columnCount==33 && height->rowCount==33);
        CHECK(!TerrainHeightField(terrain,{-1,1,1}));
        CHECK(terrain.SetResolutions(64,32));
        auto higherHeight=TerrainHeightField(terrain,{1,1.5f,1});
        CHECK(bool(higherHeight));
        CHECK(higherHeight->columnCount==65 && higherHeight->rowCount==65);
        CHECK(higherHeight->scale.x==.5f && higherHeight->scale.z==.5f);
        CHECK(terrain.LocalWidth()==32 && terrain.LocalDepth()==32);
        {
            World world;
            auto shapeDef=b3DefaultShapeDef(); shapeDef.density=0;
            auto shape=b3CreateHeightFieldShape(world.StaticBody(),&shapeDef,higherHeight.get());
            CHECK(b3Shape_IsValid(shape) && b3Shape_GetType(shape)==b3_heightShape);
            const float y=world.DropSphere(25.2f,24.3f);
            CHECK(y>3.45f && y<3.6f);
        }
        {
            World world;
            auto shapeDef=b3DefaultShapeDef(); shapeDef.density=0;
            auto shape=b3CreateHeightFieldShape(world.StaticBody(),&shapeDef,height.get());
            CHECK(b3Shape_IsValid(shape) && b3Shape_GetType(shape)==b3_heightShape);
            const float y=world.DropSphere(4.2f,4.3f);
            CHECK(y>3.45f && y<3.6f);
        }
        std::cout<<"Collider geometry and native collision tests passed\n";
        return 0;
    }
    catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
