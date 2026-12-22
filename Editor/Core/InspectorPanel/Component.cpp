#include "Component.h"
#include "EditorTheme.h"
#include "TerrainEditor.h"
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include <string>
#include <iostream>
#include <random>
#include "CrashOut/Scene/SceneSerializer.h"
#include "CrashOut/Scene/Scene.h"
#include <tuple>
#include "Inspector.h"
#include "EditorScenePath.h"
#include "PropertyDrawer.h"
#include "AssetDragDrop.h"
#include "UI/UICanvas.h"
#include "Terrain/TerrainSystem.h"
#include "Renderer/Model.h"
#include <unordered_map>
#include <commdlg.h>
#include <filesystem>
#include <optional>
#include <stdexcept>


enum class AssetKind { Model, Texture, Audio, Material, AnimationGraph, UI };

static std::optional<std::string> OpenFileDialog(AssetKind kind, const std::string& currentPath)
{
	namespace fs = std::filesystem;

	wchar_t filename[32768] = {};

	auto initialDir = (EditorProjectRoot() / fs::u8path(currentPath)).parent_path();

	if (currentPath.empty() || !fs::is_directory(initialDir))
	{
		initialDir = EditorProjectRoot() / L"Assets";
	}

	std::wstring directory = initialDir.wstring();

	OPENFILENAMEW dialog{};

	dialog.lStructSize = sizeof(dialog);
	dialog.hwndOwner = static_cast<HWND>(
		ImGui::GetWindowViewport()->PlatformHandleRaw
		);

	dialog.lpstrFile = filename;
	dialog.nMaxFile = 32768;
	dialog.lpstrInitialDir = directory.c_str();

	dialog.lpstrFilter = kind == AssetKind::Model
		? L"3D Models\0*.obj;*.fbx\0"
        : kind == AssetKind::UI ? L"UI Assets\0*.ui\0"
        : kind == AssetKind::AnimationGraph ? L"Animation Graphs\0*.animgraph\0"
		: kind == AssetKind::Material ? L"Materials\0*.material\0"
        : kind == AssetKind::Audio ? L"WAV Audio\0*.wav\0"
		: L"Textures\0*.png;*.jpg;*.jpeg;*.bmp;*.dds;*.tif;*.tiff;*.gif\0";

	dialog.nFilterIndex = 1;

	dialog.lpstrTitle = kind == AssetKind::Model
		? L"Select Model"
		: kind == AssetKind::Material ? L"Select Material" : kind == AssetKind::Audio ? L"Select Audio Clip" : L"Select Texture";

	dialog.Flags =
		OFN_FILEMUSTEXIST |
		OFN_PATHMUSTEXIST |
		OFN_NOCHANGEDIR |
		OFN_EXPLORER;

	if (!GetOpenFileNameW(&dialog))
	{
		return std::nullopt;
	}

	auto relativePath = fs::relative(
		fs::path(filename),
		EditorProjectRoot() / L"Assets"
	);

	if (relativePath.empty() ||
		relativePath.has_root_path() ||
		*relativePath.begin() == L"..")
	{
		throw std::runtime_error(
			"Select a file inside the Assets folder"
		);
	}

	auto path = (fs::path("Assets") / relativePath)
		.generic_u8string();

	return std::string(path.begin(), path.end());
}



template<typename T>
void DrawAutoComponent(Entity entity, CrashOut::Scene& scene, Inspector& inspector)
{
	auto* component = scene.GetRegistry().GetComponent<T>(entity);

	if (!component) return;

	bool wasPrimary = false;

	if constexpr (std::is_same_v<T, CameraComponent>)
	{
		wasPrimary = component->primary;
	}

    PropertyDrawer::DrawResult result;
    if constexpr (!std::is_same_v<T,MaterialComponent>) result=PropertyDrawer::Draw(*component);
	try
	{
        if constexpr (std::is_same_v<T, MeshComponent>)
        {
            ImGui::TextUnformatted("Model");
            std::optional<std::string> path;
            auto label=(component->assetPath.empty() ? std::string("Select / drop model...") : component->assetPath)+"###ModelPath";
            if (ImGui::Button(label.c_str(),ImVec2(-1,0))) path=OpenFileDialog(AssetKind::Model,component->assetPath);
            if (auto dropped=AcceptAsset({L".obj",L".fbx"})) path=dropped;
            if (path && *path!=component->assetPath)
            {
                scene.SetMesh(entity,inspector.GetResources(),*path,component->castShadows);
                result.changed=result.finished=true;
            }
            if (component->model && component->model->HasSkeleton())
            {
                ImGui::Text("FBX nodes: %zu | Embedded clips: %zu",component->model->GetSkeleton().nodes.size(),component->model->GetAnimations().size());
                for(size_t i=0;i<component->model->GetAnimations().size();++i)
                {
                    const auto& clip=component->model->GetAnimations()[i];
                    ImGui::BulletText("%zu: %s (%.2fs)",i,clip.name.c_str(),clip.duration);
                }
            }
            if (component->model && ImGui::SmallButton("Clear Model"))
            {
                component->assetPath.clear(); component->model.reset();
                if(auto* material=scene.GetRegistry().GetComponent<MaterialComponent>(entity)) material->parts.clear();
                result.changed=result.finished=true;
            }
        }
        if constexpr (std::is_same_v<T, MaterialComponent>)
        {
            ImGui::TextUnformatted("Whole-model Material (fallback)");
            auto label=component->assetPath.empty() ?
                (component->texturePath.empty() ? std::string("Select / drop material...") : "Legacy: "+component->texturePath) : component->assetPath;
            std::optional<std::string> path;
            if (ImGui::Button((label+"###MaterialPath").c_str(),ImVec2(-1,0)))
                path=OpenFileDialog(AssetKind::Material,component->assetPath);
            if (auto dropped=AcceptAsset({L".material"})) path=dropped;
            if (component->material && ImGui::SmallButton("Clear Material")) path=std::string{};
            if (path)
            {
                scene.SetMaterialAsset(entity,inspector.GetResources(),*path);
                result.changed=result.finished=true;
            }
            const auto* mesh=scene.GetRegistry().GetComponent<MeshComponent>(entity);
            if(mesh && mesh->model)
            {
                const auto& parts=mesh->model->GetParts();
                ImGui::SeparatorText("Mesh Part Materials");
                ImGui::TextWrapped("Each part uses its FBX material unless overridden here or by the whole-model material. Drop a material onto a part in the Scene view to override it.");
                for(size_t i=0;i<parts.size();++i)
                {
                    auto found=component->parts.find(i);
                    const std::string current=found==component->parts.end()?"":found->second.assetPath;
                    const std::string title=std::to_string(i+1)+": "+parts[i].name;
                    const auto label=current.empty() ? (component->material ? "Use whole-model material" : "Imported: "+mesh->model->GetMaterialName(i)) : current;
                    std::optional<std::string> partPath;
                    ImGui::PushID(static_cast<int>(i));
                    ImGui::TextWrapped("%s",title.c_str());
                    const bool browse=ImGui::Button((label+"###PartMaterial").c_str(),ImVec2(-1,0));
                    if(auto dropped=AcceptAsset({L".material"})) partPath=dropped;
                    if(!current.empty() && ImGui::SmallButton("Reset part")) partPath=std::string{};
                    ImGui::PopID();
                    if(browse) partPath=OpenFileDialog(AssetKind::Material,current);
                    if(partPath)
                    {
                        scene.SetPartMaterialAsset(entity,inspector.GetResources(),i,*partPath);
                        result.changed=result.finished=true;
                    }
                }
            }
            ImGui::TextDisabled("Select the material in Assets to edit shared parameters.");
        }
	}
	catch (const std::exception& e)
	{
		ImGui::TextWrapped("Asset error: %s",e.what());
        std::cerr << e.what() << std::endl;
	}


	if constexpr (std::is_same_v<T, CameraComponent>)
	{
		if (ImGui::Checkbox("Post FX", &component->postFx))
        {
            if (component->postFx && !scene.GetPostProcessSource(entity))
                scene.GetRegistry().AddComponent<PostProcessComponent>(entity);
            result.finished = true;
        }
        if (component->postFx)
        {
            const Entity source = scene.GetPostProcessSource(entity);
            if (source == entity)
                ImGui::TextDisabled("Using this camera's Post Processing component.");
            else if (source)
            {
                const auto* name = scene.GetRegistry().GetComponent<NameComponent>(source);
                ImGui::TextWrapped("Using scene Post Processing: %s (#%u)",
                    name ? name->name.c_str() : "Entity", static_cast<unsigned>(source));
            }
            else
            {
                ImGui::TextDisabled("Using default settings.");
                if (ImGui::SmallButton("Add Post Processing"))
                {
                    scene.GetRegistry().AddComponent<PostProcessComponent>(entity);
                    result.finished = true;
                }
            }
        }
        int mode = component->backgroundMode == CameraBackground::Skybox ? 1 : 0;
        if (ImGui::Combo("Background", &mode, "Color\0Skybox\0"))
        {
            component->backgroundMode = mode == 1 ? CameraBackground::Skybox : CameraBackground::Color;
            result.finished = true;
        }
        if (ImGui::ColorEdit3(mode == 1 ? "Fallback Color" : "Background Color", &component->backgroundColor.x))
            result.changed = true;
        result.finished |= ImGui::IsItemDeactivatedAfterEdit();
        if (mode == 1) ImGui::TextWrapped("Uses the skybox selected in Scene Settings.");
        if (wasPrimary != component->primary)
		{
			scene.SetPrimaryCamera(
				component->primary ? entity : 0
			);
		}
	}

	if constexpr (std::is_same_v<T, BoxColliderComponent>)
	{
		if (result.changed && component->isInitialized)
		{
			scene.GetPhysics().DestroyBoxCollider(
				*component
			);
		}
	}

	if (result.finished)
	{
		inspector.SaveInspector(scene,entity);
	}
}


