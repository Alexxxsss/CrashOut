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
        // Euler -> quaternion -> Euler must preserve orientation, including gimbal lock.
        const DirectX::XMFLOAT3 rotations[] = {
            {0, 0, 0}, {25, 70, -35}, {90, 40, 30}, {-90, -70, 20},
            {120, 45, 80}, {-120, 240, 15}, {15, 360, -180}
        };
        for (const auto& degrees : rotations)
        {
            TransformComponent t, restored;
            t.SetRotationDegrees(degrees);
            restored.SetRotationDegrees(t.GetRotationDegrees());
            const float dot = DirectX::XMVectorGetX(DirectX::XMVector4Dot(
                DirectX::XMLoadFloat4(&t.rotation), DirectX::XMLoadFloat4(&restored.rotation)));
            CHECK(std::abs(dot) > 0.99999f);
        }
        TransformComponent spinning;
        for (int i = 0; i < 90; ++i) spinning.RotateDegrees(0, 1, 0);
        CHECK(std::abs(spinning.GetRotationDegrees().y - 90.0f) < 0.01f);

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
        // A missing WAV is fine for serialization: audio is loaded lazily at play time.
        auto& audio = registry.AddComponent<AudioSourceComponent>(childId);
        audio.assetPath = "Assets/Audio/Test.wav";
        audio.playOnAwake = false;
        audio.loop = true;
        audio.spatial3D = true;
        audio.volume = 0.4f;
        audio.pitch = 1.5f;
        audio.pan = -0.25f;
        audio.maxDistance = 35.0f;
        audio.Play(); // Transient commands must not be serialized.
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
        auto* clonedAudio = rr.GetComponent<AudioSourceComponent>(childId);
        CHECK(clonedAudio && clonedAudio->assetPath == audio.assetPath);
        CHECK(!clonedAudio->playOnAwake && clonedAudio->loop && clonedAudio->spatial3D);
        CHECK(clonedAudio->volume == audio.volume && clonedAudio->pitch == audio.pitch);
        CHECK(clonedAudio->pan == audio.pan && clonedAudio->maxDistance == audio.maxDistance);
        CHECK(!clonedAudio->IsPlaying() && !clonedAudio->IsPaused());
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
        CHECK(loaded->GetRegistry().GetComponent<AudioSourceComponent>(childId)->assetPath == audio.assetPath);
        CHECK(loaded->CreateEntity("New") == 45);
        const auto prefabPath = std::filesystem::current_path() / "CrashOutChildColliderPrefab.json";
        CrashOut::SceneSerializer::SavePrefab(edit, childId, prefabPath);
        Entity instance = CrashOut::SceneSerializer::InstantiatePrefab(*loaded, prefabPath, resources, id);
        CHECK(loaded->GetParent(instance) == id);
        CHECK(loaded->GetRegistry().GetComponent<StandaloneBoxColliderComponent>(instance)->isSensor);
        CHECK(loaded->GetRegistry().GetComponent<AudioSourceComponent>(instance)->loop);
        // A clipboard is a snapshot, not an entity reference. It survives deletion,
        // remaps child IDs and never duplicates live physics handles or primary camera status.
        const auto snapshot = CrashOut::SceneSerializer::CopySubtree(edit, id);
        registry.GetComponent<TransformComponent>(id)->position.y = 99;
        edit.DestroyEntity(id);
        const Entity pasted = CrashOut::SceneSerializer::PasteSubtree(*loaded, snapshot, resources);
        auto& lr = loaded->GetRegistry();
        CHECK(pasted != id);
        CHECK(lr.GetComponent<TransformComponent>(pasted)->position.y == 4);
        CHECK(!lr.GetComponent<BoxColliderComponent>(pasted)->isInitialized);
        const auto pastedChildren = loaded->GetChildren(pasted);
        CHECK(pastedChildren.size() == 1 && pastedChildren.front() != childId);
        CHECK(lr.GetComponent<StandaloneBoxColliderComponent>(pastedChildren.front())->isSensor);
        CHECK(lr.GetComponent<AudioSourceComponent>(pastedChildren.front())->maxDistance == 35.0f);
        const auto count = loaded->GetEntities().size();
        bool rejected = false;
        try { CrashOut::SceneSerializer::PasteSubtree(*loaded, snapshot, resources, cameraId); }
        catch (const std::exception&) { rejected = true; }
        CHECK(rejected && loaded->GetEntities().size() == count);
        const Entity newCamera = CrashOut::SceneSerializer::PasteSubtree(*loaded,
            CrashOut::SceneSerializer::CopySubtree(edit, cameraId), resources);
        CHECK(!lr.GetComponent<CameraComponent>(newCamera)->primary);
        CHECK(loaded->GetPrimaryCamera() == cameraId);

        // Fly look rotates at the eye; local forward movement is along the view direction.
        Camera editorCamera;
        editorCamera.Init(1280,720);
        using namespace DirectX;
        const auto eyeBefore = XMMatrixInverse(nullptr,editorCamera.GetView()).r[3];
        editorCamera.FlyLook(0.15f,0.5f);
        const auto inverse = XMMatrixInverse(nullptr,editorCamera.GetView());
        CHECK(XMVectorGetX(XMVector3Length(XMVectorSubtract(eyeBefore,inverse.r[3]))) < 0.001f);
        editorCamera.MoveLocal(0,0,2);
        const auto eyeAfter = XMMatrixInverse(nullptr,editorCamera.GetView()).r[3];
        CHECK(XMVectorGetX(XMVector3Length(XMVectorSubtract(eyeAfter,
            XMVectorMultiplyAdd(inverse.r[2],XMVectorReplicate(2.f),inverse.r[3])))) < 0.001f);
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
