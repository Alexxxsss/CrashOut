#include "TestSupport.h"
#include "Renderer/RenderVisibility.h"
#include <iostream>

int main()
{
    using namespace DirectX;
    using CrashOut::IsStaticMeshVisible;
    try
    {
        BoundingFrustum frustum;
        BoundingFrustum::CreateFromMatrix(frustum,
            XMMatrixPerspectiveFovLH(XM_PIDIV2, 1.f, .1f, 100.f));
        const BoundingBox unit({0,0,0},{.5f,.5f,.5f});
        CHECK(IsStaticMeshVisible(frustum, unit, XMMatrixTranslation(0,0,5)));
        CHECK(!IsStaticMeshVisible(frustum, unit, XMMatrixTranslation(0,0,-5)));
        CHECK(!IsStaticMeshVisible(frustum, unit, XMMatrixTranslation(0,0,110)));
        CHECK(!IsStaticMeshVisible(frustum, unit, XMMatrixTranslation(20,0,5)));
        CHECK(IsStaticMeshVisible(frustum, unit, XMMatrixTranslation(5,0,5)));
        CHECK(IsStaticMeshVisible(frustum, unit, XMMatrixTranslation(0,0,.1f)));

        // A center outside the screen does not imply the complete mesh is.
        CHECK(IsStaticMeshVisible(frustum, unit,
            XMMatrixScaling(-8.f,2.f,.5f)*XMMatrixRotationY(.2f)*XMMatrixTranslation(7,0,5)));
        CHECK(!IsStaticMeshVisible(frustum, unit,
            XMMatrixScaling(-8.f,2.f,.5f)*XMMatrixRotationY(.2f)*XMMatrixTranslation(30,0,5)));

        // Off-center model origin and nontrivial camera view.
        const BoundingBox shifted({-10,0,0},{1,1,1});
        CHECK(IsStaticMeshVisible(frustum, shifted, XMMatrixTranslation(10,0,5)));
        const auto view = XMMatrixLookToLH(XMVectorSet(10,0,0,1),
            XMVectorSet(1,0,0,0), XMVectorSet(0,1,0,0));
        CHECK(IsStaticMeshVisible(frustum, unit, XMMatrixTranslation(15,0,0)*view));
        CHECK(!IsStaticMeshVisible(frustum, unit, XMMatrixTranslation(5,0,0)*view));
        std::cout << "Render visibility tests passed\n";
        return 0;
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