static void DrawTransform(Entity entity, CrashOut::Scene& scene, Inspector& inspector)
{
    auto* t = scene.GetRegistry().GetComponent<TransformComponent>(entity);
    if (!t) return;
    auto position = PropertyDrawer::DrawField("Position", t->position);

    // Keep the entered Euler representation until another system changes the
    // quaternion. This avoids jumping to a different equivalent angle at 90 degrees.
    auto angles = t->GetRotationDegrees();
    auto* storage = ImGui::GetStateStorage();
    const ImGuiID valid = ImGui::GetID("RotationCacheValid");
    const ImGuiID x = ImGui::GetID("RotationXCache");
    const ImGuiID y = ImGui::GetID("RotationYCache");
    const ImGuiID z = ImGui::GetID("RotationZCache");
    const ImGuiID qx = ImGui::GetID("RotationQXCache");
    const ImGuiID qy = ImGui::GetID("RotationQYCache");
    const ImGuiID qz = ImGui::GetID("RotationQZCache");
    const ImGuiID qw = ImGui::GetID("RotationQWCache");
    if (storage->GetBool(valid) &&
        storage->GetFloat(qx) == t->rotation.x && storage->GetFloat(qy) == t->rotation.y &&
        storage->GetFloat(qz) == t->rotation.z && storage->GetFloat(qw) == t->rotation.w)
        angles = { storage->GetFloat(x), storage->GetFloat(y), storage->GetFloat(z) };
    const float fieldWidth = EditorTheme::BeginPropertyRow("Rotation");
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
    {
        ImGui::SetTooltip("Local X (pitch), Y (yaw), Z (roll) in degrees");
    }
    const float gap = 4.0f;
    const float cellWidth = (fieldWidth - gap * 2.0f) / 3.0f;
    ImGui::PushID("RotationDeg");
    const bool cX = EditorTheme::DrawAxisDragFloat("##X", "X", EditorTheme::Colors::AXIS_X, angles.x, 0.5f, 0.0f, 0.0f, cellWidth);
    const bool fX = ImGui::IsItemDeactivatedAfterEdit() || (cX && !ImGui::IsItemActive());
    ImGui::SameLine(0.0f, gap);
    const bool cY = EditorTheme::DrawAxisDragFloat("##Y", "Y", EditorTheme::Colors::AXIS_Y, angles.y, 0.5f, 0.0f, 0.0f, cellWidth);
    const bool fY = ImGui::IsItemDeactivatedAfterEdit() || (cY && !ImGui::IsItemActive());
    ImGui::SameLine(0.0f, gap);
    const bool cZ = EditorTheme::DrawAxisDragFloat("##Z", "Z", EditorTheme::Colors::AXIS_Z, angles.z, 0.5f, 0.0f, 0.0f, cellWidth);
    const bool fZ = ImGui::IsItemDeactivatedAfterEdit() || (cZ && !ImGui::IsItemActive());
    ImGui::PopID();
    const bool changed = cX || cY || cZ;
    const bool finished = fX || fY || fZ;
    if (changed)
    {
        t->SetRotationDegrees(angles);
    }
    storage->SetBool(valid, true);
    storage->SetFloat(x, angles.x);
    storage->SetFloat(y, angles.y);
    storage->SetFloat(z, angles.z);
    storage->SetFloat(qx, t->rotation.x);
    storage->SetFloat(qy, t->rotation.y);
    storage->SetFloat(qz, t->rotation.z);
    storage->SetFloat(qw, t->rotation.w);
    auto scale = PropertyDrawer::DrawField("Scale", t->scale);
    if (position.finished || finished || scale.finished) inspector.SaveInspector(scene,entity);
}

