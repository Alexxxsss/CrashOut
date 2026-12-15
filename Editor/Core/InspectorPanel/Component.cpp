#include "Component.h"
#include "TerrainEditor.h"
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include <EditorVector.h>
#include <string>
#include <iostream>
#include <random>
#include <CrashOut/Scene/SceneSerializer.h>
#include <CrashOut/Scene/Scene.h>
#include <tuple>
#include "Inspector.h"
#include "EditorScenePath.h"
#include "PropertyDrawer.h"
#include "AssetDragDrop.h"
#include "UI/UICanvas.h"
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
    bool changed = ImGui::DragFloat3("Rotation (deg)", &angles.x, 0.5f, 0, 0, "%.2f");
    bool finished = ImGui::IsItemDeactivatedAfterEdit() || (changed && !ImGui::IsItemActive());
    if (changed) t->SetRotationDegrees(angles);
    storage->SetBool(valid, true);
    storage->SetFloat(x, angles.x);
    storage->SetFloat(y, angles.y);
    storage->SetFloat(z, angles.z);
    storage->SetFloat(qx, t->rotation.x);
    storage->SetFloat(qy, t->rotation.y);
    storage->SetFloat(qz, t->rotation.z);
    storage->SetFloat(qw, t->rotation.w);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Local X (pitch), Y (yaw), Z (roll) in degrees");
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
    finished |= ImGui::Checkbox("Enabled", &p->enabled);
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
        break;
    }
    case Mode::Burst:
        restart |= dragInt("Particles per Burst", p->burstSize, 1, CrashOut::ParticleSettings::MaxCapacity);
        restart |= drag("Start Delay (s)", p->burstDelay, .05f, 0, 3600);
        break;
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

    ImGui::SeparatorText("Appearance");
    drag("Start Size", p->startSize, .01f, 0, 10000);
    drag("End Size", p->endSize, .01f, 0, 10000);
    color("Start Color", p->startColor);
    color("End Color", p->endColor);
    const bool rotationChanged = ImGui::Checkbox("Random Rotation", &p->randomRotation);
    restart |= rotationChanged;
    finished |= rotationChanged;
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
    bool changed=ImGui::Checkbox("Enabled",&ui->enabled);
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
    bool changed=ImGui::Checkbox("Enabled",&a->enabled);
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

bool DrawPostProcessSettings(PostProcessSettings& settings)
{
    auto* p = &settings;
    bool finished = ImGui::Checkbox("Enabled", &p->enabled);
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
        slider("Strength", p->volumetricLight, 0, 2);
        slider("Distance", p->volumetricDistance, 1, 500, true);
    });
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
    if (DrawPostProcessSettings(*p)) inspector.SaveInspector(scene,entity);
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
                ImGui::TextWrapped("Fastest: one simple box around the entire model, regardless of polygon count.");
                break;
            case MeshColliderDetail::Medium:
                ImGui::TextWrapped("One simplified convex hull with at most 26 support points. Concavities are filled; flat models use a thin box.");
                break;
            case MeshColliderDetail::High:
                ImGui::TextWrapped("Native triangle mesh with spatial acceleration. Best for detailed static level geometry.");
                break;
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

void Component::Update(Entity& entityId, CrashOut::Scene& scene, Inspector& aInspector)
{
    auto& registry = scene.GetRegistry();
    ImGui::PushID(static_cast<int>(entityId));
    ImGui::PushID(myComponentType.name());

    // The header is persistent in ImGui's storage, scoped by entity and type.
    // Keep its options accessible even while the properties are folded.
    const float available = ImGui::GetContentRegionAvail().x;
    const float rightEdge = ImGui::GetCursorPosX() + available;
    const float buttonWidth = ImGui::CalcTextSize("...").x + ImGui::GetStyle().FramePadding.x * 2.0f;
    const bool expanded = ImGui::CollapsingHeader(myComponentName.c_str(),
        ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_AllowOverlap);
    ImGui::OpenPopupOnItemClick("ComponentSettings", ImGuiPopupFlags_MouseButtonRight);
    if (available > buttonWidth * 2.0f)
    {
        ImGui::SameLine();
        ImGui::SetCursorPosX(rightEdge - buttonWidth);
        if (ImGui::SmallButton("...")) ImGui::OpenPopup("ComponentSettings");
    }

    bool removed = false;
    if (ImGui::BeginPopup("ComponentSettings"))
    {
        ImGui::TextUnformatted(myComponentName.c_str());
        const bool removable = myComponentType != typeid(NameComponent) &&
            myComponentType != typeid(TransformComponent) &&
            myComponentType != typeid(RelationshipComponent);
        if (ImGui::MenuItem("Remove Component", nullptr, false, removable) &&
            aInspector.SaveInspector(scene,entityId,myComponentType==typeid(TerrainComponent)))
        {
            removed = registry.RemoveComponent(entityId, myComponentType);
            if (removed) aInspector.SaveInspector(scene,entityId);
        }
        ImGui::EndPopup();
    }
    ImGui::PopID();
    ImGui::PopID();

    if (expanded && !removed)
    {
        DrawProperties(entityId, scene, aInspector);
        ImGui::Spacing();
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