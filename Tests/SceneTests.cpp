#include "TestSupport.h"
#include "Scene/SceneSerializer.h"
#include "Renderer/Renderer.h"
#include "Renderer/Camera.h"
#include "Resources/ResourceManager.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <cmath>

int main()
{
    try
    {
        Renderer renderer; // No device needed for this asset-free test.
        ResourceManager resources(renderer);
        CrashOut::Scene edit("Test");
        Entity id = edit.RestoreEntity(42, "Box");
        auto& registry = edit.GetRegistry();
        registry.GetComponent<TransformComponent>(id)->position.y = 4;
        registry.AddComponent<BoxColliderComponent>(id);
        auto cameraId = edit.CreateEntity("Camera");
        CHECK(cameraId == 43);
        registry.AddComponent<CameraComponent>(cameraId);
        edit.SetPrimaryCamera(cameraId);
        auto childId = edit.CreateEntity("Child collider");
        auto& childCollider = registry.AddComponent<StandaloneBoxColliderComponent>(childId);
        childCollider.halfExtents = {1.0f, 2.0f, 3.0f};
        childCollider.localOffset = {2.0f, 0.0f, 0.0f};
        childCollider.isSensor = true;
        CHECK(edit.SetParent(childId, id, false));
        CHECK(edit.GetEntities().size() == 3);
        CHECK(edit.GetPrimaryCamera() == cameraId);
        Camera camera;
        CHECK(edit.BuildPrimaryCamera(camera, 1280, 720));

        auto runtime = CrashOut::SceneSerializer::Clone(edit, resources);
        auto& rr = runtime->GetRegistry();
        CHECK(runtime->GetPrimaryCamera() == cameraId);
        CHECK(!rr.GetComponent<BoxColliderComponent>(id)->isInitialized);
        runtime->GetPhysics().EnsureBodies(rr);
        auto body = rr.GetComponent<BoxColliderComponent>(id)->bodyId;
        CHECK(b3Body_IsValid(body));
        CHECK(runtime->GetParent(childId) == id);
        CHECK(rr.GetComponent<StandaloneBoxColliderComponent>(childId)->isSensor);
        CHECK(b3Body_GetShapeCount(body) == 2);
        CHECK(!registry.GetComponent<BoxColliderComponent>(id)->isInitialized);
        for (int i = 0; i < 30; ++i)
            runtime->GetPhysics().UpdateTransforms(rr, 1.0f / 60.0f);
        CHECK(rr.GetComponent<TransformComponent>(id)->position.y < 4);
        CHECK(registry.GetComponent<TransformComponent>(id)->position.y == 4);
        runtime.reset();
        CHECK(!b3Body_IsValid(body));
        CHECK(registry.HasEntity(id));

        const auto path = std::filesystem::current_path() / "CrashOutSceneTest.json";
        CrashOut::SceneSerializer::Save(edit, path);
        auto loaded = CrashOut::SceneSerializer::Load(path, resources);
        CHECK(loaded->GetName() == "Test");
        CHECK(loaded->FindEntityByName("Box") == id);
        CHECK(loaded->GetPrimaryCamera() == cameraId);
        CHECK(loaded->GetParent(childId) == id);
        auto* restored = loaded->GetRegistry().GetComponent<StandaloneBoxColliderComponent>(childId);
        CHECK(restored && restored->isSensor);
        CHECK(restored->halfExtents.y == 2.0f && restored->localOffset.x == 2.0f);
        CHECK(loaded->CreateEntity("New") == 45);
        const auto prefabPath = std::filesystem::current_path() / "CrashOutChildColliderPrefab.json";
        CrashOut::SceneSerializer::SavePrefab(edit, childId, prefabPath);
        Entity instance = CrashOut::SceneSerializer::InstantiatePrefab(*loaded, prefabPath, resources, id);
        CHECK(loaded->GetParent(instance) == id);
        CHECK(loaded->GetRegistry().GetComponent<StandaloneBoxColliderComponent>(instance)->isSensor);
        std::filesystem::remove(prefabPath);
        std::filesystem::remove(path);
        std::cout << "PASS: scene round trip and runtime isolation\n";
        return 0;
    }
    catch (const std::exception& ex)
    {
        std::cerr << "FAIL: " << ex.what() << '\n';
        return 1;
    }
}