static void DrawAudioSource(Entity entity, CrashOut::Scene& scene, Inspector& inspector)
{
    auto* a = scene.GetRegistry().GetComponent<AudioSourceComponent>(entity);
    if (!a) return;
    bool finished = false;
    ImGui::TextUnformatted("Audio Clip (WAV)");
    std::string label = a->assetPath.empty() ? "Select audio..." : a->assetPath;
    if (ImGui::Button((label + "###AudioClip").c_str(), ImVec2(-1, 0)))
    {
        try
        {
            if (auto path = OpenFileDialog(AssetKind::Audio, a->assetPath))
            {
                a->assetPath = *path;
                finished = true;
            }
        }
        catch (const std::exception& e) { std::cerr << e.what() << '\n'; }
    }
    if (auto dropped=AcceptAsset({L".wav"})) { a->assetPath=*dropped; finished=true; }
    if (!a->assetPath.empty() && ImGui::SmallButton("Clear Clip"))
    {
        a->assetPath.clear();
        finished = true;
    }
    finished |= ImGui::Checkbox("Play On Awake", &a->playOnAwake);
    finished |= ImGui::Checkbox("Loop", &a->loop);
    int mode = a->spatial3D ? 1 : 0;
    if (ImGui::Combo("Spatial Mode", &mode, "2D\0" "3D\0"))
    {
        a->spatial3D = mode == 1;
        finished = true;
    }
    auto slider = [&](const char* name, float& value, float min, float max, const char* format)
    {
        bool changed = ImGui::SliderFloat(name, &value, min, max, format, ImGuiSliderFlags_AlwaysClamp);
        finished |= ImGui::IsItemDeactivatedAfterEdit() || (changed && !ImGui::IsItemActive());
    };
    slider("Volume", a->volume, 0.0f, 1.0f, "%.2f");
    slider("Pitch", a->pitch, 0.5f, 2.0f, "%.2fx");
    if (a->spatial3D)
    {
        bool changed = ImGui::DragFloat("Max Distance", &a->maxDistance, 0.5f, 0.01f, 100000.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        finished |= ImGui::IsItemDeactivatedAfterEdit() || (changed && !ImGui::IsItemActive());
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Linear falloff to silence at this distance from the primary camera");
    }
    else
        slider("Stereo Pan", a->pan, -1.0f, 1.0f, "%.2f");
    if (finished) inspector.SaveInspector(scene,entity);
}

static void DrawParticleSystem(Entity entity, CrashOut::Scene& scene, Inspector& inspector)
{
    auto* p = scene.GetRegistry().GetComponent<ParticleSystemComponent>(entity);
    if (!p) return;
    using Mode = CrashOut::ParticleEmissionMode;
    int mode = static_cast<int>(p->emissionMode);
    bool restart = ImGui::Combo("Emission Mode", &mode, "Continuous\0Burst\0Pulsed\0");
    if (restart) p->emissionMode = static_cast<Mode>(mode);
    bool finished = restart;

    // Editor-only preview is opt-in. This checkbox is not a scene property,
    // so toggling it does not create an undo command or make the scene dirty.
    bool preview = p->IsPreviewEnabled();
    if (ImGui::Checkbox("Live Preview", &preview)) p->SetPreviewEnabled(preview);
    ImGui::BeginDisabled(!preview || !p->enabled);
    if (ImGui::Button("Restart Preview")) p->Play();
    ImGui::EndDisabled();
    if (preview)
    {
        ImGui::SameLine();
        ImGui::TextDisabled("%zu live", p->GetAliveCount());
    }
    finished |= ImGui::Checkbox("Play On Awake", &p->playOnAwake);

    auto drag = [&](const char* label, float& v, float speed, float lo, float hi) {
        const bool changed = ImGui::DragFloat(label, &v, speed, lo, hi, "%.2f",
            ImGuiSliderFlags_AlwaysClamp);
        const bool editFinished = ImGui::IsItemDeactivatedAfterEdit() || (changed && !ImGui::IsItemActive());
        finished |= editFinished;
        return editFinished;
    };
    auto dragInt = [&](const char* label, int& v, int lo, int hi) {
        const bool changed = ImGui::DragInt(label, &v, 1, lo, hi, "%d",
            ImGuiSliderFlags_AlwaysClamp);
        const bool editFinished = ImGui::IsItemDeactivatedAfterEdit() || (changed && !ImGui::IsItemActive());
        finished |= editFinished;
        return editFinished;
    };
    auto vec = [&](const char* label, CrashOut::ParticleVec3& v) {
        float values[] = {v.x, v.y, v.z};
        const bool changed = ImGui::DragFloat3(label, values, .1f, -10000, 10000,
            "%.2f", ImGuiSliderFlags_AlwaysClamp);
        if (changed) v = {values[0], values[1], values[2]};
        const bool editFinished = ImGui::IsItemDeactivatedAfterEdit() || (changed && !ImGui::IsItemActive());
        finished |= editFinished;
        return editFinished;
    };
    auto color = [&](const char* label, CrashOut::ParticleColor& c) {
        float rgba[] = {c.r, c.g, c.b, c.a};
        const bool changed = ImGui::ColorEdit4(label, rgba);
        if (changed) c = {rgba[0], rgba[1], rgba[2], rgba[3]};
        const bool editFinished = ImGui::IsItemDeactivatedAfterEdit() || (changed && !ImGui::IsItemActive());
        finished |= editFinished;
        return editFinished;
    };

    ImGui::SeparatorText("Emission");
    dragInt("Max Particles", p->maxParticles, 1, CrashOut::ParticleSettings::MaxCapacity);

    // Keep each mode's parameters even when hidden, so switching modes
    // doesn't destroy the previous authored settings.
    switch (p->emissionMode)
    {
    case Mode::Continuous:
    {
        const bool changed = ImGui::Checkbox("Loop", &p->loop);
        restart |= changed;
        finished |= changed;
        if (!p->loop) restart |= drag("Duration (s)", p->duration, .05f, .01f, 3600);
        drag("Rate (per second)", p->emissionRate, 1.0f, 0, 100000);
        restart |= dragInt("Start Burst", p->burstCount, 0, CrashOut::ParticleSettings::MaxCapacity);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Optional extra particles emitted when Continuous mode starts.");
        ImGui::SeparatorText("Spawn Shape");
        int shape = static_cast<int>(p->spawnShape);
        if (ImGui::Combo("Shape", &shape, "Point\0Square / Box\0Sphere\0"))
        {
            p->spawnShape = static_cast<CrashOut::ParticleSpawnShape>(shape);
            restart = true;
            finished = true;
        }
        if (p->spawnShape == CrashOut::ParticleSpawnShape::Square)
        {
            float values[] = { p->spawnBoxExtents.x, p->spawnBoxExtents.y, p->spawnBoxExtents.z };
            const bool extChanged = ImGui::DragFloat3("Half Extents", values, 0.05f, 0.0f, 10000.0f, "%.2f",
                ImGuiSliderFlags_AlwaysClamp);
            if (extChanged)
            {
                p->spawnBoxExtents = { values[0], values[1], values[2] };
            }
            const bool extDone = ImGui::IsItemDeactivatedAfterEdit() || (extChanged && !ImGui::IsItemActive());
            restart |= extDone;
            finished |= extDone;
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("Local half-size on X/Y/Z. Set Y to 0 for a flat square.");
            }
            const bool surfChanged = ImGui::Checkbox("Spawn on Edge / Surface", &p->spawnOnSurface);
            restart |= surfChanged;
            finished |= surfChanged;
        }
        else if (p->spawnShape == CrashOut::ParticleSpawnShape::Sphere)
        {
            restart |= drag("Radius", p->spawnRadius, 0.05f, 0.0f, 10000.0f);
            const bool surfChanged = ImGui::Checkbox("Spawn on Surface", &p->spawnOnSurface);
            restart |= surfChanged;
            finished |= surfChanged;
        }
        break;
    }
    case Mode::Burst:
    {
        restart |= dragInt("Particles per Burst", p->burstSize, 1, CrashOut::ParticleSettings::MaxCapacity);
        restart |= drag("Start Delay (s)", p->burstDelay, .05f, 0, 3600);
        break;
    }
    case Mode::Pulsed:
    {
        restart |= dragInt("Particles per Burst", p->burstSize, 1, CrashOut::ParticleSettings::MaxCapacity);
        restart |= drag("Start Delay (s)", p->burstDelay, .05f, 0, 3600);
        restart |= drag("Burst Interval (s)", p->pulseInterval, .05f, .01f, 3600);
        const bool changed = ImGui::Checkbox("Repeat Forever", &p->pulseLoop);
        restart |= changed;
        finished |= changed;
        if (!p->pulseLoop)
            restart |= dragInt("Number of Bursts", p->pulseCount, 1, CrashOut::ParticleSettings::MaxCapacity);
        break;
    }
    }
    restart |= drag("Lifetime (s)", p->lifetime, .05f, .01f, 3600);

    ImGui::SeparatorText("Motion");
    restart |= vec("Start Velocity (Local)", p->startVelocity);
    restart |= drag("Velocity Spread", p->velocitySpread, .05f, 0, 10000);
    vec("Acceleration (World)", p->acceleration);

    ImGui::SeparatorText("Scale");
    drag("Start Size", p->startSize, .01f, 0, 10000);
    drag("End Size", p->endSize, .01f, 0, 10000);
    drag("Size Multiplier", p->sizeMultiplier, .01f, 0, 100);
    {
        float xy[] = { p->sizeScaleX, p->sizeScaleY };
        const bool xyChanged = ImGui::DragFloat2("Size X / Y", xy, 0.01f, 0.0f, 100.0f, "%.2f",
            ImGuiSliderFlags_AlwaysClamp);
        if (xyChanged)
        {
            p->sizeScaleX = xy[0];
            p->sizeScaleY = xy[1];
        }
        finished |= ImGui::IsItemDeactivatedAfterEdit() || (xyChanged && !ImGui::IsItemActive());
    }
    int sizeCurve = static_cast<int>(p->sizeCurve);
    if (ImGui::Combo("Size Curve", &sizeCurve,
        "Linear\0Ease In\0Ease Out\0Smooth Step\0Grow & Shrink\0Pop In & Shrink Out\0"))
    {
        p->sizeCurve = static_cast<CrashOut::ParticleSizeCurve>(sizeCurve);
        finished = true;
    }
    const bool randSizeChanged = ImGui::Checkbox("Random Size", &p->randomSize);
    restart |= randSizeChanged;
    finished |= randSizeChanged;
    if (p->randomSize)
    {
        restart |= drag("Min Scale (x)", p->randomSizeMin, .02f, 0, 100);
        restart |= drag("Max Scale (x)", p->randomSizeMax, .02f, 0, 100);
    }

    ImGui::SeparatorText("Appearance");
    color("Start Color", p->startColor);
    color("End Color", p->endColor);
    ImGui::SeparatorText("Rotation");
    const bool rotationChanged = ImGui::Checkbox("Random Start Rotation", &p->randomRotation);
    restart |= rotationChanged;
    finished |= rotationChanged;
    if (p->randomRotation)
    {
        restart |= drag("Min Angle (deg)", p->randomRotationMin, 1.0f, -3600.0f, 3600.0f);
        restart |= drag("Max Angle (deg)", p->randomRotationMax, 1.0f, -3600.0f, 3600.0f);
    }
    else
    {
        restart |= drag("Start Angle (deg)", p->startRotation, 1.0f, -3600.0f, 3600.0f);
    }
    restart |= drag("Spin Speed (deg/s)", p->rotationSpeed, 1.0f, -3600.0f, 3600.0f);
    restart |= drag("Spin Random (+/-)", p->rotationSpeedRandom, 1.0f, 0.0f, 3600.0f);
    int blend = p->additive ? 1 : 0;
    if (ImGui::Combo("Blend", &blend, "Alpha\0Additive\0"))
    {
        p->additive = blend == 1;
        finished = true;
    }

    ImGui::TextUnformatted("Texture");
    std::optional<std::string> path;
    const auto label = (p->texturePath.empty() ? std::string("Default soft particle / select texture...") :
        p->texturePath) + "###ParticleTexture";
    try
    {
        if (ImGui::Button(label.c_str(), ImVec2(-1, 0)))
            path = OpenFileDialog(AssetKind::Texture, p->texturePath);
        if (auto dropped = AcceptAsset({L".png", L".jpg", L".jpeg", L".bmp", L".dds", L".tif", L".tiff", L".gif"}))
            path = dropped;
        if (!p->texturePath.empty() && ImGui::SmallButton("Clear Texture"))
            path = std::string{};
        if (path && *path != p->texturePath)
        {
            p->texturePath = *path;
            finished = true;
        }
    }
    catch (const std::exception& e) { ImGui::TextWrapped("Texture error: %s", e.what()); }

    // Birth-time settings take effect for fresh particles. Restart once
    // when an edit completes, not on every frame of a slider drag.
    if (restart && preview && p->enabled) p->Play();
    if (finished) inspector.SaveInspector(scene, entity);
}

static void DrawUICanvas(Entity entity, CrashOut::Scene& scene, Inspector& inspector)
{
    auto* ui=scene.GetRegistry().GetComponent<UICanvasComponent>(entity);
    if(!ui) return;
    bool changed=false;
    ImGui::DragInt("Sort order",&ui->sortOrder,1);
    changed |= ImGui::IsItemDeactivatedAfterEdit();
    auto label=(ui->assetPath.empty()?std::string("Select / drop UI asset..."):ui->assetPath)+"###UIAsset";
    std::optional<std::string> path;
    try
    {
        if(ImGui::Button(label.c_str(),ImVec2(-1,0))) path=OpenFileDialog(AssetKind::UI,ui->assetPath);
        if(auto dropped=AcceptAsset({L".ui"})) path=dropped;
        if(!ui->assetPath.empty())
        {
            if(ImGui::SmallButton("Reload UI")) CrashOut::ReloadUICanvas(*ui,inspector.GetResources());
            ImGui::SameLine();
            if(ImGui::SmallButton("Clear UI")) path=std::string{};
        }
        if(path && *path!=ui->assetPath && (path->empty()||CrashOut::IsUIAssetPath(*path)))
        {
            ui->assetPath=*path;
            CrashOut::ReloadUICanvas(*ui,inspector.GetResources());
            changed=true;
        }
        if(ui->loadedPath!=ui->assetPath) CrashOut::ReloadUICanvas(*ui,inspector.GetResources());
        if(!ui->loadError.empty()) ImGui::TextWrapped("UI asset error: %s",ui->loadError.c_str());
        else if(!ui->assetPath.empty()) ImGui::Text("%d x %d | %zu objects",ui->layout.width,ui->layout.height,ui->layout.elements.size());
    }
    catch(const std::exception& e) { ImGui::TextWrapped("UI asset error: %s",e.what()); }
    if(changed) inspector.SaveInspector(scene,entity);
}

