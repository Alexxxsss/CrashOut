#include "TestSupport.h"
#include "Terrain/FoliageVisibility.h"
#include <iostream>

int main()
{
    using namespace DirectX;
    using CrashOut::FoliageWithinDistance;
    try
    {
        BoundingFrustum frustum;
        BoundingFrustum::CreateFromMatrix(frustum,
            XMMatrixPerspectiveFovLH(XM_PIDIV2,1.f,.1f,200.f));
        const BoundingBox unit({0,.5f,0},{.5f,.5f,.05f});
        BoundingBox bounds;
        auto visible=[&](FXMMATRIX transform,float range)
        {
            unit.Transform(bounds,transform);
            return FoliageWithinDistance(bounds,range) && frustum.Contains(bounds)!=DISJOINT;
        };
        CHECK(visible(XMMatrixTranslation(0,0,10),60));
        CHECK(!visible(XMMatrixTranslation(0,0,-10),60));
        CHECK(!visible(XMMatrixTranslation(30,0,10),60));
        CHECK(!visible(XMMatrixTranslation(0,0,80),60));
        CHECK(visible(XMMatrixTranslation(0,0,80),0));
        CHECK(visible(XMMatrixScaling(1,1,20)*XMMatrixTranslation(0,0,60.5f),60));
        // Large off-center plants intersecting a frustum edge must survive.
        CHECK(visible(XMMatrixScaling(8,2,1)*XMMatrixTranslation(12,0,10),60));
        // A moved and rotated camera uses camera-relative distance and frustum.
        const auto view=XMMatrixLookToLH(XMVectorSet(100,0,0,1),
            XMVectorSet(1,0,0,0),XMVectorSet(0,1,0,0));
        CHECK(visible(XMMatrixTranslation(110,0,0)*view,60));
        CHECK(!visible(XMMatrixTranslation(90,0,0)*view,60));
        // An AABB containing the camera always lies within any positive range.
        CHECK(FoliageWithinDistance(BoundingBox({0,0,0},{5,5,5}),1));
        // Spatial-group fast acceptance must test the farthest corner,
        // not just the group center or its nearest point.
        using CrashOut::FoliageCompletelyWithinDistance;
        const BoundingBox partial({0,0,60},{2,2,4});
        CHECK(FoliageWithinDistance(partial,60));
        CHECK(!FoliageCompletelyWithinDistance(partial,60));
        CHECK(FoliageCompletelyWithinDistance(BoundingBox({0,0,10},{2,2,4}),60));
        CHECK(FoliageCompletelyWithinDistance(partial,0));
        CHECK(!FoliageWithinDistance(BoundingBox({0,0,80},{2,2,4}),60));
        std::cout << "Foliage visibility tests passed\n";
        return 0;
    }
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
