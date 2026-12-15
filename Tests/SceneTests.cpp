#include "TestSupport.h"
#include "Scene/SceneSerializer.h"
#include "Particles/ParticleSystem.h"
#include "Renderer/Renderer.h"
#include "Renderer/Camera.h"
#include "Renderer/MaterialAsset.h"
#include "Core/ProjectSettings.h"
#include <External/nlohmann/json.hpp>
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

        // Post FX bypasses leave all slider values intact and return neutral render inputs.
        PostProcessSettings toggles;
        auto initial = toggles.Effective();
        CHECK(initial.bloom > 0 && initial.fxaa && initial.ambientOcclusion == 0);
        CHECK(initial.volumetricLight == 0 && initial.depthOfField == 0 && initial.motionBlur == 0);
        CHECK(initial.vignette == 0 && initial.sharpening == 0);
        toggles.colorGradingEnabled = false;
        toggles.exposure = 2; toggles.contrast = 1.4f; toggles.saturation = .5f; toggles.temperature = .4f;
        toggles.bloomEnabled = false; toggles.fxaa = false;
        auto bypass = toggles.Effective();
        CHECK(!toggles.HasActiveEffects() && bypass.bloom == 0);
        CHECK(bypass.exposure == 0 && bypass.contrast == 1 && bypass.saturation == 1 && bypass.temperature == 0);
        CHECK(toggles.exposure == 2 && toggles.bloom == .15f);
        toggles.colorGradingEnabled = true; toggles.bloomEnabled = true;
        toggles.ambientOcclusionEnabled = true; toggles.volumetricLightEnabled = true;
        toggles.depthOfFieldEnabled = true; toggles.motionBlurEnabled = true;
        toggles.vignetteEnabled = true; toggles.sharpeningEnabled = true;
        auto restoredFx = toggles.Effective();
        CHECK(toggles.HasActiveEffects() && restoredFx.exposure == 2 && restoredFx.bloom == .15f);
        CHECK(restoredFx.ambientOcclusion == toggles.ambientOcclusion &&
            restoredFx.volumetricLight == toggles.volumetricLight &&
            restoredFx.depthOfField == toggles.depthOfField &&
            restoredFx.motionBlur == toggles.motionBlur &&
            restoredFx.vignette == toggles.vignette && restoredFx.sharpening == toggles.sharpening);

        CrashOut::Scene preview("Live Post FX");
        auto mainCam = preview.CreateEntity("Primary");
        auto& previewRegistry = preview.GetRegistry();
        auto& mainLens = previewRegistry.AddComponent<CameraComponent>(mainCam);
        mainLens.postFx = true;
        preview.SetPrimaryCamera(mainCam);
        Camera liveCamera;
        CHECK(preview.BuildPrimaryCamera(liveCamera, 1280, 720));
        CHECK(liveCamera.GetPostProcess() && liveCamera.GetPostProcessSource() == 0);
        auto otherCam = preview.CreateEntity("Other camera");
        previewRegistry.AddComponent<CameraComponent>(otherCam);
        previewRegistry.AddComponent<PostProcessComponent>(otherCam).exposure = -4;
        CHECK(preview.GetPostProcessSource(mainCam) == 0);
        auto globalFx = preview.CreateEntity("Scene Post FX");
        auto& globalProfile = previewRegistry.AddComponent<PostProcessComponent>(globalFx);
        globalProfile.exposure = -2;
        auto secondGlobal = preview.CreateEntity("Second Scene Post FX");
        previewRegistry.AddComponent<PostProcessComponent>(secondGlobal).exposure = 4;
        CHECK(preview.GetPostProcessSource(mainCam) == globalFx);
        CHECK(preview.BuildPrimaryCamera(liveCamera, 1280, 720));
        CHECK(liveCamera.GetPostProcessSource() == globalFx && liveCamera.GetPostProcess()->exposure == -2);
        globalProfile.exposure = 3;
        CHECK(preview.BuildPrimaryCamera(liveCamera, 1280, 720));
        CHECK(liveCamera.GetPostProcess()->Effective().exposure == 3);
        auto& localProfile = previewRegistry.AddComponent<PostProcessComponent>(mainCam);
        localProfile.exposure = 1;
        CHECK(preview.BuildPrimaryCamera(liveCamera, 1280, 720));
        CHECK(liveCamera.GetPostProcessSource() == mainCam && liveCamera.GetPostProcess()->exposure == 1);
        localProfile.enabled = false;
        CHECK(preview.BuildPrimaryCamera(liveCamera, 1280, 720) && !liveCamera.GetPostProcess());
        CHECK(previewRegistry.RemoveComponent<PostProcessComponent>(mainCam));
        globalProfile.enabled = false;
        CHECK(preview.BuildPrimaryCamera(liveCamera, 1280, 720) && !liveCamera.GetPostProcess());
        globalProfile.enabled = true;
        mainLens.postFx = false;
        CHECK(preview.BuildPrimaryCamera(liveCamera, 1280, 720) && !liveCamera.GetPostProcess());

        Renderer renderer; // No device needed for this asset-free test.
        ResourceManager resources(renderer);
        CrashOut::Scene edit("Test");
        edit.skyboxPath="Assets/Skyboxes/ExampleSky.png";
        edit.previewSkybox=false;
        edit.ambientColor={0.2f,0.4f,0.6f};
        edit.ambientIntensity=0.7f;
        auto environmentClone=CrashOut::SceneSerializer::Clone(edit,resources);
        CHECK(environmentClone->skyboxPath==edit.skyboxPath && !environmentClone->previewSkybox);
        CHECK(environmentClone->ambientIntensity==edit.ambientIntensity);
        CrashOut::Scene other("Other");
        CHECK(other.skyboxPath.empty() && other.previewSkybox);
        const auto materialPath=std::filesystem::current_path()/"CrashOutMaterialTest.material";
        MaterialAsset material;
        material.albedo="Assets/Textures/Albedo.png";
        material.normal="Assets/Textures/Normal.png";
        material.pixelShader="Assets/Shaders/Custom.hlsl";
        material.transparent=true;
        material.color.w=0.4f;
        material.roughness=0.2f;
        material.customParameters={1,2,3,4};
        material.tileSize={.25f,2.f};
        material.emission={1,.5f,.2f}; material.emissionIntensity=8;
        material.Save(materialPath);
        auto savedMaterial=MaterialAsset::Load(materialPath);
        CHECK(savedMaterial.albedo==material.albedo && savedMaterial.normal==material.normal);
        CHECK(savedMaterial.pixelShader==material.pixelShader && savedMaterial.transparent);
        CHECK(savedMaterial.color.w==material.color.w && savedMaterial.roughness==material.roughness);
        CHECK(savedMaterial.customParameters.w==4);
        CHECK(savedMaterial.tileSize.x==.25f && savedMaterial.tileSize.y==2.f);
        CHECK(savedMaterial.emissionIntensity==8 && savedMaterial.emission.y==.5f);
        // Legacy version-1 materials retain their original emissive appearance.
        nlohmann::json oldMaterial;
        { std::ifstream in(materialPath); in >> oldMaterial; }
        oldMaterial.erase("emission_intensity");
        oldMaterial.erase("tile_size");
        { std::ofstream out(materialPath); out << oldMaterial; }
        CHECK(MaterialAsset::Load(materialPath).emissionIntensity==1);
        CHECK(MaterialAsset::Load(materialPath).tileSize.x==1 && MaterialAsset::Load(materialPath).tileSize.y==1);
        savedMaterial.normal="Assets/../Invalid.png";
        bool invalidMaterial=false;
        try { savedMaterial.Validate(); } catch (const std::exception&) { invalidMaterial=true; }
        CHECK(invalidMaterial);
        std::filesystem::remove(materialPath);
        Entity id = edit.RestoreEntity(42, "Box");
        auto& registry = edit.GetRegistry();
        registry.GetComponent<TransformComponent>(id)->position.y = 4;
        registry.AddComponent<BoxColliderComponent>(id);
        registry.AddComponent<DirectionalLightComponent>(id).shadowDistance=600;
        auto& terrain=registry.AddComponent<TerrainComponent>(id);
        terrain.autoStreaming=false; terrain.chunksX=2; terrain.textureTiling=3.75f; terrain.layers[1]="Assets/Textures/Dirt.png";
        terrain.layerTileSizes[1]={3,5};
        terrain.wind.direction=120; terrain.wind.strength=.3f;
        terrain.plantAssets[2]="Assets/Models/Tree.obj"; terrain.brushAsset="Assets/Terrain/Brushes/Soft.png";
        CrashOut::TerrainBrush sculpt; sculpt.radius=4; sculpt.strength=5;
        CHECK(terrain.Paint(10,10,sculpt,.2f,1));
        terrain.species.push_back({2,terrain.plantAssets[2],{}});
        terrain.species[0].name="Oak"; terrain.species[0].randomRotation=false; terrain.species[0].height=2; terrain.species[0].windInfluence=.2f;
        terrain.plants.push_back({10,10,.5f,1.2f,2,0});
        auto cameraId = edit.CreateEntity("Camera");
        CHECK(cameraId == 43);
        auto& cameraComponent = registry.AddComponent<CameraComponent>(cameraId);
        CHECK(cameraComponent.backgroundMode == CameraBackground::Color);
        cameraComponent.backgroundMode = CameraBackground::Skybox;
        cameraComponent.backgroundColor = {0.25f, 0.5f, 0.75f};
        CHECK(!cameraComponent.postFx);
        cameraComponent.postFx = true;
        edit.SetPrimaryCamera(cameraId);
        Camera defaultProfileCamera;
        CHECK(edit.BuildPrimaryCamera(defaultProfileCamera, 1280, 720));
        CHECK(defaultProfileCamera.GetPostProcess() && defaultProfileCamera.GetPostProcess()->fxaa);
        auto& fx = registry.AddComponent<PostProcessComponent>(cameraId);
        fx.autoExposure = true; fx.bloom = .45f; fx.ambientOcclusion = .5f;
        fx.volumetricLight = .25f; fx.focusDistance = 25; fx.motionBlur = .3f;
        fx.vignette = .2f; fx.sharpening = .1f;
        fx.ambientOcclusionEnabled = true; fx.motionBlurEnabled = true;
        fx.volumetricLightEnabled = false; // Preserve a nonzero strength while bypassed.
        fx.vignetteEnabled = true; fx.sharpeningEnabled = true;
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
        auto& canvas = registry.AddComponent<UICanvasComponent>(childId);
        canvas.assetPath="Assets/UI/TestMissing.ui";
        canvas.sortOrder=5;
        canvas.enabled=false;
        auto& particles = registry.AddComponent<ParticleSystemComponent>(childId);
        particles.maxParticles = 128;
        particles.burstCount = 5; // Legacy continuous start-burst setting.
        particles.emissionRate = 0;
        particles.emissionMode = CrashOut::ParticleEmissionMode::Pulsed;
        particles.burstSize = 5;
        particles.pulseInterval = .375f;
        particles.pulseLoop = false;
        particles.pulseCount = 3;
        particles.startColor = {.2f, .4f, .8f, .7f};
        particles.endColor = {.3f, .1f, .5f, 0};
        particles.velocitySpread = 0;
        particles.additive = true;
        particles.loop = false;
        particles.texturePath = "Assets/Textures/Particle.png"; // Loaded lazily only when drawn.
        const CrashOut::ParticleSettings particleSettings = particles;
        CHECK(edit.SetParent(childId, id, false));
        const auto beforePreview = CrashOut::SceneSerializer::Snapshot(edit);
        CrashOut::UpdateParticlePreviews(registry, 0, true);
        CHECK(particles.GetAliveCount() == 0 && !particles.IsPreviewEnabled());
        particles.SetPreviewEnabled(true);
        CrashOut::UpdateParticlePreviews(registry, 0, true);
        CHECK(particles.GetAliveCount() == 5 && particles.IsPlaying());
        CHECK(particles.runtime.particles.front().position.y == 4);
        CHECK(CrashOut::SceneSerializer::Snapshot(edit) == beforePreview);
        CrashOut::UpdateParticlePreviews(registry, 0, false);
        CHECK(particles.GetAliveCount() == 0 && !particles.IsPlaying() && particles.IsPreviewEnabled());
        CrashOut::UpdateParticlePreviews(registry, 0, true);
        CHECK(particles.GetAliveCount() == 5);
        CHECK(edit.GetEntities().size() == 3);
        CHECK(edit.GetPrimaryCamera() == cameraId);
        Camera camera;
        CHECK(edit.BuildPrimaryCamera(camera, 1280, 720));
        CHECK(camera.GetBackgroundMode() == CameraBackground::Skybox);
        CHECK(camera.GetBackgroundColor().y == 0.5f);
        CHECK(camera.GetPostProcess() && camera.GetPostProcess()->autoExposure);
        CHECK(camera.GetPostProcess()->bloom == .45f);
        fx.enabled = false;
        CHECK(edit.BuildPrimaryCamera(camera, 1280, 720) && !camera.GetPostProcess());
        fx.enabled = true;
        cameraComponent.postFx = false;
        CHECK(edit.BuildPrimaryCamera(camera, 1280, 720) && !camera.GetPostProcess());
        cameraComponent.postFx = true;

        auto runtime = CrashOut::SceneSerializer::Clone(edit, resources);
        auto& rr = runtime->GetRegistry();
        CHECK(runtime->GetPrimaryCamera() == cameraId);
        auto* clonedTerrain=rr.GetComponent<TerrainComponent>(id);
        CHECK(clonedTerrain && !clonedTerrain->autoStreaming && clonedTerrain->chunksX==2);
        CHECK(clonedTerrain->textureTiling==terrain.textureTiling);
        CHECK(clonedTerrain->wind==terrain.wind);
        CHECK(rr.GetComponent<DirectionalLightComponent>(id)->shadowDistance==600);
        CHECK(clonedTerrain->species==terrain.species && clonedTerrain->layerTileSizes==terrain.layerTileSizes);
        CHECK(clonedTerrain->layers[1]==terrain.layers[1] && clonedTerrain->brushAsset==terrain.brushAsset);
        CHECK(clonedTerrain->Get(10,10).height==terrain.Get(10,10).height && clonedTerrain->plants.size()==1);
        CHECK(!clonedTerrain->runtime.cache);
        clonedTerrain->Paint(10,10,sculpt,.2f,2);
        CHECK(clonedTerrain->Get(10,10).height!=terrain.Get(10,10).height);
        CHECK(rr.GetComponent<CameraComponent>(cameraId)->backgroundMode == CameraBackground::Skybox);
        CHECK(rr.GetComponent<CameraComponent>(cameraId)->backgroundColor.z == 0.75f);
        CHECK(rr.GetComponent<CameraComponent>(cameraId)->postFx);
        CHECK(rr.GetComponent<PostProcessComponent>(cameraId)->motionBlur == .3f);
        CHECK(rr.GetComponent<PostProcessComponent>(cameraId)->motionBlurEnabled);
        CHECK(!rr.GetComponent<PostProcessComponent>(cameraId)->volumetricLightEnabled);
        CHECK(rr.GetComponent<PostProcessComponent>(cameraId)->Effective().volumetricLight == 0);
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
        auto* clonedCanvas=rr.GetComponent<UICanvasComponent>(childId);
        CHECK(clonedCanvas && clonedCanvas->assetPath==canvas.assetPath);
        CHECK(!clonedCanvas->enabled && clonedCanvas->sortOrder==5);
        auto* clonedParticles = rr.GetComponent<ParticleSystemComponent>(childId);
        CHECK(clonedParticles && static_cast<const CrashOut::ParticleSettings&>(*clonedParticles) == particleSettings);
        CHECK(clonedParticles->GetAliveCount() == 0 && !clonedParticles->IsPlaying() &&
            !clonedParticles->IsPreviewEnabled());
        CrashOut::UpdateParticles(rr, 0);
        CHECK(clonedParticles->GetAliveCount() == 5 && clonedParticles->IsPlaying());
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
        auto* restoredTerrain=loaded->GetRegistry().GetComponent<TerrainComponent>(id);
        CHECK(restoredTerrain && restoredTerrain->Get(10,10).height==terrain.Get(10,10).height);
        CHECK(restoredTerrain->textureTiling==terrain.textureTiling);
        CHECK(restoredTerrain->wind==terrain.wind);
        CHECK(loaded->GetRegistry().GetComponent<DirectionalLightComponent>(id)->shadowDistance==600);
        CHECK(restoredTerrain->species==terrain.species && restoredTerrain->layerTileSizes==terrain.layerTileSizes);
        CHECK(restoredTerrain->plants.size()==1 && restoredTerrain->plants[0].kind==2);
        CHECK(loaded->skyboxPath==edit.skyboxPath && loaded->previewSkybox==edit.previewSkybox);
        CHECK(loaded->ambientColor.z==edit.ambientColor.z && loaded->ambientIntensity==edit.ambientIntensity);
        CHECK(loaded->FindEntityByName("Box") == id);
        CHECK(loaded->GetPrimaryCamera() == cameraId);
        CHECK(loaded->GetRegistry().GetComponent<CameraComponent>(cameraId)->backgroundMode == CameraBackground::Skybox);
        CHECK(loaded->GetRegistry().GetComponent<CameraComponent>(cameraId)->backgroundColor.x == 0.25f);
        CHECK(loaded->GetRegistry().GetComponent<PostProcessComponent>(cameraId)->focusDistance == 25);
        CHECK(loaded->GetRegistry().GetComponent<PostProcessComponent>(cameraId)->volumetricLight == .25f);
        CHECK(!loaded->GetRegistry().GetComponent<PostProcessComponent>(cameraId)->volumetricLightEnabled);
        CHECK(loaded->GetRegistry().GetComponent<PostProcessComponent>(cameraId)->ambientOcclusionEnabled);
        CHECK(loaded->GetParent(childId) == id);
        auto* restored = loaded->GetRegistry().GetComponent<StandaloneBoxColliderComponent>(childId);
        CHECK(restored && restored->isSensor);
        CHECK(restored->halfExtents.y == 2.0f && restored->localOffset.x == 2.0f);
        CHECK(loaded->GetRegistry().GetComponent<AudioSourceComponent>(childId)->assetPath == audio.assetPath);
        auto* loadedCanvas=loaded->GetRegistry().GetComponent<UICanvasComponent>(childId);
        CHECK(loadedCanvas && loadedCanvas->assetPath==canvas.assetPath);
        auto* loadedParticles = loaded->GetRegistry().GetComponent<ParticleSystemComponent>(childId);
        CHECK(loadedParticles && static_cast<const CrashOut::ParticleSettings&>(*loadedParticles) == particleSettings);
        CHECK(loadedParticles->GetAliveCount() == 0 && !loadedParticles->IsPreviewEnabled());
        CHECK(loaded->CreateEntity("New") == 45);
        const auto prefabPath = std::filesystem::current_path() / "CrashOutChildColliderPrefab.json";
        CrashOut::SceneSerializer::SavePrefab(edit, childId, prefabPath);
        Entity instance = CrashOut::SceneSerializer::InstantiatePrefab(*loaded, prefabPath, resources, id);
        CHECK(loaded->GetParent(instance) == id);
        CHECK(loaded->GetRegistry().GetComponent<StandaloneBoxColliderComponent>(instance)->isSensor);
        CHECK(loaded->GetRegistry().GetComponent<AudioSourceComponent>(instance)->loop);
        CHECK(loaded->GetRegistry().GetComponent<UICanvasComponent>(instance)->sortOrder==5);
        auto* prefabParticles = loaded->GetRegistry().GetComponent<ParticleSystemComponent>(instance);
        CHECK(prefabParticles && static_cast<const CrashOut::ParticleSettings&>(*prefabParticles) == particleSettings);
        CHECK(prefabParticles->GetAliveCount() == 0 && !prefabParticles->IsPreviewEnabled());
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
        auto* pastedTerrain=lr.GetComponent<TerrainComponent>(pasted);
        CHECK(pastedTerrain && pastedTerrain->textureTiling==3.75f);
        CHECK(pastedTerrain->plants.size()==1 && !pastedTerrain->runtime.cache);
        CHECK(pastedTerrain->species[0].name=="Oak" && pastedTerrain->TileSize(1)[1]==5);
        CHECK(pastedTerrain->wind.direction==120 && pastedTerrain->species[0].windInfluence==.2f);
        CHECK(lr.GetComponent<DirectionalLightComponent>(pasted)->shadowDistance==600);
        const auto pastedChildren = loaded->GetChildren(pasted);
        CHECK(pastedChildren.size() == 1 && pastedChildren.front() != childId);
        CHECK(lr.GetComponent<StandaloneBoxColliderComponent>(pastedChildren.front())->isSensor);
        CHECK(lr.GetComponent<AudioSourceComponent>(pastedChildren.front())->maxDistance == 35.0f);
        CHECK(lr.GetComponent<UICanvasComponent>(pastedChildren.front())->assetPath=="Assets/UI/TestMissing.ui");
        auto* pastedParticles = lr.GetComponent<ParticleSystemComponent>(pastedChildren.front());
        CHECK(pastedParticles && static_cast<const CrashOut::ParticleSettings&>(*pastedParticles) == particleSettings);
        CHECK(pastedParticles->GetAliveCount() == 0 && !pastedParticles->IsPreviewEnabled());
        const auto count = loaded->GetEntities().size();
        bool rejected = false;
        try { CrashOut::SceneSerializer::PasteSubtree(*loaded, snapshot, resources, cameraId); }
        catch (const std::exception&) { rejected = true; }
        CHECK(rejected && loaded->GetEntities().size() == count);
        const Entity newCamera = CrashOut::SceneSerializer::PasteSubtree(*loaded,
            CrashOut::SceneSerializer::CopySubtree(edit, cameraId), resources);
        CHECK(!lr.GetComponent<CameraComponent>(newCamera)->primary);
        CHECK(lr.GetComponent<CameraComponent>(newCamera)->backgroundMode == CameraBackground::Skybox);
        CHECK(lr.GetComponent<CameraComponent>(newCamera)->postFx);
        CHECK(lr.GetComponent<PostProcessComponent>(newCamera)->volumetricLight == .25f);
        CHECK(!lr.GetComponent<PostProcessComponent>(newCamera)->volumetricLightEnabled);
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
        // Old scene files omit the new background keys and must still load.
        nlohmann::json legacy;
        { std::ifstream input(path); input >> legacy; }
        auto oldFxSceneJson = legacy;
        for (auto& entity : oldFxSceneJson.at("entities"))
        {
            auto& components = entity.at("components");
            if (!components.contains("PostProcess")) continue;
            auto& profile = components["PostProcess"];
            for (const char* key : {"color_grading_enabled", "bloom_enabled",
                    "ambient_occlusion_enabled", "volumetric_light_enabled", "depth_of_field_enabled",
                    "motion_blur_enabled", "vignette_enabled", "sharpening_enabled"})
                profile.erase(key);
            profile["depth_of_field"] = 0.0f;
        }
        const auto oldFxPath = std::filesystem::current_path() / "CrashOutLegacyPostFxTest.json";
        { std::ofstream output(oldFxPath); output << oldFxSceneJson; }
        auto oldFxScene = CrashOut::SceneSerializer::Load(oldFxPath, resources);
        auto* oldFx = oldFxScene->GetRegistry().GetComponent<PostProcessComponent>(cameraId);
        CHECK(oldFx && oldFx->volumetricLightEnabled && oldFx->bloomEnabled);
        CHECK(!oldFx->depthOfFieldEnabled && oldFx->Effective().volumetricLight == .25f);
        std::filesystem::remove(oldFxPath);

        for (auto& entity : legacy.at("entities"))
        {
            auto& components = entity.at("components");
            if (components.contains("ParticleSystem"))
            {
                auto& emitter = components["ParticleSystem"];
                for (const char* key : {"emission_mode", "burst_size", "burst_delay",
                        "pulse_interval", "pulse_loop", "pulse_count"})
                    emitter.erase(key);
            }
            if (components.contains("Camera"))
            {
                components["Camera"].erase("background_mode");
                components["Camera"].erase("background_color");
                components["Camera"].erase("post_fx");
                components.erase("PostProcess");
            }
        }
        const auto legacyPath = std::filesystem::current_path() / "CrashOutLegacyCameraTest.json";
        { std::ofstream output(legacyPath); output << legacy; }
        auto legacyScene = CrashOut::SceneSerializer::Load(legacyPath, resources);
        CHECK(legacyScene->GetRegistry().GetComponent<CameraComponent>(cameraId)->backgroundMode == CameraBackground::Color);
        CHECK(!legacyScene->GetRegistry().GetComponent<CameraComponent>(cameraId)->postFx);
        CHECK(!legacyScene->GetRegistry().HasComponent<PostProcessComponent>(cameraId));
        auto* legacyParticles = legacyScene->GetRegistry().GetComponent<ParticleSystemComponent>(childId);
        CHECK(legacyParticles && legacyParticles->emissionMode == CrashOut::ParticleEmissionMode::Continuous);
        CHECK(legacyParticles->burstCount == 5 && legacyParticles->emissionRate == 0 && !legacyParticles->loop);
        CHECK(!legacyParticles->IsPreviewEnabled());
        CrashOut::UpdateParticles(legacyScene->GetRegistry(), 0);
        CHECK(legacyParticles->GetAliveCount() == 5);
        std::filesystem::remove(legacyPath);

        // Settings persist independently of scenes, and absent settings use defaults.
        const auto projectPath = std::filesystem::current_path() / "CrashOutProjectSettingsTest.json";
        std::filesystem::remove(projectPath);
        auto settings = CrashOut::ProjectSettings::Load(projectPath);
        CHECK(settings.width == 1280 && settings.vsync && settings.skyboxPath.empty());
        settings.skyboxPath = "Assets/Skyboxes/ExampleSky.png";
        settings.windowMode = CrashOut::WindowMode::Fullscreen;
        settings.width = 1920;
        settings.height = 1080;
        settings.previewSkybox = false;
        settings.vsync = false;
        settings.resizable = false;
        settings.Save(projectPath);
        auto savedSettings = CrashOut::ProjectSettings::Load(projectPath);
        CHECK(savedSettings.skyboxPath == settings.skyboxPath);
        CHECK(savedSettings.windowMode == settings.windowMode);
        CHECK(savedSettings.width == 1920 && savedSettings.height == 1080);
        CHECK(!savedSettings.vsync && !savedSettings.resizable && !savedSettings.previewSkybox);
        bool invalidSettings = false;
        savedSettings.skyboxPath = "Assets/../Outside.png";
        try { savedSettings.Validate(); } catch (const std::exception&) { invalidSettings = true; }
        CHECK(invalidSettings);
        std::filesystem::remove(projectPath);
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