static void DrawAnimator(Entity entity,CrashOut::Scene& scene,Inspector& inspector)
{
    auto* a=scene.GetRegistry().GetComponent<AnimatorComponent>(entity);
    if(!a) return;
    bool changed=false;
    ImGui::DragFloat("Playback speed",&a->speed,0.01f,0,10,"%.2f",ImGuiSliderFlags_AlwaysClamp);
    changed |= ImGui::IsItemDeactivatedAfterEdit();
    try
    {
        std::optional<std::string> path;
        auto label=(a->graphPath.empty()?std::string("Embedded clip 0 / select or drop graph..."):a->graphPath)+"###Graph";
        if(ImGui::Button(label.c_str(),ImVec2(-1,0))) path=OpenFileDialog(AssetKind::AnimationGraph,a->graphPath);
        if(auto drop=AcceptAsset({L".animgraph"})) path=drop;
        if(!a->graphPath.empty())
        {
            if(ImGui::SmallButton("Reload graph")) path=a->graphPath;
            ImGui::SameLine();
            if(ImGui::SmallButton("Clear graph")) path=std::string{};
        }
        if(path)
        {
            auto graph=inspector.GetResources().LoadAnimationGraph(*path);
            a->graphPath=*path; a->graph=std::move(graph); a->player.Reset();
            changed=true;
        }
        if(a->graph)
        {
            ImGui::Text("Initial state: %s",a->graph->initialState.c_str());
            ImGui::Text("%zu states | %zu transitions",a->graph->states.size(),a->graph->transitions.size());
            for(const auto& state:a->graph->states)
            {
                ImGui::BulletText("%s (%s)",state.name.c_str(),!state.blendParameterY.empty()?"2D blend tree":state.children.size()>1?"1D blend tree":"clip");
            }
        }
        else ImGui::TextDisabled("No graph: plays the first embedded FBX clip.");
        auto* mesh=scene.GetRegistry().GetComponent<MeshComponent>(entity);
        if(!mesh || !mesh->model || !mesh->model->HasSkeleton())
            ImGui::TextWrapped("Assign an FBX model to the Mesh component first.");
        else if(a->graph)
            a->graph->ValidateForModel(mesh->model->GetSkeleton(),mesh->model->GetAnimations());
        ImGui::TextWrapped("Animation runs in Play mode. Graph parameters can be set from game scripts.");
    }
    catch(const std::exception& e)
    {
        ImGui::TextWrapped("Animation asset error: %s",e.what());
        std::cerr<<e.what()<<std::endl;
    }
    if(changed) inspector.SaveInspector(scene,entity);
}

using DrawFunction = void(*)(Entity, CrashOut::Scene&, Inspector&);

