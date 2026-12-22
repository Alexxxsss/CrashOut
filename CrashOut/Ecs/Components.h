#pragma once
#include <DirectXMath.h>
#include <d3d11.h>
#include <box3d/box3d.h>
#include <memory>
#include <string>
#include <vector>
#include <cmath>
#include <map>
#include <cstddef>
#include <cstdint>
#include "Registry.h"
#include "Renderer/CameraBackground.h"
#include "Renderer/PostProcessSettings.h"
#include "Animation/Animation.h"
#include "Terrain/TerrainComponent.h"
#include "Particles/ParticleSystemComponent.h"
#include "UI/UIAsset.h"

namespace CrashOut { class AudioSystem; }

class Material;
class Model;

struct NameComponent
{
    std::string name = "Entity";
    bool active = true;
};

struct CameraComponent
{
    float fov = 50.0f; 
    float nearPlane = 0.01f;
    float farPlane = 100.0f;
    bool primary = false;
    CameraBackground backgroundMode = CameraBackground::Color;
    DirectX::XMFLOAT3 backgroundColor = { 0.1f, 0.2f, 0.4f };
    bool postFx = false;
    bool enabled = true;
};

// Attach to the same entity as a CameraComponent.
using PostProcessComponent = PostProcessSettings;

struct TransformComponent
{
    DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
    DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
    DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };

    // Euler helpers are local-space degrees (X=pitch, Y=yaw, Z=roll).
    // The quaternion remains the authoritative rotation for physics and rendering.
    void SetRotationDegrees(float x, float y, float z)
    {
        using namespace DirectX;
        XMStoreFloat4(&rotation, XMQuaternionNormalize(
            XMQuaternionRotationRollPitchYaw(
                XMConvertToRadians(x), XMConvertToRadians(y), XMConvertToRadians(z))));
    }

    void SetRotationDegrees(const DirectX::XMFLOAT3& degrees)
    {
        SetRotationDegrees(degrees.x, degrees.y, degrees.z);
    }

    DirectX::XMFLOAT3 GetRotationDegrees() const
    {
        using namespace DirectX;
        XMFLOAT4X4 m;
        XMStoreFloat4x4(&m, XMMatrixRotationQuaternion(
            XMQuaternionNormalize(XMLoadFloat4(&rotation))));
        const float cosPitch = std::hypot(m._31, m._33);
        const float pitch = std::atan2(-m._32, cosPitch);
        // At gimbal lock, choose roll=0 and recover the combined yaw.
        const float yaw = cosPitch > 1e-6f
            ? std::atan2(m._31, m._33) : std::atan2(-m._13, m._11);
        const float roll = cosPitch > 1e-6f ? std::atan2(m._12, m._22) : 0.0f;
        return { XMConvertToDegrees(pitch), XMConvertToDegrees(yaw), XMConvertToDegrees(roll) };
    }

    // Compose an incremental rotation around the object's local axes.
    void RotateDegrees(float x, float y, float z)
    {
        using namespace DirectX;
        auto delta = XMQuaternionRotationRollPitchYaw(
            XMConvertToRadians(x), XMConvertToRadians(y), XMConvertToRadians(z));
        XMStoreFloat4(&rotation, XMQuaternionNormalize(
            XMQuaternionMultiply(delta, XMLoadFloat4(&rotation))));
    }

    void RotateDegrees(const DirectX::XMFLOAT3& degrees)
    {
        RotateDegrees(degrees.x, degrees.y, degrees.z);
    }

    DirectX::XMMATRIX GetLocalMatrix() const
    {
        using namespace DirectX;
        XMMATRIX s = XMMatrixScaling(scale.x, scale.y, scale.z);
        XMMATRIX r = XMMatrixRotationQuaternion(XMLoadFloat4(&rotation));
        XMMATRIX t = XMMatrixTranslation(position.x, position.y, position.z);
        return s * r * t;
    }
};

struct AudioSourceComponent
{
    std::string assetPath; // Project-relative WAV file, e.g. Assets/Audio/Jump.wav.
    bool playOnAwake = true;
    bool loop = false;
    bool spatial3D = false;
    float volume = 1.0f;
    float pitch = 1.0f; // Playback-rate multiplier: 0.5 to 2.0.
    float pan = 0.0f;   // 2D only: -1 left, +1 right.
    float maxDistance = 25.0f; // 3D only: linear falloff to silence.
    bool enabled = true;

    // Commands are consumed by the scene audio system on its next update.
    void Play() { myCommand = Command::Play; }
    void Stop() { myCommand = Command::Stop; }
    void Pause() { myCommand = Command::Pause; }
    void Resume() { myCommand = Command::Resume; }
    bool IsPlaying() const { return myPlaying; }
    bool IsPaused() const { return myPaused; }

private:
    enum class Command { None, Play, Stop, Pause, Resume };
    Command myCommand = Command::None;
    bool mySeen = false;
    bool myPlaying = false;
    bool myPaused = false;
    friend class CrashOut::AudioSystem;
};

struct MeshComponent
{
    std::shared_ptr<Model> model = nullptr;
    bool castShadows = true; 
    std::string assetPath; 
    bool enabled = true;
};

// Serialized settings + independent runtime playback state.
struct AnimatorComponent
{
    std::string graphPath; // Empty = loop the model's first embedded animation.
    bool enabled = true;
    float speed = 1.0f;
    std::shared_ptr<const CrashOut::AnimationGraph> graph;
    CrashOut::AnimationPlayer player;
    std::weak_ptr<Model> posedModel;
    std::weak_ptr<const CrashOut::AnimationGraph> evaluatedGraph;
    std::string playbackError;

    void SetFloat(const std::string& name, float value) { player.SetFloat(name,value); }
    void SetBool(const std::string& name, bool value) { player.SetBool(name,value); }
    const std::string& CurrentState() const { return player.CurrentState(); }
};

struct PartMaterial
{
    std::string assetPath;
    std::shared_ptr<Material> material;
};

struct MaterialComponent
{
    std::shared_ptr<Material> material = nullptr;
    std::string texturePath; // Legacy texture-only scenes.
    std::string assetPath; // Whole-model fallback, including legacy scenes.
    std::map<size_t,PartMaterial> parts; // Independent overrides by model part index.
};

struct DirectionalLightComponent
{
    DirectX::XMFLOAT3 direction = { -0.4f, -1.0f, 0.3f };
    DirectX::XMFLOAT3 color = { 1.0f, 1.0f, 1.0f };
    float intensity = 1.0f;
    bool enabled = true;
    bool castsShadows = true;
    float shadowDistance = 0.f; // 0 uses renderer default (256 world units) 
};

struct PointLightComponent
{
    DirectX::XMFLOAT3 color = { 1.0f, 1.0f, 1.0f };
    float intensity = 2.0f;
    float range = 10.0f;
    bool enabled = true;
};

struct SpotLightComponent
{
    DirectX::XMFLOAT3 direction = { 0.0f, -1.0f, 0.0f };
    DirectX::XMFLOAT3 color = { 1.0f, 1.0f, 1.0f };
    float intensity = 3.0f;
    float range = 12.0f;
    float innerAngleDegrees = 18.0f; 
    float outerAngleDegrees = 30.0f; 
    bool enabled = true;
};

struct BoxColliderComponent
{
    DirectX::XMFLOAT3 halfExtents = { 0.5f, 0.5f, 0.5f };
    DirectX::XMFLOAT3 localOffset = { 0.0f, 0.0f, 0.0f };

    bool isStatic = false; 
    float friction = 0.3f;
    float restitution = 0.2f;
    float density = 1.0f;
    bool isSensor = false;
    bool enabled = true;

    b3BodyId bodyId = b3_nullBodyId;
    b3ShapeId shapeId = b3_nullShapeId;
    bool isInitialized = false;
};

// Collision geometry only. The physics system owns all runtime handles.
// On a hierarchy with a physics body, this becomes an extra shape on that body.
struct StandaloneBoxColliderComponent
{
    DirectX::XMFLOAT3 halfExtents = { 0.5f, 0.5f, 0.5f };
    DirectX::XMFLOAT3 localOffset = { 0.0f, 0.0f, 0.0f };
    bool isSensor = false;
    bool enabled = true;
};

// Sphere is a primary rigid body (static or dynamic), like BoxCollider.
// Mesh and terrain colliders are static, because Box3D concave geometry
// only supports static contacts. The physics system owns all runtime handles.
struct SphereColliderComponent
{
    float radius = 0.5f;
    DirectX::XMFLOAT3 localOffset{0,0,0};
    bool isStatic = false;
    float friction = 0.3f;
    float restitution = 0.2f;
    float density = 1.0f;
    bool isSensor = false;
    bool enabled = true;
};

enum class MeshColliderDetail { Low, Medium, High };
struct MeshColliderComponent
{
    MeshColliderDetail detail = MeshColliderDetail::Low;
    float friction = 0.3f;
    float restitution = 0.0f;
    bool enabled = true;
};

struct TerrainColliderComponent
{
    float friction = 0.6f;
    float restitution = 0.0f;
    bool enabled = true;
};