bool DrawPostProcessSettings(PostProcessSettings& settings, bool aShowEnabled)
{
    auto* p = &settings;
    bool finished = aShowEnabled ? ImGui::Checkbox("Enabled", &p->enabled) : false;
    auto slider = [&](const char* name, float& value, float lo, float hi, bool log = false) {
        ImGui::SliderFloat(name, &value, lo, hi, "%.2f",
            ImGuiSliderFlags_AlwaysClamp | (log ? ImGuiSliderFlags_Logarithmic : 0));
        finished |= ImGui::IsItemDeactivatedAfterEdit();
    };
    // Checkbox remains reachable when the effect is collapsed. Distinct ID
    // scopes avoid collisions between repeated labels such as "Strength".
    auto panel = [&](const char* name, bool& enabled, auto&& draw) {
        ImGui::PushID(name);
        finished |= ImGui::Checkbox("##EffectEnabled", &enabled);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s %s", enabled ? "Disable" : "Enable", name);
        ImGui::SameLine();
        if (ImGui::TreeNodeEx(name, ImGuiTreeNodeFlags_SpanAvailWidth))
        {
            ImGui::BeginDisabled(!enabled);
            draw();
            ImGui::EndDisabled();
            ImGui::TreePop();
        }
        ImGui::PopID();
    };
    ImGui::SeparatorText("Color & Lighting");
    panel("Color Grading & Exposure", p->colorGradingEnabled, [&] {
        slider("Exposure (EV)", p->exposure, -8, 8);
        slider("Contrast", p->contrast, 0, 2);
        slider("Saturation", p->saturation, 0, 2);
        slider("Temperature", p->temperature, -1, 1);
    });
    panel("Auto Exposure", p->autoExposure, [&] {
        ImGui::TextWrapped("Automatically adapts scene exposure to brightness.");
    });
    panel("Bloom", p->bloomEnabled, [&] {
        slider("Intensity", p->bloom, 0, 3);
        slider("Threshold", p->bloomThreshold, 0, 10);
    });
    panel("Ambient Occlusion", p->ambientOcclusionEnabled, [&] {
        slider("Strength", p->ambientOcclusion, 0, 2);
        slider("Radius", p->aoRadius, .05f, 5, true);
    });
    panel("Volumetric Light", p->volumetricLightEnabled, [&] {
        int quality = std::clamp(p->volumetricQuality, 0, 2);
        if (ImGui::Combo("Quality", &quality, "Low\0Medium\0High\0"))
        {
            p->volumetricQuality = quality;
            finished = true;
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
        {
            ImGui::SetTooltip("Low: Quarter-res, 8 steps (fastest)\nMedium: Half-res, 24 jittered steps + bilateral blur\nHigh: Full-res, 64 jittered steps + dual-lobe HG + height mist + 2-pass bilateral blur");
        }
        slider("Strength", p->volumetricLight, 0, 2);
        slider("Distance", p->volumetricDistance, 1, 500, true);
    });

    ImGui::SeparatorText("Camera & Focus");
    panel("Depth of Field", p->depthOfFieldEnabled, [&] {
        slider("Strength", p->depthOfField, 0, 1);
        slider("Focus Distance", p->focusDistance, .05f, 500, true);
        slider("Focus Range", p->focusRange, .05f, 500, true);
    });
    panel("Camera Motion Blur", p->motionBlurEnabled, [&] {
        slider("Strength", p->motionBlur, 0, 1);
    });
    panel("Vignette", p->vignetteEnabled, [&] {
        slider("Strength", p->vignette, 0, 1);
    });

    ImGui::SeparatorText("Lens Effects");
    panel("Lens Flare", p->lensFlareEnabled, [&] {
        slider("Intensity", p->lensFlare, 0, 3);
        slider("Threshold", p->lensFlareThreshold, 0.05f, 10.0f);
        ImGui::TextDisabled("Includes sun starburst, anamorphic streak & bloom ghosts.");
    });
    panel("Lens Dirt", p->lensDirtEnabled, [&] {
        slider("Intensity", p->lensDirt, 0, 2);
        ImGui::TextDisabled("Procedural smudges glowing softly around bright lights.");
    });
    panel("Water Droplets", p->rainDropsEnabled, [&] {
        slider("Strength", p->rainDrops, 0, 1);
        slider("Speed", p->rainDropsSpeed, -4, 4);
        slider("Size", p->rainDropsSize, 0.25f, 3.0f);
        slider("Size Random", p->rainDropsRandomness, 0.0f, 1.0f);
        slider("Density", p->rainDropsDensity, 0.1f, 2.5f);
        ImGui::TextDisabled("Positive speed falls downward; negative slides upward.");
    });
    panel("Optics & Aberration", p->chromaticAberrationEnabled, [&] {
        slider("Chromatic", p->chromaticAberration, 0, 1);
        slider("Distortion", p->lensDistortion, -0.5f, 0.5f);
    });
    panel("Heat Haze", p->heatHazeEnabled, [&] {
        slider("Strength", p->heatHaze, 0, 1);
        ImGui::TextDisabled("Subtle rising air shimmer on distant surfaces.");
    });
    panel("Film Grain", p->filmGrainEnabled, [&] {
        slider("Strength", p->filmGrain, 0, 1);
    });

    ImGui::SeparatorText("Style & Finish");
    panel("Art Style", p->artStyleEnabled, [&] {
        int styleIdx = std::clamp(p->artStyle, 0, 7);
        if (ImGui::Combo("Style", &styleIdx,
            "None\0Toon / Cel-Shaded\0Comic / Halftone\0Sketch / Cross-Hatch\0Pixel / Retro\0Watercolor / Painterly\0Noir / Sin City\0VHS / CRT\0"))
        {
            p->artStyle = styleIdx;
            finished = true;
        }
        slider("Strength", p->artStyleStrength, 0, 1);
        const char* paramLabel = "Detail";
        switch (styleIdx)
        {
        case 1:
        case 2:
        case 3:
        {
            paramLabel = "Outlines";
            break;
        }
        case 6:
        {
            paramLabel = "Contrast";
            break;
        }
        case 4:
        {
            paramLabel = "Pixel Size";
            break;
        }
        case 5:
        {
            paramLabel = "Brush";
            break;
        }
        case 7:
        {
            paramLabel = "Warp";
            break;
        }
        default:
        {
            break;
        }
        }
        if (styleIdx > 0)
        {
            slider(paramLabel, p->artStyleParameter, 0, 1);
        }
        if (styleIdx == 1 || styleIdx == 2 || styleIdx == 4)
        {
            ImGui::SliderFloat("Bands", &p->artStyleBands, 2.0f, 12.0f, "%.0f", ImGuiSliderFlags_AlwaysClamp);
            finished |= ImGui::IsItemDeactivatedAfterEdit();
        }
        else if (styleIdx == 6)
        {
            int accent = std::clamp(p->artStyleAccent, 0, 7);
            if (ImGui::Combo("Accent Color", &accent,
                "None\0Red\0Orange\0Yellow\0Green\0Cyan / Teal\0Blue\0Purple / Magenta\0"))
            {
                p->artStyleAccent = accent;
                finished = true;
            }
            finished |= ImGui::Checkbox("Outlines", &p->artStyleOutlines);
        }
    });
    panel("Sharpening", p->sharpeningEnabled, [&] {
        slider("Strength", p->sharpening, 0, 1);
    });
    panel("FXAA", p->fxaa, [&] {
        ImGui::TextWrapped("Smooths high-contrast edges in the final image.");
    });
    return finished;
}

static void DrawPostProcess(Entity entity, CrashOut::Scene& scene, Inspector& inspector)
{
    auto* p = scene.GetRegistry().GetComponent<PostProcessComponent>(entity);
    if (!p) return;
    const Entity activeCamera = scene.GetPrimaryCamera();
    const auto* lens = scene.GetRegistry().GetComponent<CameraComponent>(activeCamera);
    const Entity source = scene.GetPostProcessSource(activeCamera);
    if (!lens)
        ImGui::TextWrapped("No primary camera. Mark a Camera as primary to preview Post FX.");
    else if (!lens->postFx)
        ImGui::TextWrapped("Enable Post FX on the primary Camera to preview these settings.");
    else if (source == entity)
        ImGui::TextDisabled("Active profile for the Game Camera.");
    else
    {
        const auto* name = scene.GetRegistry().GetComponent<NameComponent>(source);
        ImGui::TextWrapped("Not used by the Game Camera. Active profile: %s (#%u).",
            source ? (name ? name->name.c_str() : "Entity") : "Defaults",
            static_cast<unsigned>(source));
    }
    if (DrawPostProcessSettings(*p, false)) inspector.SaveInspector(scene,entity);
}

template<typename T>
static void DrawNewCollider(Entity entity,CrashOut::Scene& scene,Inspector& inspector)
{
    auto& registry=scene.GetRegistry();
    auto* c=registry.GetComponent<T>(entity);
    if(!c) return;
    bool changed=false;
    auto field=[&](const char* label,auto& value,float low=0.f,float high=0.f)
    {
        const auto result=PropertyDrawer::DrawField(label,value,low,high);
        changed |= result.finished;
    };
    if constexpr(std::is_same_v<T,SphereColliderComponent>)
    {
        field("Radius",c->radius,.001f,10000.f);
        field("Local Offset",c->localOffset);
        field("Static",c->isStatic);
        if(!c->isStatic) field("Density",c->density,.001f,10000.f);
        field("Trigger / Sensor",c->isSensor);
        ImGui::TextWrapped("A native sphere uses the largest absolute scale axis for its radius. Dynamic spheres roll and fall under gravity.");
    }
    else if constexpr(std::is_same_v<T,MeshColliderComponent>)
    {
        int detail=static_cast<int>(c->detail);
        if(ImGui::Combo("Detail Level",&detail,"Low (Bounding Box)\0Medium (Convex Hull)\0High (Triangle Mesh)\0"))
        {
            c->detail=static_cast<MeshColliderDetail>(detail);
            changed=true;
        }
        const auto* mesh=registry.GetComponent<MeshComponent>(entity);
        if(!mesh || !mesh->model)
            ImGui::TextDisabled("Assign a model in the Mesh component to enable collision.");
        else
        {
            ImGui::Text("Source triangles: %zu",mesh->model->GetCollisionIndices().size()/3);
            switch(c->detail)
            {
            case MeshColliderDetail::Low:
            {
                ImGui::TextWrapped("Fastest: one simple box around the entire model, regardless of polygon count.");
                break;
            }
            case MeshColliderDetail::Medium:
            {
                ImGui::TextWrapped("One simplified convex hull with at most 26 support points. Concavities are filled; flat models use a thin box.");
                break;
            }
            case MeshColliderDetail::High:
            {
                ImGui::TextWrapped("Native triangle mesh with spatial acceleration. Best for detailed static level geometry.");
                break;
            }
            }
        }
        ImGui::TextWrapped("Static collision uses the model's bind pose; animated deformation is not simulated. Scene gizmo shows the bounding box preview.");
    }
    else
    {
        const auto* terrain=registry.GetComponent<TerrainComponent>(entity);
        if(!terrain) ImGui::TextDisabled("Add a Terrain component to enable collision.");
        else ImGui::Text("Heightfield: %d x %d samples",terrain->Width()+1,terrain->Depth()+1);
        ImGui::TextWrapped("Static native heightfield follows terrain edits. Collision covers the whole terrain independently of visual LOD and streaming. Scale must be positive.");
    }
    field("Friction",c->friction,0.f,10.f);
    field("Restitution",c->restitution,0.f,1.f);
    if(changed) inspector.SaveInspector(scene,entity);
}

static void DrawTerrainObject(Entity entity, CrashOut::Scene& scene, Inspector& inspector)
{
    auto* obj = scene.GetRegistry().GetComponent<TerrainObjectComponent>(entity);
    if (!obj)
    {
        return;
    }
    // Leave max unclamped so scaled FBX models (e.g. scale 0.016) can enter large local halfExtents.
    auto ext = PropertyDrawer::DrawField("halfExtents", obj->halfExtents);
    obj->halfExtents.x = (std::max)(0.05f, obj->halfExtents.x);
    obj->halfExtents.y = (std::max)(0.05f, obj->halfExtents.y);
    obj->halfExtents.z = (std::max)(0.05f, obj->halfExtents.z);
    if (const auto* transform = scene.GetRegistry().GetComponent<TransformComponent>(entity))
    {
        ImGui::TextDisabled("World pad: %.1f x %.1f  (height %.1f)",
            std::abs(obj->halfExtents.x * transform->scale.x) * 2.0f,
            std::abs(obj->halfExtents.z * transform->scale.z) * 2.0f,
            std::abs(obj->halfExtents.y * transform->scale.y) * 2.0f);
    }
    auto off = PropertyDrawer::DrawField("localOffset", obj->localOffset);
    auto blend = PropertyDrawer::DrawField("blendRadius", obj->blendRadius);
    obj->blendRadius = (std::max)(0.0f, obj->blendRadius);
    auto heightOff = PropertyDrawer::DrawField("heightOffset", obj->heightOffset);
    auto clearFol = PropertyDrawer::DrawField("clearFoliage", obj->clearFoliage);

    bool updateTerrain = false;
    bool clearTerrain = false;
    bool hasObjectBackup = false;
    if (const auto* terrainPool = scene.GetRegistry().GetPool<TerrainComponent>())
    {
        for (const auto& [tEntity, terrain] : terrainPool->data)
        {
            if (!terrain.objectBaseHeights.empty())
            {
                hasObjectBackup = true;
                break;
            }
        }
    }
    ImGui::Spacing();
    if (EditorTheme::IconButton("##UpdateTerrainBtn", EditorTheme::IconKind::Terrain,
            "Update Terrain", false, EditorTheme::Colors::ACCENT, 0, 24.0f,
            "Flatten the terrain beneath this object, restore previous spots, and blend surrounding ground smoothly."))
    {
        updateTerrain = true;
    }
    ImGui::SameLine(0.0f, 6.0f);
    ImGui::BeginDisabled(!hasObjectBackup || !obj->applied);
    if (EditorTheme::IconButton("##ClearTerrainObjectBtn", EditorTheme::IconKind::Cancel,
            "Clear", false, EditorTheme::Colors::ACCENT, 0, 24.0f,
            "Revert only this Terrain Object's changes and restore the original ground beneath it."))
    {
        clearTerrain = true;
    }
    ImGui::EndDisabled();
    ImGui::TextDisabled("Flattens ground under this box and blends smoothly over Blend Radius.");

    const bool finished = ext.finished || off.finished || blend.finished ||
        heightOff.finished || clearFol.finished;
    if (updateTerrain || clearTerrain)
    {
        obj->applied = updateTerrain;
        struct TerrainJob
        {
            Entity id = 0;
            std::shared_ptr<CrashOut::TerrainData> draft;
            std::vector<CrashOut::TerrainObjectFootprint> footprints;
            bool changed = false;
        };
        auto jobs = std::make_shared<std::vector<TerrainJob>>();
        if (auto* terrainPool = scene.GetRegistry().GetPool<TerrainComponent>())
        {
            for (const auto& [tEntity, terrain] : terrainPool->data)
            {
                auto footprints = CrashOut::TerrainSystem::BuildTerrainObjectFootprints(
                    scene.GetRegistry(), static_cast<uint64_t>(tEntity));
                if (footprints.empty() && terrain.objectBaseHeights.empty())
                {
                    continue;
                }
                TerrainJob job;
                job.id = tEntity;
                job.draft = std::make_shared<CrashOut::TerrainData>(static_cast<const CrashOut::TerrainData&>(terrain));
                job.footprints = std::move(footprints);
                jobs->push_back(std::move(job));
            }
        }
        if (!jobs->empty())
        {
            auto* scenePtr = &scene;
            auto* inspectorPtr = &inspector;
            EditorTheme::RunAsyncBusy(
                clearTerrain ? "Clearing Terrain Object..." : "Updating Terrain...",
                clearTerrain ? "Restoring original ground and refreshing foliage..." : "Flattening object pads and refreshing foliage...",
                [jobs]()
                {
                    for (auto& job : *jobs)
                    {
                        job.changed = job.draft->ApplyFootprints(job.footprints);
                    }
                },
                [scenePtr, inspectorPtr, entity, jobs]()
                {
                    for (auto& job : *jobs)
                    {
                        if (job.changed)
                        {
                            if (auto* live = scenePtr->GetRegistry().GetComponent<TerrainComponent>(job.id))
                            {
                                static_cast<CrashOut::TerrainData&>(*live) = std::move(*job.draft);
                                inspectorPtr->SaveInspector(*scenePtr, job.id, true);
                            }
                        }
                    }
                    inspectorPtr->SaveInspector(*scenePtr, entity);
                });
        }
    }
    if (finished)
    {
        inspector.SaveInspector(scene, entity);
    }
}

static void DrawTerrainSpline(Entity entity, CrashOut::Scene& scene, Inspector& inspector)
{
    auto* sp = scene.GetRegistry().GetComponent<TerrainSplineComponent>(entity);
    if (!sp)
    {
        return;
    }

    auto makeCircle = [&](int aCount, float aRadius)
    {
        const int count = std::clamp(aCount, 3, 64);
        const float r = (std::max)(1.0f, aRadius);
        sp->points.clear();
        sp->points.reserve(static_cast<size_t>(count));
        constexpr float kTwoPi = 6.28318530718f;
        for (int i = 0; i < count; ++i)
        {
            const float angle = (kTwoPi * static_cast<float>(i)) / static_cast<float>(count);
            sp->points.push_back({ std::cos(angle) * r, 0.0f, std::sin(angle) * r });
        }
    };

    bool changed = false;
    int modeIdx = std::clamp(static_cast<int>(sp->mode), 0, 3);
    if (ImGui::Combo("Mode", &modeIdx, "River\0Road\0Generated Mountain Range\0Lake Circle\0"))
    {
        sp->mode = static_cast<TerrainSplineMode>(modeIdx);
        if (sp->mode == TerrainSplineMode::LakeCircle && sp->points.size() < 4)
        {
            makeCircle(8, sp->lakeCircleRadius);
        }
        changed = true;
    }

    if (sp->mode != TerrainSplineMode::MountainRange)
    {
        changed |= ImGui::Checkbox("Follow Terrain Height", &sp->followTerrain);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
        {
            ImGui::SetTooltip("On: point Y acts as an offset above/below the natural ground.\nOff: terrain terraforms directly to each point's exact Y height.");
        }
    }
    changed |= ImGui::Checkbox("Auto-Update Terrain", &sp->autoUpdateTerrain);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
    {
        ImGui::SetTooltip("Automatically terraforms the terrain when moving points in the Scene or editing settings.");
    }
    ImGui::TextDisabled("Tip: Click & drag numbered points directly in the Scene View.");

    // Integer point count that appends/removes control points smoothly.
    ImGui::SeparatorText("Spline Points");
    int pointCount = static_cast<int>(sp->points.size());
    if (ImGui::InputInt("Point Count", &pointCount))
    {
        pointCount = std::clamp(pointCount, 2, 64);
        while (static_cast<int>(sp->points.size()) < pointCount)
        {
            DirectX::XMFLOAT3 nextPt{ 10.0f, 0.0f, 0.0f };
            if (sp->points.size() >= 2)
            {
                const auto& prev = sp->points[sp->points.size() - 2];
                const auto& last = sp->points[sp->points.size() - 1];
                float dx = last.x - prev.x;
                float dy = last.y - prev.y;
                float dz = last.z - prev.z;
                const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (len > 0.001f)
                {
                    const float step = std::clamp(len, 6.0f, 16.0f);
                    dx = dx / len * step;
                    dy = dy / len * step;
                    dz = dz / len * step;
                }
                else
                {
                    dx = 10.0f;
                    dy = 0.0f;
                    dz = 0.0f;
                }
                nextPt = { last.x + dx, last.y + dy, last.z + dz };
            }
            else if (sp->points.size() == 1)
            {
                const auto& last = sp->points[0];
                nextPt = { last.x + 10.0f, last.y, last.z };
            }
            sp->points.push_back(nextPt);
        }
        if (static_cast<int>(sp->points.size()) > pointCount)
        {
            sp->points.resize(static_cast<size_t>(pointCount));
        }
        changed = true;
    }

    for (size_t i = 0; i < sp->points.size(); ++i)
    {
        ImGui::PushID(static_cast<int>(i));
        char label[32] = {};
        std::snprintf(label, sizeof(label), "Point %zu", i);
        auto res = PropertyDrawer::DrawField(label, sp->points[i]);
        changed |= res.finished;
        ImGui::PopID();
    }

    // Mode-specific settings.
    auto drawPaintLayer = [&](const char* aLabel, int& inoutLayer)
    {
        if (ImGui::InputInt(aLabel, &inoutLayer))
        {
            inoutLayer = std::clamp(inoutLayer, -1, CrashOut::TerrainMaxPaintTextures - 1);
            changed = true;
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
        {
            ImGui::SetTooltip("-1 = Height only (no texture paint). 0..7 = Terrain paint texture index.");
        }
    };

    auto drawSplineWaterUI = [&]()
    {
        changed |= ImGui::Checkbox("Create Water", &sp->createWater);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
        {
            ImGui::SetTooltip("Generates a water surface mesh specifically for this river or lake.");
        }
        if (!sp->createWater)
        {
            return;
        }
        ImGui::Indent(8.0f);
        ImGui::DragFloat("Water Height Offset", &sp->waterLevelOffset, 0.05f, -32.0f, 32.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        int wsIdx = std::clamp(static_cast<int>(sp->waterStyle), 0, 3);
        if (ImGui::Combo("Water Style", &wsIdx, "Stylized / Cartoon\0Realistic\0Cel-Shaded\0Custom Shader\0"))
        {
            sp->waterStyle = static_cast<CrashOut::TerrainWaterStyle>(wsIdx);
            changed = true;
        }
        if (sp->waterStyle == CrashOut::TerrainWaterStyle::Custom)
        {
            char pathBuf[512] = {};
            sp->waterCustomShader.copy(pathBuf, sizeof(pathBuf) - 1);
            if (ImGui::InputText("Shader Path", pathBuf, sizeof(pathBuf)))
            {
                sp->waterCustomShader = pathBuf;
                changed = true;
            }
            ImGui::TextDisabled("Example: Assets/Terrain/Water/CustomWater.hlsl");
        }
        ImGui::DragFloat("Wave Height", &sp->waterWaveHeight, 0.01f, 0.0f, 5.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::DragFloat("Wave Speed", &sp->waterWaveSpeed, 0.05f, 0.0f, 10.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::DragFloat("Wave Scale", &sp->waterWaveScale, 0.01f, 0.01f, 10.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SliderFloat("Opacity", &sp->waterOpacity, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::DragFloat("Foam Width", &sp->waterFoamWidth, 0.05f, 0.0f, 20.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        changed |= ImGui::ColorEdit3("Shallow Color", sp->waterShallowColor.data());
        changed |= ImGui::ColorEdit3("Deep Color", sp->waterDeepColor.data());
        changed |= ImGui::ColorEdit3("Foam Color", sp->waterFoamColor.data());
        ImGui::Unindent(8.0f);
    };

    if (sp->mode == TerrainSplineMode::River)
    {
        ImGui::SeparatorText("River Settings");
        ImGui::DragFloat("Width", &sp->width, 0.2f, 0.5f, 100.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::DragFloat("Bank Blend", &sp->blendWidth, 0.2f, 0.0f, 100.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::DragFloat("Depth", &sp->riverDepth, 0.1f, 0.1f, 64.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SliderFloat("Bank Steepness", &sp->riverBankSlope, 0.3f, 4.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SliderFloat("Bed Noise", &sp->riverBedNoise, 0.0f, 2.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        drawPaintLayer("River Bed Paint Layer", sp->riverPaintLayer);
        changed |= ImGui::Checkbox("Clear Foliage", &sp->clearFoliage);
        drawSplineWaterUI();
    }
    else if (sp->mode == TerrainSplineMode::Road)
    {
        ImGui::SeparatorText("Road Settings");
        ImGui::DragFloat("Width", &sp->width, 0.2f, 0.5f, 100.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::DragFloat("Side Flat Distance", &sp->roadFlatMargin, 0.2f, 0.0f, 50.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
        {
            ImGui::SetTooltip("Extra flat distance on each side of the road kept at road height (unpainted so grass sits flat beside the road).");
        }
        ImGui::DragFloat("Terrain Blend Radius", &sp->blendWidth, 0.2f, 0.0f, 100.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
        {
            ImGui::SetTooltip("Horizontal slope distance from the flat side edge back to the natural terrain. Smaller = steeper, larger = gentler.");
        }
        ImGui::SliderFloat("Blend Steepness", &sp->roadBlendSteepness, 0.25f, 4.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
        {
            ImGui::SetTooltip("Controls the embankment curve shape: < 1.0 stays flatter longer then drops sharply; > 1.0 slopes away faster.");
        }
        ImGui::DragFloat("Height Offset", &sp->roadHeightOffset, 0.02f, -2.0f, 2.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        drawPaintLayer("Road Paint Layer", sp->roadPaintLayer);
        changed |= ImGui::Checkbox("Clear Foliage", &sp->clearFoliage);
        if (sp->clearFoliage)
        {
            ImGui::DragFloat("Min Distance", &sp->roadFoliageMinDistance, 0.05f, 0.0f, 25.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            changed |= ImGui::IsItemDeactivatedAfterEdit();
            ImGui::DragFloat("Edge Noise", &sp->roadFoliageEdgeNoise, 0.05f, 0.0f, 25.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            changed |= ImGui::IsItemDeactivatedAfterEdit();
            ImGui::DragFloat("Falloff Distance", &sp->roadFoliageFalloffDistance, 0.05f, 0.0f, 50.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            changed |= ImGui::IsItemDeactivatedAfterEdit();
        }
    }
    else if (sp->mode == TerrainSplineMode::LakeCircle)
    {
        ImGui::SeparatorText("Lake Circle Settings");
        ImGui::DragFloat("Circle Radius", &sp->lakeCircleRadius, 0.5f, 1.0f, 200.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        if (ImGui::Button("Make Circle"))
        {
            const int count = (std::max)(6, static_cast<int>(sp->points.size()));
            makeCircle(count, sp->lakeCircleRadius);
            changed = true;
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
        {
            ImGui::SetTooltip("Arranges the spline points into a smooth closed circle using Circle Radius.");
        }
        ImGui::DragFloat("Shore Bank Width", &sp->width, 0.2f, 0.5f, 100.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::DragFloat("Outer Rim Blend", &sp->blendWidth, 0.2f, 0.0f, 100.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::DragFloat("Depth", &sp->lakeDepth, 0.1f, 0.1f, 64.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SliderFloat("Bank Steepness", &sp->lakeBankSlope, 0.25f, 4.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SliderFloat("Bed Noise", &sp->lakeBedNoise, 0.0f, 2.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        drawPaintLayer("Lake Bed Paint Layer", sp->lakePaintLayer);
        changed |= ImGui::Checkbox("Clear Foliage", &sp->clearFoliage);
        drawSplineWaterUI();
    }
    else
    {
        ImGui::SeparatorText("Mountain Range Settings");
        ImGui::DragFloat("Base Width", &sp->width, 0.5f, 1.0f, 200.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::DragFloat("Falloff Width", &sp->blendWidth, 0.5f, 0.0f, 200.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::DragFloat("Peak Height", &sp->mountainHeight, 0.5f, 0.5f, 128.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SliderFloat("Ridge Sharpness", &sp->mountainRidgeSharpness, 0.4f, 3.5f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SliderFloat("Noise Strength", &sp->mountainNoiseStrength, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::DragFloat("Noise Frequency", &sp->mountainNoiseFrequency, 0.005f, 0.005f, 0.5f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        int seedInt = static_cast<int>(sp->mountainSeed);
        if (ImGui::InputInt("Seed", &seedInt))
        {
            sp->mountainSeed = static_cast<uint32_t>(seedInt);
            changed = true;
        }
        drawPaintLayer("Mountain Paint Layer", sp->mountainPaintLayer);
        changed |= ImGui::Checkbox("Clear Foliage", &sp->clearFoliage);
    }

    bool updateSplines = false;
    bool clearSplines = false;
    bool hasSplineBackup = false;
    if (const auto* terrainPool = scene.GetRegistry().GetPool<TerrainComponent>())
    {
        for (const auto& [tEntity, terrain] : terrainPool->data)
        {
            if (!terrain.splineBaseHeights.empty() || !terrain.splineBasePaint.empty())
            {
                hasSplineBackup = true;
                break;
            }
        }
    }
    ImGui::Spacing();
    if (EditorTheme::IconButton("##UpdateTerrainSplineBtn", EditorTheme::IconKind::Terrain,
            "Update Terrain", false, EditorTheme::Colors::ACCENT, 0, 24.0f,
            "Restore previous spline changes and re-apply all active Terrain Splines."))
    {
        updateSplines = true;
    }
    ImGui::SameLine(0.0f, 6.0f);
    ImGui::BeginDisabled(!hasSplineBackup || !sp->applied);
    if (EditorTheme::IconButton("##ClearTerrainSplineBtn", EditorTheme::IconKind::Cancel,
            "Clear", false, EditorTheme::Colors::ACCENT, 0, 24.0f,
            "Revert only this Terrain Spline's changes while keeping all other splines applied."))
    {
        clearSplines = true;
    }
    ImGui::EndDisabled();
    if (updateSplines || clearSplines)
    {
        sp->applied = updateSplines;
        struct SplineJob
        {
            Entity id = 0;
            std::shared_ptr<CrashOut::TerrainData> draft;
            std::vector<CrashOut::TerrainSplineData> splines;
            bool changed = false;
        };
        auto jobs = std::make_shared<std::vector<SplineJob>>();
        if (auto* terrainPool = scene.GetRegistry().GetPool<TerrainComponent>())
        {
            for (const auto& [tEntity, terrain] : terrainPool->data)
            {
                auto splines = CrashOut::TerrainSystem::BuildTerrainSplineData(
                    scene.GetRegistry(), static_cast<uint64_t>(tEntity));
                if (splines.empty() && terrain.splineBaseHeights.empty() && terrain.splineBasePaint.empty())
                {
                    continue;
                }
                SplineJob job;
                job.id = tEntity;
                job.draft = std::make_shared<CrashOut::TerrainData>(static_cast<const CrashOut::TerrainData&>(terrain));
                job.splines = std::move(splines);
                jobs->push_back(std::move(job));
            }
        }
        if (!jobs->empty())
        {
            auto* scenePtr = &scene;
            auto* inspectorPtr = &inspector;
            EditorTheme::RunAsyncBusy(
                clearSplines ? "Clearing Terrain Splines..." : "Updating Terrain Splines...",
                clearSplines ? "Restoring original ground, paint, and foliage..." : "Carving rivers, roads, and mountain ranges...",
                [jobs]()
                {
                    for (auto& job : *jobs)
                    {
                        job.changed = job.draft->ApplySplines(job.splines);
                    }
                },
                [scenePtr, inspectorPtr, entity, jobs]()
                {
                    for (auto& job : *jobs)
                    {
                        if (job.changed)
                        {
                            if (auto* live = scenePtr->GetRegistry().GetComponent<TerrainComponent>(job.id))
                            {
                                static_cast<CrashOut::TerrainData&>(*live) = std::move(*job.draft);
                                inspectorPtr->SaveInspector(*scenePtr, job.id, true);
                            }
                        }
                    }
                    inspectorPtr->SaveInspector(*scenePtr, entity);
                });
        }
    }

    if (changed)
    {
        inspector.SaveInspector(scene, entity);
        if (sp->autoUpdateTerrain)
        {
            if (CrashOut::TerrainSystem::ApplyTerrainSplines(scene.GetRegistry(), 0, true))
            {
                if (auto* terrainPool = scene.GetRegistry().GetPool<TerrainComponent>())
                {
                    for (const auto& [tEntity, terrain] : terrainPool->data)
                    {
                        inspector.SaveInspector(scene, tEntity, true);
                    }
                }
            }
        }
    }
}

static void DrawInGameStats(Entity entity, CrashOut::Scene& scene, Inspector& inspector)
{
    auto* st = scene.GetRegistry().GetComponent<InGameStatsComponent>(entity);
    if (!st)
    {
        return;
    }
    bool changed = false;
    changed |= ImGui::Checkbox("Show FPS", &st->showFps);
    changed |= ImGui::Checkbox("Show Frame Time (ms)", &st->showFrameTime);
    changed |= ImGui::Checkbox("Show Background", &st->showBackground);
    changed |= ImGui::Checkbox("Color by Performance", &st->colorByPerformance);
    ImGui::SliderFloat("Scale", &st->fontScale, 0.6f, 2.5f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    changed |= ImGui::IsItemDeactivatedAfterEdit();
    ImGui::DragFloat("Margin Right", &st->marginX, 1.0f, 0.0f, 400.0f, "%.0f px", ImGuiSliderFlags_AlwaysClamp);
    changed |= ImGui::IsItemDeactivatedAfterEdit();
    ImGui::DragFloat("Margin Top", &st->marginY, 1.0f, 0.0f, 400.0f, "%.0f px", ImGuiSliderFlags_AlwaysClamp);
    changed |= ImGui::IsItemDeactivatedAfterEdit();
    if (!st->colorByPerformance)
    {
        changed |= ImGui::ColorEdit4("Text Color", &st->textColor.x);
    }
    ImGui::TextDisabled("Displays automatically in the top-right corner during Game Cam preview, Play Mode, and exported builds.");
    if (changed)
    {
        inspector.SaveInspector(scene, entity);
    }
}

static const std::unordered_map<std::type_index, DrawFunction> componentDrawers =
{
	{ typeid(NameComponent), DrawAutoComponent<NameComponent> },

	{ typeid(TransformComponent), DrawTransform },

	{ typeid(AudioSourceComponent), DrawAudioSource },
    { typeid(ParticleSystemComponent), DrawParticleSystem },

	{ typeid(CameraComponent), DrawAutoComponent<CameraComponent> },
    { typeid(PostProcessComponent), DrawPostProcess },

	{ typeid(MeshComponent), DrawAutoComponent<MeshComponent> },
    { typeid(AnimatorComponent), DrawAnimator },
    { typeid(UICanvasComponent), DrawUICanvas },
    { typeid(TerrainComponent), DrawTerrainComponent },
    { typeid(TerrainObjectComponent), DrawTerrainObject },
    { typeid(TerrainSplineComponent), DrawTerrainSpline },
    { typeid(InGameStatsComponent), DrawInGameStats },

	{ typeid(MaterialComponent), DrawAutoComponent<MaterialComponent> },

	{ typeid(BoxColliderComponent), DrawAutoComponent<BoxColliderComponent> },

	{ typeid(StandaloneBoxColliderComponent), DrawAutoComponent<StandaloneBoxColliderComponent> },
    { typeid(SphereColliderComponent), DrawNewCollider<SphereColliderComponent> },
    { typeid(MeshColliderComponent), DrawNewCollider<MeshColliderComponent> },
    { typeid(TerrainColliderComponent), DrawNewCollider<TerrainColliderComponent> },

	{ typeid(PointLightComponent), DrawAutoComponent<PointLightComponent> },

	{ typeid(DirectionalLightComponent), DrawAutoComponent<DirectionalLightComponent> },

	{ typeid(SpotLightComponent), DrawAutoComponent<SpotLightComponent> }
};




Component::Component(std::type_index type) : myComponentType(type), myComponentName(type.name())
{
    if (type == typeid(NameComponent)) myComponentName = "Name";
    else if (type == typeid(TransformComponent)) myComponentName = "Transform";
    else if (type == typeid(MeshComponent)) myComponentName = "Mesh";
    else if (type == typeid(TerrainComponent)) myComponentName = "Terrain";
    else if (type == typeid(TerrainObjectComponent)) myComponentName = "Terrain Object";
    else if (type == typeid(TerrainSplineComponent)) myComponentName = "Terrain Spline";
    else if (type == typeid(InGameStatsComponent)) myComponentName = "In Game Stats";
    else if (type == typeid(UICanvasComponent)) myComponentName = "UI Canvas";
    else if (type == typeid(AnimatorComponent)) myComponentName = "Animator";
    else if (type == typeid(MaterialComponent)) myComponentName = "Material";
    else if (type == typeid(AudioSourceComponent)) myComponentName = "Audio Source";
    else if (type == typeid(ParticleSystemComponent)) myComponentName = "Particle System";
    else if (type == typeid(CameraComponent)) myComponentName = "Camera";
    else if (type == typeid(PostProcessComponent)) myComponentName = "Post Processing";
    else if (type == typeid(BoxColliderComponent)) myComponentName = "Box Collider (Physics)";
    else if (type == typeid(StandaloneBoxColliderComponent)) myComponentName = "Box Collider (No Physics)";
    else if (type == typeid(SphereColliderComponent)) myComponentName = "Sphere Collider";
    else if (type == typeid(MeshColliderComponent)) myComponentName = "Mesh Collider";
    else if (type == typeid(TerrainColliderComponent)) myComponentName = "Terrain Collider";
    else if (type == typeid(PointLightComponent)) myComponentName = "Point Light";
    else if (type == typeid(DirectionalLightComponent)) myComponentName = "Directional Light";
    else if (type == typeid(SpotLightComponent)) myComponentName = "Spot Light";
    else if (myComponentName.rfind("struct ", 0) == 0) myComponentName.erase(0, 7);
}


void Component::Init(std::type_index aComponentType)
{

}

static bool* GetComponentEnabledPtr(Registry& registry, Entity entity, std::type_index type)
{
    if (type == typeid(MeshComponent))
    {
        if (auto* c = registry.GetComponent<MeshComponent>(entity)) return &c->enabled;
    }
    else if (type == typeid(DirectionalLightComponent))
    {
        if (auto* c = registry.GetComponent<DirectionalLightComponent>(entity)) return &c->enabled;
    }
    else if (type == typeid(PointLightComponent))
    {
        if (auto* c = registry.GetComponent<PointLightComponent>(entity)) return &c->enabled;
    }
    else if (type == typeid(SpotLightComponent))
    {
        if (auto* c = registry.GetComponent<SpotLightComponent>(entity)) return &c->enabled;
    }
    else if (type == typeid(AnimatorComponent))
    {
        if (auto* c = registry.GetComponent<AnimatorComponent>(entity)) return &c->enabled;
    }
    else if (type == typeid(PostProcessComponent))
    {
        if (auto* c = registry.GetComponent<PostProcessComponent>(entity)) return &c->enabled;
    }
    else if (type == typeid(UICanvasComponent))
    {
        if (auto* c = registry.GetComponent<UICanvasComponent>(entity)) return &c->enabled;
    }
    else if (type == typeid(TerrainObjectComponent))
    {
        if (auto* c = registry.GetComponent<TerrainObjectComponent>(entity)) return &c->enabled;
    }
    else if (type == typeid(TerrainSplineComponent))
    {
        if (auto* c = registry.GetComponent<TerrainSplineComponent>(entity)) return &c->enabled;
    }
    else if (type == typeid(InGameStatsComponent))
    {
        if (auto* c = registry.GetComponent<InGameStatsComponent>(entity)) return &c->enabled;
    }
    else if (type == typeid(ParticleSystemComponent))
    {
        if (auto* c = registry.GetComponent<ParticleSystemComponent>(entity)) return &c->enabled;
    }
    else if (type == typeid(TerrainComponent))
    {
        if (auto* c = registry.GetComponent<TerrainComponent>(entity)) return &c->enabled;
    }
    else if (type == typeid(BoxColliderComponent))
    {
        if (auto* c = registry.GetComponent<BoxColliderComponent>(entity)) return &c->enabled;
    }
    else if (type == typeid(StandaloneBoxColliderComponent))
    {
        if (auto* c = registry.GetComponent<StandaloneBoxColliderComponent>(entity)) return &c->enabled;
    }
    else if (type == typeid(SphereColliderComponent))
    {
        if (auto* c = registry.GetComponent<SphereColliderComponent>(entity)) return &c->enabled;
    }
    else if (type == typeid(MeshColliderComponent))
    {
        if (auto* c = registry.GetComponent<MeshColliderComponent>(entity)) return &c->enabled;
    }
    else if (type == typeid(TerrainColliderComponent))
    {
        if (auto* c = registry.GetComponent<TerrainColliderComponent>(entity)) return &c->enabled;
    }
    else if (type == typeid(AudioSourceComponent))
    {
        if (auto* c = registry.GetComponent<AudioSourceComponent>(entity)) return &c->enabled;
    }
    else if (type == typeid(CameraComponent))
    {
        if (auto* c = registry.GetComponent<CameraComponent>(entity)) return &c->enabled;
    }
    return nullptr;
}

void Component::Update(Entity& entityId, CrashOut::Scene& scene, Inspector& aInspector)
{
    auto& registry = scene.GetRegistry();
    ImGui::PushID(static_cast<int>(entityId));
    ImGui::PushID(myComponentType.name());

    bool settingsClicked = false;
    bool rightClicked = false;
    bool enabledChanged = false;
    bool* enabledPtr = GetComponentEnabledPtr(registry, entityId, myComponentType);
    const bool expanded = EditorTheme::BeginComponentCard(
        myComponentName.c_str(),
        myComponentType,
        true,
        settingsClicked,
        rightClicked,
        0,
        EditorTheme::IconKind::Count,
        enabledPtr,
        &enabledChanged);
    if (enabledChanged)
    {
        aInspector.SaveInspector(scene, entityId);
    }
    if (settingsClicked || rightClicked)
    {
        ImGui::OpenPopup("ComponentSettings");
    }

    bool removed = false;
    if (ImGui::BeginPopup("ComponentSettings"))
    {
        ImGui::PushFont(EditorTheme::GetBoldFont());
        ImGui::TextUnformatted(myComponentName.c_str());
        ImGui::PopFont();
        ImGui::Separator();
        const bool removable = myComponentType != typeid(NameComponent) &&
            myComponentType != typeid(TransformComponent) &&
            myComponentType != typeid(RelationshipComponent);
        if (ImGui::MenuItem("Remove Component", nullptr, false, removable) &&
            aInspector.SaveInspector(scene, entityId, myComponentType == typeid(TerrainComponent)))
        {
            removed = registry.RemoveComponent(entityId, myComponentType);
            if (removed)
            {
                const bool removedSpline = (myComponentType == typeid(TerrainSplineComponent));
                const bool removedObject = (myComponentType == typeid(TerrainObjectComponent));
                if (removedSpline && CrashOut::TerrainSystem::ApplyTerrainSplines(registry, 0, true))
                {
                    if (auto* terrainPool = registry.GetPool<TerrainComponent>())
                    {
                        for (const auto& [tEntity, terrain] : terrainPool->data)
                        {
                            aInspector.SaveInspector(scene, tEntity, true);
                        }
                    }
                }
                if (removedObject && CrashOut::TerrainSystem::ApplyTerrainObjects(registry, 0))
                {
                    if (auto* terrainPool = registry.GetPool<TerrainComponent>())
                    {
                        for (const auto& [tEntity, terrain] : terrainPool->data)
                        {
                            aInspector.SaveInspector(scene, tEntity, true);
                        }
                    }
                }
                aInspector.SaveInspector(scene, entityId);
            }
        }
        ImGui::EndPopup();
    }
    ImGui::PopID();
    ImGui::PopID();

    if (expanded)
    {
        if (!removed)
        {
            DrawProperties(entityId, scene, aInspector);
        }
        EditorTheme::EndComponentCard();
    }
}


void Component::DrawProperties(Entity entityId, CrashOut::Scene& scene, Inspector& aInspector)
{
	auto it = componentDrawers.find(myComponentType);

	if (it != componentDrawers.end())
	{
		ImGui::PushID(static_cast<int>(entityId));
		ImGui::PushID(myComponentType.name());

		it->second(entityId, scene, aInspector);

		ImGui::PopID();
		ImGui::PopID();
		return;
	}

}