// Box footprint that flattens terrain beneath an object (e.g. a house) and
// smoothly lifts/lowers surrounding ground to meet its base.
struct TerrainObjectComponent
{
    DirectX::XMFLOAT3 halfExtents = { 2.0f, 1.0f, 2.0f };
    DirectX::XMFLOAT3 localOffset = { 0.0f, 0.0f, 0.0f };
    float blendRadius = 4.0f;
    float heightOffset = 0.0f;
    bool enabled = true;
    bool clearFoliage = true;
    bool applied = true;
};

enum class TerrainSplineMode : int
{
    River = 0,
    Road = 1,
    MountainRange = 2,
    LakeCircle = 3
};

// Editable Catmull-Rom spline that carves rivers, builds roads, or raises
// procedural mountain ranges on overlapping TerrainComponent entities.
struct TerrainSplineComponent
{
    TerrainSplineMode mode = TerrainSplineMode::Road;
    bool enabled = true;
    bool followTerrain = false;
    bool autoUpdateTerrain = false;
    bool applied = true;
    std::vector<DirectX::XMFLOAT3> points = {
        { 0.0f, 0.0f, 0.0f },
        { 12.0f, 0.0f, 8.0f },
        { 24.0f, 0.0f, 0.0f }
    };

    // Shared controls
    float width = 4.0f;
    float blendWidth = 4.0f;
    bool clearFoliage = true;

    // River settings
    float riverDepth = 3.0f;
    float riverBankSlope = 1.6f;
    float riverBedNoise = 0.25f;
    int riverPaintLayer = -1;

    // Road settings
    float roadHeightOffset = 0.05f;
    float roadFlatMargin = 1.5f;
    float roadBlendSteepness = 1.0f;
    int roadPaintLayer = -1;
    float roadFoliageMinDistance = 0.8f;
    float roadFoliageEdgeNoise = 1.5f;
    float roadFoliageFalloffDistance = 3.0f;

    // Generated Mountain Range settings
    float mountainHeight = 18.0f;
    float mountainRidgeSharpness = 1.4f;
    float mountainNoiseStrength = 0.45f;
    float mountainNoiseFrequency = 0.08f;
    int mountainPaintLayer = -1;
    uint32_t mountainSeed = 1337u;

    // Lake Circle settings (closed Catmull-Rom basin)
    float lakeDepth = 5.0f;
    float lakeBankSlope = 1.35f;
    float lakeBedNoise = 0.35f;
    float lakeCircleRadius = 14.0f;
    int lakePaintLayer = -1;

    // Optional built-in water surface generated for River & Lake Circle splines.
    bool createWater = false;
    float waterLevelOffset = -0.35f;
    CrashOut::TerrainWaterStyle waterStyle = CrashOut::TerrainWaterStyle::Stylized;
    std::string waterCustomShader;
    float waterWaveHeight = 0.10f;
    float waterWaveSpeed = 1.0f;
    float waterWaveScale = 0.35f;
    float waterOpacity = 0.86f;
    float waterFoamWidth = 1.2f;
    std::array<float, 3> waterShallowColor{ 0.18f, 0.72f, 0.78f };
    std::array<float, 3> waterDeepColor{ 0.04f, 0.22f, 0.42f };
    std::array<float, 3> waterFoamColor{ 0.94f, 0.97f, 1.0f };
};

// Displays an in-game FPS / frame-time UI overlay in the top-right corner.
struct InGameStatsComponent
{
    bool enabled = true;
    bool showFps = true;
    bool showFrameTime = false;
    bool showBackground = true;
    bool colorByPerformance = true;
    float fontScale = 1.0f;
    float marginX = 14.0f;
    float marginY = 12.0f;
    DirectX::XMFLOAT4 textColor = { 0.92f, 0.94f, 0.96f, 1.0f };
};

inline int PrimaryColliderCount(const Registry& registry, Entity id)
{
    return int(registry.HasComponent<BoxColliderComponent>(id)) +
        int(registry.HasComponent<SphereColliderComponent>(id)) +
        int(registry.HasComponent<MeshColliderComponent>(id)) +
        int(registry.HasComponent<TerrainColliderComponent>(id));
}

struct RelationshipComponent
{
    Entity parent = 0;
};

// Unity-style activeInHierarchy check: returns false if this entity or any
// ancestor has NameComponent::active == false.
inline bool IsEntityActive(const Registry& registry, Entity entity)
{
    Entity current = entity;
    int guard = 0;
    while (current != 0 && guard++ < 256)
    {
        if (const auto* name = registry.GetComponent<NameComponent>(current))
        {
            if (!name->active)
            {
                return false;
            }
        }
        const auto* rel = registry.GetComponent<RelationshipComponent>(current);
        current = rel ? rel->parent : 0;
    }
    return true;
}