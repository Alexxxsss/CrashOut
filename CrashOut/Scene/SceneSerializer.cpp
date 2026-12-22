#include "SceneSerializer.h"
#include "Core/AssetPack.h"
#include "Resources/ResourceManager.h"
#include "Renderer/Model.h"
#include "Core/ProjectSettings.h"
#include <External/nlohmann/json.hpp>
#include <windows.h>
#include <fstream>
#include <stdexcept>
#include <cmath>
#include <algorithm>
#include <limits>
#include <system_error>
#include "Scripting/ScriptComponent.h"
#include "Terrain/TerrainSerialization.h"
#include "Particles/ParticleTexturePath.h"
#include "UI/UICanvas.h"
#include <unordered_map>

namespace CrashOut
{
    namespace
    {
        using Json = nlohmann::json;
        using namespace DirectX;
        constexpr int Version = 1;




        void WriteTextFile(const std::string& data, const std::filesystem::path& path)
        {
            auto temp = path;

            temp += L".tmp";

            {
                std::ofstream file(
                    temp,
                    std::ios::binary | std::ios::trunc);

                if (!file)
                    throw std::runtime_error(
                        "Cannot open temporary file");

                file.write(data.data(), static_cast<std::streamsize>(data.size()));
                file.put('\n');
                file.close();

                if (!file)
                    throw std::runtime_error(
                        "Cannot write file");
            }

            if (!MoveFileExW(
                temp.c_str(),
                path.c_str(),
                MOVEFILE_REPLACE_EXISTING |
                MOVEFILE_WRITE_THROUGH))
            {
                throw std::system_error(
                    GetLastError(),
                    std::system_category(),
                    "Cannot replace file");
            }
        }

        void WriteJsonFile(const Json& root, const std::filesystem::path& path)
        {
            // Compact JSON is dramatically faster and smaller for large terrain maps/foliage.
            WriteTextFile(root.dump(), path);
        }








        void Require(bool condition, const char* message)
        {
            if (!condition) throw std::runtime_error(message);
        }

        float Number(const Json& j)
        {
            Require(j.is_number(), "Expected number");
            float value = j.get<float>();
            Require(std::isfinite(value), "Non-finite number");
            return value;
        }

        Json Write3(const XMFLOAT3& v)
        {
            Require(std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z),
                "Invalid vector");
            return Json::array({v.x, v.y, v.z});
        }

        Json Write4(const XMFLOAT4& v)
        {
            Require(std::isfinite(v.x) && std::isfinite(v.y) &&
                std::isfinite(v.z) && std::isfinite(v.w), "Invalid quaternion");
            return Json::array({v.x, v.y, v.z, v.w});
        }

        XMFLOAT3 Read3(const Json& j)
        {
            Require(j.is_array() && j.size() == 3, "Expected three-vector");
            return {Number(j[0]), Number(j[1]), Number(j[2])};
        }

        XMFLOAT4 Read4(const Json& j)
        {
            Require(j.is_array() && j.size() == 4, "Expected quaternion (x,y,z,w)");
            XMFLOAT4 q{Number(j[0]), Number(j[1]), Number(j[2]), Number(j[3])};
            auto v = XMLoadFloat4(&q);
            float lengthSq = XMVectorGetX(XMVector4LengthSq(v));
            Require(std::isfinite(lengthSq) && lengthSq > 1e-8f, "Invalid quaternion");
            XMStoreFloat4(&q, XMQuaternionNormalize(v));
            return q;
        }

        Entity ReadId(const Json& j)
        {
            Require(j.is_number_integer(), "Expected integer entity ID");
            if (!j.is_number_unsigned())
                Require(j.get<int64_t>() > 0, "Invalid entity ID");
            uint64_t id = j.get<uint64_t>();
            Require(id > 0 && id <= (std::numeric_limits<Entity>::max)(), "Invalid entity ID");
            return static_cast<Entity>(id);
        }

        void ValidateParticles(const ParticleSettings& p)
        {
            Require(p.IsValid(), "Invalid particle system settings");
            (void)ParticleTexturePath(p.texturePath);
        }

        Json EncodeParticles(const ParticleSettings& p)
        {
            ValidateParticles(p);
            auto vec = [](ParticleVec3 v) { return Json::array({v.x, v.y, v.z}); };
            auto color = [](ParticleColor c) { return Json::array({c.r, c.g, c.b, c.a}); };
            const char* mode = p.emissionMode == ParticleEmissionMode::Burst ? "burst" :
                p.emissionMode == ParticleEmissionMode::Pulsed ? "pulsed" : "continuous";
            const char* shape = p.spawnShape == ParticleSpawnShape::Square ? "square" :
                p.spawnShape == ParticleSpawnShape::Sphere ? "sphere" : "point";
            return {{"enabled", p.enabled}, {"play_on_awake", p.playOnAwake},
                {"emission_mode", mode}, {"loop", p.loop}, {"duration", p.duration},
                {"max_particles", p.maxParticles}, {"emission_rate", p.emissionRate},
                {"burst_count", p.burstCount}, {"burst_size", p.burstSize},
                {"burst_delay", p.burstDelay}, {"pulse_interval", p.pulseInterval},
                {"pulse_loop", p.pulseLoop}, {"pulse_count", p.pulseCount},
                {"spawn_shape", shape}, {"spawn_box_extents", vec(p.spawnBoxExtents)},
                {"spawn_radius", p.spawnRadius}, {"spawn_on_surface", p.spawnOnSurface},
                {"lifetime", p.lifetime},
                {"start_velocity", vec(p.startVelocity)}, {"velocity_spread", p.velocitySpread},
                {"acceleration", vec(p.acceleration)}, {"start_size", p.startSize},
                {"end_size", p.endSize}, {"size_multiplier", p.sizeMultiplier},
                {"size_scale_x", p.sizeScaleX}, {"size_scale_y", p.sizeScaleY},
                {"size_curve", static_cast<int>(p.sizeCurve)},
                {"random_size", p.randomSize},
                {"random_size_min", p.randomSizeMin},
                {"random_size_max", p.randomSizeMax},
                {"start_color", color(p.startColor)},
                {"end_color", color(p.endColor)}, {"random_rotation", p.randomRotation},
                {"start_rotation", p.startRotation},
                {"random_rotation_min", p.randomRotationMin},
                {"random_rotation_max", p.randomRotationMax},
                {"rotation_speed", p.rotationSpeed},
                {"rotation_speed_random", p.rotationSpeedRandom},
                {"additive", p.additive}, {"texture_path", p.texturePath}};
        }

        ParticleSystemComponent DecodeParticles(const Json& j)
        {
            Require(j.is_object(), "Expected particle settings object");
            ParticleSystemComponent p;
            auto number = [&](const char* key, float& value) {
                if (j.contains(key)) value = Number(j.at(key));
            };
            auto integer = [&](const char* key, int& value) {
                if (!j.contains(key)) return;
                const auto& n = j.at(key);
                Require(n.is_number_integer() && n >= 0 && n <= ParticleSettings::MaxCapacity,
                    "Invalid particle count");
                value = n.get<int>();
            };
            auto vec = [&](const char* key, ParticleVec3& v) {
                if (!j.contains(key)) return;
                const auto x = Read3(j.at(key));
                v = {x.x, x.y, x.z};
            };
            auto color = [&](const char* key, ParticleColor& c) {
                if (!j.contains(key)) return;
                const auto& x = j.at(key);
                Require(x.is_array() && x.size() == 4, "Expected RGBA particle color");
                c = {Number(x[0]), Number(x[1]), Number(x[2]), Number(x[3])};
            };
            p.enabled = j.value("enabled", p.enabled);
            p.playOnAwake = j.value("play_on_awake", p.playOnAwake);
            // Old particle components are continuous, including old rate=0
            // start-burst effects, so no existing scene changes its behavior.
            const auto mode = j.value("emission_mode", std::string("continuous"));
            if (mode == "continuous") p.emissionMode = ParticleEmissionMode::Continuous;
            else if (mode == "burst") p.emissionMode = ParticleEmissionMode::Burst;
            else if (mode == "pulsed") p.emissionMode = ParticleEmissionMode::Pulsed;
            else throw std::runtime_error("Invalid particle emission mode");
            p.loop = j.value("loop", p.loop);
            number("duration", p.duration);
            integer("max_particles", p.maxParticles);
            number("emission_rate", p.emissionRate);
            integer("burst_count", p.burstCount);
            integer("burst_size", p.burstSize);
            number("burst_delay", p.burstDelay);
            number("pulse_interval", p.pulseInterval);
            p.pulseLoop = j.value("pulse_loop", p.pulseLoop);
            integer("pulse_count", p.pulseCount);
            if (j.contains("spawn_shape"))
            {
                const auto shape = j.at("spawn_shape").get<std::string>();
                if (shape == "point") p.spawnShape = ParticleSpawnShape::Point;
                else if (shape == "square") p.spawnShape = ParticleSpawnShape::Square;
                else if (shape == "sphere") p.spawnShape = ParticleSpawnShape::Sphere;
                else throw std::runtime_error("Invalid particle spawn shape");
            }
            vec("spawn_box_extents", p.spawnBoxExtents);
            number("spawn_radius", p.spawnRadius);
            p.spawnOnSurface = j.value("spawn_on_surface", p.spawnOnSurface);
            number("lifetime", p.lifetime);
            vec("start_velocity", p.startVelocity);
            number("velocity_spread", p.velocitySpread);
            vec("acceleration", p.acceleration);
            number("start_size", p.startSize);
            number("end_size", p.endSize);
            number("size_multiplier", p.sizeMultiplier);
            number("size_scale_x", p.sizeScaleX);
            number("size_scale_y", p.sizeScaleY);
            if (j.contains("size_curve"))
            {
                const int c = std::clamp(j.at("size_curve").get<int>(), 0, 5);
                p.sizeCurve = static_cast<ParticleSizeCurve>(c);
            }
            p.randomSize = j.value("random_size", p.randomSize);
            number("random_size_min", p.randomSizeMin);
            number("random_size_max", p.randomSizeMax);
            color("start_color", p.startColor);
            color("end_color", p.endColor);
            p.randomRotation = j.value("random_rotation", p.randomRotation);
            number("start_rotation", p.startRotation);
            number("random_rotation_min", p.randomRotationMin);
            number("random_rotation_max", p.randomRotationMax);
            number("rotation_speed", p.rotationSpeed);
            number("rotation_speed_random", p.rotationSpeedRandom);
            p.additive = j.value("additive", p.additive);
            p.texturePath = j.value("texture_path", p.texturePath);
            ValidateParticles(p);
            return p;
        }

        void ValidateAudioSource(const AudioSourceComponent& a)
        {
            Require(std::isfinite(a.volume) && a.volume >= 0 && a.volume <= 1 &&
                std::isfinite(a.pitch) && a.pitch >= 0.5f && a.pitch <= 2 &&
                std::isfinite(a.pan) && a.pan >= -1 && a.pan <= 1 &&
                std::isfinite(a.maxDistance) && a.maxDistance >= 0.01f && a.maxDistance <= 100000.0f,
                "Invalid audio source settings");
        }

        void ValidateCamera(const CameraComponent& c)
        {
            Require(std::isfinite(c.fov) && c.fov > 0 && c.fov < 180 &&
                std::isfinite(c.nearPlane) && std::isfinite(c.farPlane) &&
                c.nearPlane > 0 && c.farPlane > c.nearPlane, "Invalid camera lens");
            Require(c.backgroundMode == CameraBackground::Color || c.backgroundMode == CameraBackground::Skybox,
                "Invalid camera background mode");
            auto validColor = [](float v) { return std::isfinite(v) && v >= 0 && v <= 1; };
            Require(validColor(c.backgroundColor.x) && validColor(c.backgroundColor.y) && validColor(c.backgroundColor.z),
                "Invalid camera background color");
        }

        void ValidatePostProcess(const PostProcessSettings& p)
        {
            auto range = [](float v, float lo, float hi) { return std::isfinite(v) && v >= lo && v <= hi; };
            Require(range(p.exposure, -8.0f, 8.0f), "Invalid post process exposure");
            Require(range(p.contrast, 0.0f, 2.0f), "Invalid post process contrast");
            Require(range(p.saturation, 0.0f, 2.0f), "Invalid post process saturation");
            Require(range(p.temperature, -1.0f, 1.0f), "Invalid post process temperature");
            Require(range(p.bloom, 0.0f, 3.0f), "Invalid post process bloom");
            Require(range(p.bloomThreshold, 0.0f, 10.0f), "Invalid post process bloom_threshold");
            Require(range(p.ambientOcclusion, 0.0f, 2.0f), "Invalid post process ambient_occlusion");
            Require(range(p.aoRadius, 0.05f, 5.0f), "Invalid post process ao_radius");
            Require(range(p.volumetricLight, 0.0f, 2.0f), "Invalid post process volumetric_light");
            Require(range(p.volumetricDistance, 1.0f, 500.0f), "Invalid post process volumetric_distance");
            Require(p.volumetricQuality >= 0 && p.volumetricQuality <= 2, "Invalid post process volumetric_quality");
            Require(range(p.depthOfField, 0.0f, 1.0f), "Invalid post process depth_of_field");
            Require(range(p.focusDistance, 0.05f, 500.0f), "Invalid post process focus_distance");
            Require(range(p.focusRange, 0.05f, 500.0f), "Invalid post process focus_range");
            Require(range(p.motionBlur, 0.0f, 1.0f), "Invalid post process motion_blur");
            Require(range(p.vignette, 0.0f, 1.0f), "Invalid post process vignette");
            Require(range(p.sharpening, 0.0f, 1.0f), "Invalid post process sharpening");
            Require(p.artStyle >= 0 && p.artStyle <= 7, "Invalid post process art_style");
            Require(range(p.artStyleStrength, 0.0f, 1.0f), "Invalid post process art_style_strength");
            Require(range(p.artStyleParameter, 0.0f, 1.0f), "Invalid post process art_style_parameter");
            Require(range(p.artStyleBands, 2.0f, 12.0f), "Invalid post process art_style_bands");
            Require(p.artStyleAccent >= 0 && p.artStyleAccent <= 7, "Invalid post process art_style_accent");
            Require(range(p.lensFlare, 0.0f, 3.0f), "Invalid post process lens_flare");
            Require(range(p.lensFlareThreshold, 0.05f, 10.0f), "Invalid post process lens_flare_threshold");
            Require(range(p.lensDirt, 0.0f, 2.0f), "Invalid post process lens_dirt");
            Require(range(p.rainDrops, 0.0f, 1.0f), "Invalid post process rain_drops");
            Require(range(p.rainDropsSpeed, -4.0f, 4.0f), "Invalid post process rain_drops_speed");
            Require(range(p.rainDropsSize, 0.25f, 3.0f), "Invalid post process rain_drops_size");
            Require(range(p.rainDropsRandomness, 0.0f, 1.0f), "Invalid post process rain_drops_randomness");
            Require(range(p.rainDropsDensity, 0.1f, 2.5f), "Invalid post process rain_drops_density");
            Require(range(p.chromaticAberration, 0.0f, 1.0f), "Invalid post process chromatic_aberration");
            Require(range(p.lensDistortion, -0.5f, 0.5f), "Invalid post process lens_distortion");
            Require(range(p.filmGrain, 0.0f, 1.0f), "Invalid post process film_grain");
            Require(range(p.heatHaze, 0.0f, 1.0f), "Invalid post process heat_haze");
        }

        Json EncodePostProcess(const PostProcessSettings& p)
        {
            ValidatePostProcess(p);
            return {{"enabled", p.enabled},
                {"fxaa", p.fxaa},
                {"auto_exposure", p.autoExposure},
                {"color_grading_enabled", p.colorGradingEnabled},
                {"bloom_enabled", p.bloomEnabled},
                {"ambient_occlusion_enabled", p.ambientOcclusionEnabled},
                {"volumetric_light_enabled", p.volumetricLightEnabled},
                {"depth_of_field_enabled", p.depthOfFieldEnabled},
                {"motion_blur_enabled", p.motionBlurEnabled},
                {"vignette_enabled", p.vignetteEnabled},
                {"sharpening_enabled", p.sharpeningEnabled},
                {"exposure", p.exposure},
                {"contrast", p.contrast},
                {"saturation", p.saturation},
                {"temperature", p.temperature},
                {"bloom", p.bloom},
                {"bloom_threshold", p.bloomThreshold},
                {"ambient_occlusion", p.ambientOcclusion},
                {"ao_radius", p.aoRadius},
                {"volumetric_light", p.volumetricLight},
                {"volumetric_distance", p.volumetricDistance},
                {"volumetric_quality", p.volumetricQuality},
                {"depth_of_field", p.depthOfField},
                {"focus_distance", p.focusDistance},
                {"focus_range", p.focusRange},
                {"motion_blur", p.motionBlur},
                {"vignette", p.vignette},
                {"sharpening", p.sharpening},
                {"art_style_enabled", p.artStyleEnabled},
                {"art_style", p.artStyle},
                {"art_style_strength", p.artStyleStrength},
                {"art_style_parameter", p.artStyleParameter},
                {"art_style_bands", p.artStyleBands},
                {"art_style_accent", p.artStyleAccent},
                {"art_style_outlines", p.artStyleOutlines},
                {"lens_flare_enabled", p.lensFlareEnabled},
                {"lens_flare", p.lensFlare},
                {"lens_flare_threshold", p.lensFlareThreshold},
                {"lens_dirt_enabled", p.lensDirtEnabled},
                {"lens_dirt", p.lensDirt},
                {"rain_drops_enabled", p.rainDropsEnabled},
                {"rain_drops", p.rainDrops},
                {"rain_drops_speed", p.rainDropsSpeed},
                {"rain_drops_size", p.rainDropsSize},
                {"rain_drops_randomness", p.rainDropsRandomness},
                {"rain_drops_density", p.rainDropsDensity},
                {"chromatic_aberration_enabled", p.chromaticAberrationEnabled},
                {"chromatic_aberration", p.chromaticAberration},
                {"lens_distortion", p.lensDistortion},
                {"film_grain_enabled", p.filmGrainEnabled},
                {"film_grain", p.filmGrain},
                {"heat_haze_enabled", p.heatHazeEnabled},
                {"heat_haze", p.heatHaze}};
        }

        PostProcessComponent DecodePostProcess(const Json& j)
        {
            Require(j.is_object(), "Invalid post process component");
            PostProcessComponent p;
            p.enabled = j.value("enabled", p.enabled);
            p.fxaa = j.value("fxaa", p.fxaa);
            p.autoExposure = j.value("auto_exposure", p.autoExposure);
            if (j.contains("exposure")) p.exposure = Number(j.at("exposure"));
            if (j.contains("contrast")) p.contrast = Number(j.at("contrast"));
            if (j.contains("saturation")) p.saturation = Number(j.at("saturation"));
            if (j.contains("temperature")) p.temperature = Number(j.at("temperature"));
            if (j.contains("bloom")) p.bloom = Number(j.at("bloom"));
            if (j.contains("bloom_threshold")) p.bloomThreshold = Number(j.at("bloom_threshold"));
            if (j.contains("ambient_occlusion")) p.ambientOcclusion = Number(j.at("ambient_occlusion"));
            if (j.contains("ao_radius")) p.aoRadius = Number(j.at("ao_radius"));
            if (j.contains("volumetric_light")) p.volumetricLight = Number(j.at("volumetric_light"));
            if (j.contains("volumetric_distance")) p.volumetricDistance = Number(j.at("volumetric_distance"));
            if (j.contains("volumetric_quality")) p.volumetricQuality = std::clamp(j.at("volumetric_quality").get<int>(), 0, 2);
            if (j.contains("depth_of_field")) p.depthOfField = Number(j.at("depth_of_field"));
            if (j.contains("focus_distance")) p.focusDistance = Number(j.at("focus_distance"));
            if (j.contains("focus_range")) p.focusRange = Number(j.at("focus_range"));
            if (j.contains("motion_blur")) p.motionBlur = Number(j.at("motion_blur"));
            if (j.contains("vignette")) p.vignette = Number(j.at("vignette"));
            if (j.contains("sharpening")) p.sharpening = Number(j.at("sharpening"));
            // Older profiles had no effect flags: a positive stored strength
            // meant enabled, so preserve their appearance on load. New profiles
            // keep their own independently saved enable state.
            p.colorGradingEnabled = j.value("color_grading_enabled", p.colorGradingEnabled);
            p.bloomEnabled = j.value("bloom_enabled", j.contains("bloom") ? p.bloom > 0.0f : p.bloomEnabled);
            p.ambientOcclusionEnabled = j.value("ambient_occlusion_enabled", j.contains("ambient_occlusion") ? p.ambientOcclusion > 0.0f : p.ambientOcclusionEnabled);
            p.volumetricLightEnabled = j.value("volumetric_light_enabled", j.contains("volumetric_light") ? p.volumetricLight > 0.0f : p.volumetricLightEnabled);
            p.depthOfFieldEnabled = j.value("depth_of_field_enabled", j.contains("depth_of_field") ? p.depthOfField > 0.0f : p.depthOfFieldEnabled);
            p.motionBlurEnabled = j.value("motion_blur_enabled", j.contains("motion_blur") ? p.motionBlur > 0.0f : p.motionBlurEnabled);
            p.vignetteEnabled = j.value("vignette_enabled", j.contains("vignette") ? p.vignette > 0.0f : p.vignetteEnabled);
            p.sharpeningEnabled = j.value("sharpening_enabled", j.contains("sharpening") ? p.sharpening > 0.0f : p.sharpeningEnabled);
            p.artStyleEnabled = j.value("art_style_enabled", p.artStyleEnabled);
            if (j.contains("art_style")) p.artStyle = std::clamp(j.at("art_style").get<int>(), 0, 7);
            if (j.contains("art_style_strength")) p.artStyleStrength = Number(j.at("art_style_strength"));
            if (j.contains("art_style_parameter")) p.artStyleParameter = Number(j.at("art_style_parameter"));
            if (j.contains("art_style_bands")) p.artStyleBands = Number(j.at("art_style_bands"));
            if (j.contains("art_style_accent"))
            {
                p.artStyleAccent = std::clamp(j.at("art_style_accent").get<int>(), 0, 7);
            }
            else if (j.value("art_style_keep_red", false))
            {
                p.artStyleAccent = 1;
            }
            p.artStyleOutlines = j.value("art_style_outlines", p.artStyleOutlines);
            p.lensFlareEnabled = j.value("lens_flare_enabled", p.lensFlareEnabled);
            if (j.contains("lens_flare")) p.lensFlare = Number(j.at("lens_flare"));
            if (j.contains("lens_flare_threshold")) p.lensFlareThreshold = Number(j.at("lens_flare_threshold"));
            p.lensDirtEnabled = j.value("lens_dirt_enabled", p.lensDirtEnabled);
            if (j.contains("lens_dirt")) p.lensDirt = Number(j.at("lens_dirt"));
            p.rainDropsEnabled = j.value("rain_drops_enabled", p.rainDropsEnabled);
            if (j.contains("rain_drops")) p.rainDrops = Number(j.at("rain_drops"));
            if (j.contains("rain_drops_speed")) p.rainDropsSpeed = Number(j.at("rain_drops_speed"));
            if (j.contains("rain_drops_size")) p.rainDropsSize = Number(j.at("rain_drops_size"));
            if (j.contains("rain_drops_randomness")) p.rainDropsRandomness = Number(j.at("rain_drops_randomness"));
            if (j.contains("rain_drops_density")) p.rainDropsDensity = Number(j.at("rain_drops_density"));
            p.chromaticAberrationEnabled = j.value("chromatic_aberration_enabled", p.chromaticAberrationEnabled);
            if (j.contains("chromatic_aberration")) p.chromaticAberration = Number(j.at("chromatic_aberration"));
            if (j.contains("lens_distortion")) p.lensDistortion = Number(j.at("lens_distortion"));
            p.filmGrainEnabled = j.value("film_grain_enabled", p.filmGrainEnabled);
            if (j.contains("film_grain")) p.filmGrain = Number(j.at("film_grain"));
            p.heatHazeEnabled = j.value("heat_haze_enabled", p.heatHazeEnabled);
            if (j.contains("heat_haze")) p.heatHaze = Number(j.at("heat_haze"));
            ValidatePostProcess(p);
            return p;
        }

        void ValidateCollider(const BoxColliderComponent& c, const TransformComponent& t)
        {
            auto positive = [](float v) { return std::isfinite(v) && v > 0; };
            Require(positive(c.halfExtents.x) && positive(c.halfExtents.y) &&
                positive(c.halfExtents.z) &&
                positive(c.halfExtents.x * std::abs(t.scale.x)) &&
                positive(c.halfExtents.y * std::abs(t.scale.y)) &&
                positive(c.halfExtents.z * std::abs(t.scale.z)), "Invalid collider size");
            Require(std::isfinite(c.friction) && c.friction >= 0 &&
                std::isfinite(c.restitution) && c.restitution >= 0 && c.restitution <= 1 &&
                std::isfinite(c.density) && c.density >= 0 && (c.isStatic || c.density > 0),
                "Invalid collider material");
        }

        void ValidateStandaloneCollider(const StandaloneBoxColliderComponent& c)
        {
            auto positive = [](float v) { return std::isfinite(v) && v > 0; };
            Require(positive(c.halfExtents.x) && positive(c.halfExtents.y) &&
                positive(c.halfExtents.z), "Invalid standalone collider size");
        }

        void ValidateColliderSurface(float friction,float restitution)
        {
            Require(std::isfinite(friction) && friction>=0 &&
                std::isfinite(restitution) && restitution>=0 && restitution<=1,
                "Invalid collider friction or restitution");
        }
        void ValidatePrimaryScale(const TransformComponent& t,bool positiveOnly=false)
        {
            for(float v:{t.scale.x,t.scale.y,t.scale.z})
                Require(std::isfinite(v) && (positiveOnly?v>0:v!=0),"Invalid collider transform scale");
        }
        void ValidateSphere(const SphereColliderComponent& c,const TransformComponent& t)
        {
            ValidateColliderSurface(c.friction,c.restitution);
            ValidatePrimaryScale(t);
            Require(std::isfinite(c.radius) && c.radius>0 &&
                std::isfinite(c.radius*(std::max)({std::abs(t.scale.x),std::abs(t.scale.y),std::abs(t.scale.z)})),
                "Invalid sphere radius");
            Require(std::isfinite(c.density) && c.density>=0 && (c.isStatic || c.density>0),"Invalid sphere density");
            Require(std::isfinite(c.localOffset.x*t.scale.x) && std::isfinite(c.localOffset.y*t.scale.y) &&
                std::isfinite(c.localOffset.z*t.scale.z),"Invalid sphere offset");
        }
        const char* MeshDetailName(MeshColliderDetail detail)
        {
            switch(detail)
            {
            case MeshColliderDetail::Low:
            {
                return "low";
            }
            case MeshColliderDetail::Medium:
            {
                return "medium";
            }
            case MeshColliderDetail::High:
            {
                return "high";
            }
            }
            throw std::runtime_error("Invalid mesh collider detail");
        }
        MeshColliderDetail ReadMeshDetail(const std::string& value)
        {
            if(value=="low") return MeshColliderDetail::Low;
            if(value=="medium") return MeshColliderDetail::Medium;
            if(value=="high") return MeshColliderDetail::High;
            throw std::runtime_error("Invalid mesh collider detail");
        }

        Json Encode(const Scene& scene, const std::vector<Entity>* selection = nullptr)
        {
            const auto& registry = scene.GetRegistry();
            Json entities = Json::array();
            int primaryCount = 0;
            const auto entityIds = selection ? *selection : scene.GetEntities();
            for (Entity id : entityIds)
            {
                auto* name = registry.GetComponent<NameComponent>(id);
                auto* t = registry.GetComponent<TransformComponent>(id);
                Require(name && t, "Scene entities require Name and Transform");
                Json c = Json::object();
                auto q = Write4(t->rotation);
                (void)Read4(q); // Reject invalid quaternions before saving.
                c["Transform"] = {{"position", Write3(t->position)},
                    {"rotation", q}, {"scale", Write3(t->scale)}};

                if (auto* terrain = registry.GetComponent<TerrainComponent>(id))
                    c["Terrain"] = EncodeTerrain(*terrain, true);
                if (auto* m = registry.GetComponent<MeshComponent>(id))
                {
                    Require(bool(m->model) == !m->assetPath.empty(), "Mesh/path mismatch; use SetMesh");
                    c["Mesh"] = {{"asset_path", m->assetPath}, {"cast_shadows", m->castShadows}, {"enabled", m->enabled}};
                }
                if (auto* ui = registry.GetComponent<UICanvasComponent>(id))
                    c["UICanvas"] = {{"asset_path",ui->assetPath},{"enabled",ui->enabled},{"sort_order",ui->sortOrder}};
                if (auto* a = registry.GetComponent<AnimatorComponent>(id))
                {
                    Require(std::isfinite(a->speed) && a->speed>=0, "Invalid animator speed");
                    c["Animator"] = {{"graph_path", a->graphPath}, {"enabled",a->enabled}, {"speed",a->speed}};
                }
                if (auto* m = registry.GetComponent<MaterialComponent>(id))
                {
                    Require(bool(m->material) == (!m->assetPath.empty() || !m->texturePath.empty()), "Material/path mismatch");
                    c["Material"] = m->assetPath.empty() ? Json{{"texture_path", m->texturePath}} : Json{{"asset_path",m->assetPath}};
                    if(!m->parts.empty())
                    {
                        auto* mesh=registry.GetComponent<MeshComponent>(id);
                        Require(mesh && mesh->model,"Part materials require a model");
                        auto parts=Json::array();
                        for(const auto& [index,slot]:m->parts)
                        {
                            Require(index<mesh->model->GetParts().size() && slot.material && !slot.assetPath.empty(),"Invalid part material");
                            parts.push_back({{"part",index},{"asset_path",slot.assetPath}});
                        }
                        c["Material"]["parts"]=std::move(parts);
                    }
                }
                if (auto* a = registry.GetComponent<CameraComponent>(id))
                {
                    ValidateCamera(*a);
                    primaryCount += a->primary ? 1 : 0;
                    c["Camera"] = {{"fov", a->fov}, {"near_plane", a->nearPlane},
                        {"far_plane", a->farPlane}, {"is_primary", a->primary}, {"post_fx", a->postFx},
                        {"enabled", a->enabled},
                        {"background_mode", a->backgroundMode == CameraBackground::Skybox ? "skybox" : "color"},
                        {"background_color", Write3(a->backgroundColor)}};
                }
                if (auto* p = registry.GetComponent<PostProcessComponent>(id))
                    c["PostProcess"] = EncodePostProcess(*p);
                const int primaryColliders=PrimaryColliderCount(registry,id);
                Require(primaryColliders<=1,"Only one primary collider per entity");
                Require(primaryColliders==0 || scene.GetParent(id)==0,"Parented primary colliders are not supported");
                if (auto* b = registry.GetComponent<SphereColliderComponent>(id))
                {
                    ValidateSphere(*b,*t);
                    c["SphereCollider"]={{"radius",b->radius},{"local_offset",Write3(b->localOffset)},
                        {"is_static",b->isStatic},{"friction",b->friction},{"restitution",b->restitution},
                        {"density",b->density},{"is_sensor",b->isSensor},{"enabled",b->enabled}};
                }
                if (auto* b = registry.GetComponent<MeshColliderComponent>(id))
                {
                    ValidatePrimaryScale(*t);
                    ValidateColliderSurface(b->friction,b->restitution);
                    c["MeshCollider"]={{"detail",MeshDetailName(b->detail)},{"friction",b->friction},{"restitution",b->restitution},{"enabled",b->enabled}};
                }
                if (auto* b = registry.GetComponent<TerrainColliderComponent>(id))
                {
                    ValidatePrimaryScale(*t,true);
                    ValidateColliderSurface(b->friction,b->restitution);
                    c["TerrainCollider"]={{"friction",b->friction},{"restitution",b->restitution},{"enabled",b->enabled}};
                }
                if (auto* o = registry.GetComponent<TerrainObjectComponent>(id))
                {
                    c["TerrainObject"]={
                        {"halfExtents",Write3(o->halfExtents)},
                        {"localOffset",Write3(o->localOffset)},
                        {"blendRadius",o->blendRadius},
                        {"heightOffset",o->heightOffset},
                        {"enabled",o->enabled},
                        {"clearFoliage",o->clearFoliage},
                        {"applied",o->applied}
                    };
                }
                if (auto* sp = registry.GetComponent<TerrainSplineComponent>(id))
                {
                    nlohmann::json pts = nlohmann::json::array();
                    for (const auto& pt : sp->points)
                    {
                        pts.push_back(Write3(pt));
                    }
                    c["TerrainSpline"] = {
                        {"mode", static_cast<int>(sp->mode)},
                        {"enabled", sp->enabled},
                        {"followTerrain", sp->followTerrain},
                        {"autoUpdateTerrain", sp->autoUpdateTerrain},
                        {"applied", sp->applied},
                        {"points", std::move(pts)},
                        {"width", sp->width},
                        {"blendWidth", sp->blendWidth},
                        {"clearFoliage", sp->clearFoliage},
                        {"riverDepth", sp->riverDepth},
                        {"riverBankSlope", sp->riverBankSlope},
                        {"riverBedNoise", sp->riverBedNoise},
                        {"riverPaintLayer", sp->riverPaintLayer},
                        {"roadHeightOffset", sp->roadHeightOffset},
                        {"roadFlatMargin", sp->roadFlatMargin},
                        {"roadBlendSteepness", sp->roadBlendSteepness},
                        {"roadPaintLayer", sp->roadPaintLayer},
                        {"roadFoliageMinDistance", sp->roadFoliageMinDistance},
                        {"roadFoliageEdgeNoise", sp->roadFoliageEdgeNoise},
                        {"roadFoliageFalloffDistance", sp->roadFoliageFalloffDistance},
                        {"mountainHeight", sp->mountainHeight},
                        {"mountainRidgeSharpness", sp->mountainRidgeSharpness},
                        {"mountainNoiseStrength", sp->mountainNoiseStrength},
                        {"mountainNoiseFrequency", sp->mountainNoiseFrequency},
                        {"mountainPaintLayer", sp->mountainPaintLayer},
                        {"mountainSeed", sp->mountainSeed},
                        {"lakeDepth", sp->lakeDepth},
                        {"lakeBankSlope", sp->lakeBankSlope},
                        {"lakeBedNoise", sp->lakeBedNoise},
                        {"lakeCircleRadius", sp->lakeCircleRadius},
                        {"lakePaintLayer", sp->lakePaintLayer},
                        {"createWater", sp->createWater},
                        {"waterLevelOffset", sp->waterLevelOffset},
                        {"waterStyle", static_cast<int>(sp->waterStyle)},
                        {"waterCustomShader", sp->waterCustomShader},
                        {"waterWaveHeight", sp->waterWaveHeight},
                        {"waterWaveSpeed", sp->waterWaveSpeed},
                        {"waterWaveScale", sp->waterWaveScale},
                        {"waterOpacity", sp->waterOpacity},
                        {"waterFoamWidth", sp->waterFoamWidth},
                        {"waterShallowColor", Write3({ sp->waterShallowColor[0], sp->waterShallowColor[1], sp->waterShallowColor[2] })},
                        {"waterDeepColor", Write3({ sp->waterDeepColor[0], sp->waterDeepColor[1], sp->waterDeepColor[2] })},
                        {"waterFoamColor", Write3({ sp->waterFoamColor[0], sp->waterFoamColor[1], sp->waterFoamColor[2] })}
                    };
                }
                if (auto* st = registry.GetComponent<InGameStatsComponent>(id))
                {
                    c["InGameStats"] = {
                        {"enabled", st->enabled},
                        {"showFps", st->showFps},
                        {"showFrameTime", st->showFrameTime},
                        {"showBackground", st->showBackground},
                        {"colorByPerformance", st->colorByPerformance},
                        {"fontScale", st->fontScale},
                        {"marginX", st->marginX},
                        {"marginY", st->marginY},
                        {"textColor", Write4(st->textColor)}
                    };
                }
                if (auto* b = registry.GetComponent<BoxColliderComponent>(id))
                {
                    Require(
                        scene.GetParent(id) == 0,
                        "Parented colliders are not supported");

                    ValidateCollider(*b, *t);
                    c["BoxCollider"] = {{"half_extents", Write3(b->halfExtents)},
                        {"local_offset", Write3(b->localOffset)}, {"is_static", b->isStatic},
                        {"friction", b->friction}, {"restitution", b->restitution},
                        {"density", b->density}, {"is_sensor", b->isSensor}, {"enabled", b->enabled}};
                }
                if (auto* b = registry.GetComponent<StandaloneBoxColliderComponent>(id))
                {
                    ValidateStandaloneCollider(*b);
                    c["StandaloneBoxCollider"] = {{"half_extents", Write3(b->halfExtents)},
                        {"local_offset", Write3(b->localOffset)}, {"is_sensor", b->isSensor},
                        {"enabled", b->enabled}};
                }
                if (auto* l = registry.GetComponent<DirectionalLightComponent>(id))
                    c["DirectionalLight"] = {{"direction", Write3(l->direction)},
                        {"color", Write3(l->color)}, {"intensity", Number(l->intensity)},
                        {"enabled", l->enabled}, {"casts_shadows", l->castsShadows},
                        {"shadow_distance", Number(l->shadowDistance)}};
                if (auto* l = registry.GetComponent<PointLightComponent>(id))
                    c["PointLight"] = {{"color", Write3(l->color)},
                        {"intensity", Number(l->intensity)}, {"range", Number(l->range)}, {"enabled", l->enabled}};
                if (auto* l = registry.GetComponent<SpotLightComponent>(id))
                    c["SpotLight"] = {{"direction", Write3(l->direction)}, {"color", Write3(l->color)},
                        {"intensity", Number(l->intensity)}, {"range", Number(l->range)},
                        {"inner_angle", Number(l->innerAngleDegrees)}, {"outer_angle", Number(l->outerAngleDegrees)},
                        {"enabled", l->enabled}};
                if (auto* p = registry.GetComponent<ParticleSystemComponent>(id))
                    c["ParticleSystem"] = EncodeParticles(*p);
                if (auto* a = registry.GetComponent<AudioSourceComponent>(id))
                {
                    ValidateAudioSource(*a);
                    c["AudioSource"] = {{"asset_path", a->assetPath},
                        {"play_on_awake", a->playOnAwake}, {"loop", a->loop},
                        {"spatial_3d", a->spatial3D}, {"volume", a->volume},
                        {"pitch", a->pitch}, {"pan", a->pan}, {"max_distance", a->maxDistance},
                        {"enabled", a->enabled}};
                }
                if (auto* scripts = registry.GetComponent<ScriptComponent>(id))
                {
                    c["Scripts"] = Json::array();

                    for (const auto& entry : scripts->scripts)
                    {
                        Require(!entry.type.empty(), "Empty script type");

                        Require(
                            entry.properties.is_object(),
                            "Expected script properties object"
                        );

                        c["Scripts"].push_back({
                            {"type", entry.type},
                            {"enabled", entry.enabled},
                            {"properties", entry.properties}
                            });
                    }
                }
                entities.push_back({
                    {"entity_id", id},
                    {"parent_id", scene.GetParent(id)},
                    {"name", name->name},
                    {"active", name->active},
                    {"components", c}
                    });
            }
            Require(primaryCount <= 1, "Multiple primary cameras");
            return {{"version", Version}, {"scene", scene.GetName()},
                {"ambient", {{"color", Write3(scene.ambientColor)}, {"intensity", Number(scene.ambientIntensity)}}},
                {"environment", {
                    {"skybox", scene.skyboxPath},
                    {"preview_skybox", scene.previewSkybox},
                    {"fog", {
                        {"enabled", scene.fog.enabled},
                        {"mode", scene.fog.mode},
                        {"color", Write3(scene.fog.color)},
                        {"density", Number(scene.fog.density)},
                        {"start_distance", Number(scene.fog.startDistance)},
                        {"end_distance", Number(scene.fog.endDistance)},
                        {"max_opacity", Number(scene.fog.maxOpacity)},
                        {"affect_skybox", scene.fog.affectSkybox}
                    }}
                }},
                {"entities", entities}};
        }

        std::unique_ptr<Scene> Decode(const Json& root, ResourceManager& resources)
        {
            Require(root.at("version").is_number_integer() && root.at("version") == Version,
                "Unsupported scene version");
            auto scene = std::make_unique<Scene>(root.at("scene").get<std::string>());
            if (root.contains("environment"))
            {
                const auto& environment=root.at("environment");
                scene->skyboxPath=environment.value("skybox",std::string{});
                scene->previewSkybox=environment.value("preview_skybox",true);
                if (environment.contains("fog") && environment.at("fog").is_object())
                {
                    const auto& f = environment.at("fog");
                    scene->fog.enabled = f.value("enabled", scene->fog.enabled);
                    scene->fog.mode = f.value("mode", scene->fog.mode);
                    if (f.contains("color")) scene->fog.color = Read3(f.at("color"));
                    scene->fog.density = Number(f.value("density", scene->fog.density));
                    scene->fog.startDistance = Number(f.value("start_distance", scene->fog.startDistance));
                    scene->fog.endDistance = Number(f.value("end_distance", scene->fog.endDistance));
                    scene->fog.maxOpacity = Number(f.value("max_opacity", scene->fog.maxOpacity));
                    scene->fog.affectSkybox = f.value("affect_skybox", scene->fog.affectSkybox);
                }
            }
            else if (!root.contains("prefab_root"))
            {
                // Migration for scenes written before environments became scene-specific.
                auto legacy=ProjectSettings::Load(resources.ResolveAssetPath("ProjectSettings.json"));
                scene->skyboxPath=legacy.skyboxPath;
                scene->previewSkybox=legacy.previewSkybox;
            }
            if (!scene->skyboxPath.empty())
            {
                auto path=std::filesystem::u8path(scene->skyboxPath);
                Require(!path.has_root_path() && *path.begin()==L"Assets","Invalid skybox path");
                for (const auto& part:path) Require(part!=L"..","Invalid skybox path");
            }
            const auto& ambient = root.at("ambient");
            scene->ambientColor = Read3(ambient.at("color"));
            scene->ambientIntensity = Number(ambient.at("intensity"));
            const auto& entities = root.at("entities");
            Require(entities.is_array(), "Expected entities array");
            auto& registry = scene->GetRegistry();
            Entity primary = 0;

            for (const auto& e : entities)
            {
                Entity id = scene->RestoreEntity(ReadId(e.at("entity_id")), e.at("name").get<std::string>());
                if (auto* nameComp = registry.GetComponent<NameComponent>(id))
                {
                    nameComp->active = e.value("active", true);
                }
                const auto& c = e.at("components");
                Require(c.is_object(), "Expected components object");
                auto& t = *registry.GetComponent<TransformComponent>(id);
                const auto& transform = c.at("Transform");
                t.position = Read3(transform.at("position"));
                t.rotation = Read4(transform.at("rotation"));
                t.scale = Read3(transform.at("scale"));

                for (auto it = c.begin(); it != c.end(); ++it)
                {
                    const auto& key = it.key();
                    const auto& d = it.value();
                    if (key == "Transform") continue;
                    else if (key == "Terrain")
                    {
                        auto data = DecodeTerrain(d);
                        auto& terrain = registry.AddComponent<TerrainComponent>(id);
                        static_cast<TerrainData&>(terrain) = std::move(data);
                    }
                    else if (key == "Mesh")
                    {
                        auto path = d.at("asset_path").get<std::string>();
                        bool shadows = d.at("cast_shadows").get<bool>();
                        bool meshEnabled = d.value("enabled", true);
                        if (path.empty())
                        {
                            auto& added = registry.AddComponent<MeshComponent>(id);
                            added.castShadows = shadows;
                            added.enabled = meshEnabled;
                        }
                        else
                        {
                            scene->SetMesh(id, resources, path, shadows);
                            if (auto* added = registry.GetComponent<MeshComponent>(id))
                            {
                                added->enabled = meshEnabled;
                            }
                        }
                    }
                    else if (key == "UICanvas")
                    {
                        auto& ui=registry.AddComponent<UICanvasComponent>(id);
                        ui.assetPath=d.value("asset_path",std::string{});
                        ui.enabled=d.value("enabled",true);
                        ui.sortOrder=d.value("sort_order",0);
                        ReloadUICanvas(ui,resources);
                    }
                    else if (key == "Animator")
                    {
                        auto& a=registry.AddComponent<AnimatorComponent>(id);
                        a.graphPath=d.value("graph_path",std::string{});
                        a.enabled=d.value("enabled",true);
                        a.speed=d.contains("speed")?Number(d.at("speed")):1.f;
                        Require(a.speed>=0,"Invalid animator speed");
                        a.graph=resources.LoadAnimationGraph(a.graphPath);
                    }
                    else if (key == "Material")
                    {
                        if (d.contains("asset_path"))
                            scene->SetMaterialAsset(id, resources, d.at("asset_path").get<std::string>());
                        else
                        {
                            auto path = d.value("texture_path", std::string{});
                            if (path.empty()) registry.AddComponent<MaterialComponent>(id);
                            else scene->SetMaterial(id, resources, path);
                        }
                        if(d.contains("parts"))
                        {
                            auto& entries=d.at("parts");
                            Require(entries.is_array(),"Invalid part material array");
                            auto* component=registry.GetComponent<MaterialComponent>(id);
                            for(const auto& entry:entries)
                            {
                                const auto& key=entry.at("part");
                                Require(key.is_number_unsigned() || (key.is_number_integer() && key.get<int64_t>()>=0),"Invalid part index");
                                auto index=key.get<size_t>();
                                auto path=entry.at("asset_path").get<std::string>();
                                Require(!component->parts.contains(index),"Duplicate part material");
                                component->parts.emplace(index,PartMaterial{path,resources.LoadMaterial(path)});
                            }
                        }
                    }
                    else if (key == "Camera")
                    {
                        auto& a = registry.AddComponent<CameraComponent>(id);
                        a.postFx = d.value("post_fx", false);
                        a.enabled = d.value("enabled", true);
                        a.fov = Number(d.at("fov"));
                        a.nearPlane = Number(d.at("near_plane"));
                        a.farPlane = Number(d.at("far_plane"));
                        const auto mode = d.value("background_mode", std::string("color"));
                        Require(mode == "color" || mode == "skybox", "Invalid camera background mode");
                        a.backgroundMode = mode == "skybox" ? CameraBackground::Skybox : CameraBackground::Color;
                        if (d.contains("background_color")) a.backgroundColor = Read3(d.at("background_color"));
                        ValidateCamera(a);
                        if (d.at("is_primary").get<bool>())
                        {
                            Require(primary == 0, "Multiple primary cameras");
                            primary = id;
                        }
                    }
                    else if (key == "PostProcess")
                        registry.AddComponent<PostProcessComponent>(id, DecodePostProcess(d));
                    else if (key == "SphereCollider")
                    {
                        auto& b=registry.AddComponent<SphereColliderComponent>(id);
                        b.radius=Number(d.at("radius"));
                        b.localOffset=Read3(d.at("local_offset"));
                        b.isStatic=d.at("is_static").get<bool>();
                        b.friction=Number(d.at("friction"));
                        b.restitution=Number(d.at("restitution"));
                        b.density=Number(d.at("density"));
                        b.isSensor=d.at("is_sensor").get<bool>();
                        b.enabled=d.value("enabled",true);
                        ValidateSphere(b,t);
                    }
                    else if (key == "MeshCollider")
                    {
                        auto& b=registry.AddComponent<MeshColliderComponent>(id);
                        b.detail=ReadMeshDetail(d.at("detail").get<std::string>());
                        b.friction=Number(d.at("friction"));
                        b.restitution=Number(d.at("restitution"));
                        b.enabled=d.value("enabled",true);
                        ValidatePrimaryScale(t);
                        ValidateColliderSurface(b.friction,b.restitution);
                    }
                    else if (key == "TerrainCollider")
                    {
                        auto& b=registry.AddComponent<TerrainColliderComponent>(id);
                        b.friction=Number(d.at("friction"));
                        b.restitution=Number(d.at("restitution"));
                        b.enabled=d.value("enabled",true);
                        ValidatePrimaryScale(t,true);
                        ValidateColliderSurface(b.friction,b.restitution);
                    }
                    else if (key == "TerrainObject")
                    {
                        auto& o=registry.AddComponent<TerrainObjectComponent>(id);
                        o.halfExtents=Read3(d.at("halfExtents"));
                        o.localOffset=Read3(d.at("localOffset"));
                        o.blendRadius=Number(d.value("blendRadius",o.blendRadius));
                        o.heightOffset=Number(d.value("heightOffset",o.heightOffset));
                        o.enabled=d.value("enabled",o.enabled);
                        o.clearFoliage=d.value("clearFoliage",o.clearFoliage);
                        o.applied=d.value("applied",o.applied);
                    }
                    else if (key == "TerrainSpline")
                    {
                        auto& sp = registry.AddComponent<TerrainSplineComponent>(id);
                        sp.mode = static_cast<TerrainSplineMode>(std::clamp(d.value("mode", static_cast<int>(sp.mode)), 0, 3));
                        sp.enabled = d.value("enabled", sp.enabled);
                        sp.followTerrain = d.value("followTerrain", sp.followTerrain);
                        sp.autoUpdateTerrain = d.value("autoUpdateTerrain", sp.autoUpdateTerrain);
                        sp.applied = d.value("applied", sp.applied);
                        if (d.contains("points") && d.at("points").is_array())
                        {
                            sp.points.clear();
                            for (const auto& pt : d.at("points"))
                            {
                                sp.points.push_back(Read3(pt));
                            }
                        }
                        if (sp.points.size() < 2)
                        {
                            sp.points = { { 0.0f, 0.0f, 0.0f }, { 12.0f, 0.0f, 8.0f } };
                        }
                        sp.width = Number(d.value("width", sp.width));
                        sp.blendWidth = Number(d.value("blendWidth", sp.blendWidth));
                        sp.clearFoliage = d.value("clearFoliage", sp.clearFoliage);
                        sp.riverDepth = Number(d.value("riverDepth", sp.riverDepth));
                        sp.riverBankSlope = Number(d.value("riverBankSlope", sp.riverBankSlope));
                        sp.riverBedNoise = Number(d.value("riverBedNoise", sp.riverBedNoise));
                        sp.riverPaintLayer = d.value("riverPaintLayer", sp.riverPaintLayer);
                        sp.roadHeightOffset = Number(d.value("roadHeightOffset", sp.roadHeightOffset));
                        sp.roadFlatMargin = Number(d.value("roadFlatMargin", sp.roadFlatMargin));
                        sp.roadBlendSteepness = Number(d.value("roadBlendSteepness", sp.roadBlendSteepness));
                        sp.roadPaintLayer = d.value("roadPaintLayer", sp.roadPaintLayer);
                        sp.roadFoliageMinDistance = Number(d.value("roadFoliageMinDistance", sp.roadFoliageMinDistance));
                        sp.roadFoliageEdgeNoise = Number(d.value("roadFoliageEdgeNoise", sp.roadFoliageEdgeNoise));
                        sp.roadFoliageFalloffDistance = Number(d.value("roadFoliageFalloffDistance", sp.roadFoliageFalloffDistance));
                        sp.mountainHeight = Number(d.value("mountainHeight", sp.mountainHeight));
                        sp.mountainRidgeSharpness = Number(d.value("mountainRidgeSharpness", sp.mountainRidgeSharpness));
                        sp.mountainNoiseStrength = Number(d.value("mountainNoiseStrength", sp.mountainNoiseStrength));
                        sp.mountainNoiseFrequency = Number(d.value("mountainNoiseFrequency", sp.mountainNoiseFrequency));
                        sp.mountainPaintLayer = d.value("mountainPaintLayer", sp.mountainPaintLayer);
                        sp.mountainSeed = d.value("mountainSeed", sp.mountainSeed);
                        sp.lakeDepth = Number(d.value("lakeDepth", sp.lakeDepth));
                        sp.lakeBankSlope = Number(d.value("lakeBankSlope", sp.lakeBankSlope));
                        sp.lakeBedNoise = Number(d.value("lakeBedNoise", sp.lakeBedNoise));
                        sp.lakeCircleRadius = Number(d.value("lakeCircleRadius", sp.lakeCircleRadius));
                        sp.lakePaintLayer = d.value("lakePaintLayer", sp.lakePaintLayer);
                        sp.createWater = d.value("createWater", sp.createWater);
                        sp.waterLevelOffset = Number(d.value("waterLevelOffset", sp.waterLevelOffset));
                        sp.waterStyle = static_cast<CrashOut::TerrainWaterStyle>(std::clamp(d.value("waterStyle", static_cast<int>(sp.waterStyle)), 0, 3));
                        sp.waterCustomShader = d.value("waterCustomShader", sp.waterCustomShader);
                        sp.waterWaveHeight = Number(d.value("waterWaveHeight", sp.waterWaveHeight));
                        sp.waterWaveSpeed = Number(d.value("waterWaveSpeed", sp.waterWaveSpeed));
                        sp.waterWaveScale = Number(d.value("waterWaveScale", sp.waterWaveScale));
                        sp.waterOpacity = Number(d.value("waterOpacity", sp.waterOpacity));
                        sp.waterFoamWidth = Number(d.value("waterFoamWidth", sp.waterFoamWidth));
                        if (d.contains("waterShallowColor"))
                        {
                            const auto c = Read3(d.at("waterShallowColor"));
                            sp.waterShallowColor = { c.x, c.y, c.z };
                        }
                        if (d.contains("waterDeepColor"))
                        {
                            const auto c = Read3(d.at("waterDeepColor"));
                            sp.waterDeepColor = { c.x, c.y, c.z };
                        }
                        if (d.contains("waterFoamColor"))
                        {
                            const auto c = Read3(d.at("waterFoamColor"));
                            sp.waterFoamColor = { c.x, c.y, c.z };
                        }
                    }
                    else if (key == "InGameStats")
                    {
                        auto& st = registry.AddComponent<InGameStatsComponent>(id);
                        st.enabled = d.value("enabled", st.enabled);
                        st.showFps = d.value("showFps", st.showFps);
                        st.showFrameTime = d.value("showFrameTime", st.showFrameTime);
                        st.showBackground = d.value("showBackground", st.showBackground);
                        st.colorByPerformance = d.value("colorByPerformance", st.colorByPerformance);
                        st.fontScale = Number(d.value("fontScale", st.fontScale));
                        st.marginX = Number(d.value("marginX", st.marginX));
                        st.marginY = Number(d.value("marginY", st.marginY));
                        if (d.contains("textColor"))
                        {
                            st.textColor = Read4(d.at("textColor"));
                        }
                    }
                    else if (key == "BoxCollider")
                    {
                        auto& b = registry.AddComponent<BoxColliderComponent>(id);
                        b.halfExtents = Read3(d.at("half_extents"));
                        b.localOffset = Read3(d.at("local_offset"));
                        b.isStatic = d.at("is_static").get<bool>();
                        b.friction = Number(d.at("friction"));
                        b.restitution = Number(d.at("restitution"));
                        b.density = Number(d.at("density"));
                        b.isSensor = d.at("is_sensor").get<bool>();
                        b.enabled = d.value("enabled", true);
                        ValidateCollider(b, t);
                        // Runtime body/shape IDs stay null. Never deserialize them.
                    }
                    else if (key == "StandaloneBoxCollider")
                    {
                        auto& b = registry.AddComponent<StandaloneBoxColliderComponent>(id);
                        b.halfExtents = Read3(d.at("half_extents"));
                        b.localOffset = Read3(d.at("local_offset"));
                        b.isSensor = d.at("is_sensor").get<bool>();
                        b.enabled = d.value("enabled", true);
                        ValidateStandaloneCollider(b);
                    }
                    else if (key == "DirectionalLight")
                    {
                        auto& l = registry.AddComponent<DirectionalLightComponent>(id);
                        l.direction = Read3(d.at("direction"));
                        l.color = Read3(d.at("color"));
                        l.intensity = Number(d.at("intensity"));
                        l.enabled = d.at("enabled").get<bool>();
                        l.castsShadows = d.at("casts_shadows").get<bool>();
                        if(d.contains("shadow_distance"))
                            l.shadowDistance=std::clamp(Number(d.at("shadow_distance")),0.f,8192.f);
                    }
                    else if (key == "PointLight")
                    {
                        auto& l = registry.AddComponent<PointLightComponent>(id);
                        l.color = Read3(d.at("color"));
                        l.intensity = Number(d.at("intensity"));
                        l.range = Number(d.at("range"));
                        l.enabled = d.at("enabled").get<bool>();
                    }
                    else if (key == "SpotLight")
                    {
                        auto& l = registry.AddComponent<SpotLightComponent>(id);
                        l.direction = Read3(d.at("direction"));
                        l.color = Read3(d.at("color"));
                        l.intensity = Number(d.at("intensity"));
                        l.range = Number(d.at("range"));
                        l.innerAngleDegrees = Number(d.at("inner_angle"));
                        l.outerAngleDegrees = Number(d.at("outer_angle"));
                        l.enabled = d.at("enabled").get<bool>();
                    }
                    else if (key == "ParticleSystem")
                    {
                        registry.AddComponent<ParticleSystemComponent>(id, DecodeParticles(d));
                    }
                    else if (key == "AudioSource")
                    {
                        auto& a = registry.AddComponent<AudioSourceComponent>(id);
                        a.assetPath = d.value("asset_path", std::string{});
                        a.playOnAwake = d.value("play_on_awake", true);
                        a.loop = d.value("loop", false);
                        a.spatial3D = d.value("spatial_3d", false);
                        if (d.contains("volume")) a.volume = Number(d.at("volume"));
                        if (d.contains("pitch")) a.pitch = Number(d.at("pitch"));
                        if (d.contains("pan")) a.pan = Number(d.at("pan"));
                        if (d.contains("max_distance")) a.maxDistance = Number(d.at("max_distance"));
                        a.enabled = d.value("enabled", true);
                        ValidateAudioSource(a);
                    }
                    else if (key == "Scripts")
                    {
                        Require(d.is_array(), "Expected scripts array");

                        auto& scripts =
                            registry.AddComponent<ScriptComponent>(id);

                        for (const auto& value : d)
                        {
                            ScriptEntry entry;

                            entry.type =
                                value.at("type").get<std::string>();

                            entry.enabled =
                                value.at("enabled").get<bool>();

                            entry.properties =
                                value.at("properties");

                            Require(!entry.type.empty(), "Empty script type");

                            Require(
                                entry.properties.is_object(),
                                "Expected script properties object"
                            );

                            scripts.scripts.push_back(std::move(entry));
                        }
                    }
                    else throw std::runtime_error("Unsupported scene component: " + key);
                }
                Require(PrimaryColliderCount(registry,id)<=1,"Only one primary collider per entity");
                if(const auto* material=registry.GetComponent<MaterialComponent>(id); material && !material->parts.empty())
                {
                    const auto* mesh=registry.GetComponent<MeshComponent>(id);
                    Require(mesh && mesh->model,"Part materials require a model");
                    for(const auto& [index,slot]:material->parts)
                        Require(index<mesh->model->GetParts().size(),"Part material index is out of range");
                }
            }

            // Second pass: restore parent-child relationships.
            for (const auto& e : entities)
            {
                Entity child = ReadId(e.at("entity_id"));

                Entity parent = 0;

                if (e.contains("parent_id"))
                {
                    const auto& value = e.at("parent_id");

                    Require(
                        value.is_number_integer(),
                        "Invalid parent ID");

                    if (value != 0)
                        parent = ReadId(value);
                }

                Require(
                    scene->SetParent(child, parent, false),
                    "Invalid entity relationship");
            }


            scene->SetPrimaryCamera(primary);

            return scene;
        }
    }

    void SceneSerializer::Save(const Scene& scene, const std::filesystem::path& path)
    {
        WriteJsonFile(Encode(scene), path);
    }

    void SceneSerializer::WriteSnapshotFile(const std::string& data, const std::filesystem::path& path)
    {
        WriteTextFile(data, path);
    }


    void SceneSerializer::SavePrefab(
        const Scene& scene,
        Entity root,
        const std::filesystem::path& path)
    {
        WriteTextFile(CopySubtree(scene, root), path);
    }

    std::string SceneSerializer::CopySubtree(const Scene& scene, Entity root)
    {
        auto entities = scene.GetSubtree(root);

        Require(
            !entities.empty(),
            "Invalid prefab root");

        Json data = Encode(scene, &entities);

        data["prefab_root"] = root;
        data.erase("environment");

        for (auto& entity : data["entities"])
        {
            if (ReadId(entity.at("entity_id")) == root)
            {
                entity["parent_id"] = 0;
            }

            auto& components = entity["components"];

            if (components.contains("Camera"))
            {
                components["Camera"]["is_primary"] = false;
            }
        }

        return data.dump();
    }



    static std::unique_ptr<Scene> DecodePrefab(const Json& data, ResourceManager& resources, Entity& root);
    static Entity InstantiateSubtree(Scene& scene, const Scene& source, Entity oldRoot, Entity parent);

    std::unique_ptr<Scene> SceneSerializer::LoadPrefab(
        const std::filesystem::path& path, ResourceManager& resources, Entity& root)
    {
        Json data;
        if (auto packed = AssetPack::ReadText(path))
        {
            data = Json::parse(*packed);
        }
        else
        {
            std::ifstream file(path, std::ios::binary);
            if (!file)
                throw std::runtime_error(
                    "Cannot open prefab");
            data = Json::parse(file);
        }
        return DecodePrefab(data, resources, root);
    }

    // Both files and clipboard snapshots use the same validated decoder.
    std::unique_ptr<Scene> DecodePrefab(const Json& data, ResourceManager& resources, Entity& root)
    {
        const Entity oldRoot =
            ReadId(data.at("prefab_root"));

        // Reuse the scene decoder.
        auto source = Decode(data, resources);

        Require(
            source->GetRegistry().HasEntity(oldRoot),
            "Invalid prefab root");

        auto roots = source->GetChildren(0);

        Require(
            roots.size() == 1 && roots[0] == oldRoot,
            "Prefab must have exactly one root");

        root = oldRoot;
        return source;
    }

    Entity SceneSerializer::InstantiatePrefab(
        Scene& scene,
        const std::filesystem::path& path,
        ResourceManager& resources,
        Entity parent)
    {
        Entity oldRoot = 0;
        auto source = LoadPrefab(path, resources, oldRoot);
        return InstantiateSubtree(scene, *source, oldRoot, parent);
    }

    Entity SceneSerializer::PasteSubtree(Scene& scene, const std::string& snapshot,
        ResourceManager& resources, Entity parent)
    {
        Entity root = 0;
        auto source = DecodePrefab(Json::parse(snapshot), resources, root);
        return InstantiateSubtree(scene, *source, root, parent);
    }

    static Entity InstantiateSubtree(Scene& scene, const Scene& source, Entity oldRoot, Entity parent)
    {
        if (parent != 0)
        {
            Require(
                scene.GetRegistry().HasEntity(parent),
                "Invalid destination parent");
        }

        const auto& src = source.GetRegistry();
        auto& dst = scene.GetRegistry();

        std::unordered_map<Entity, Entity> idMap;
        std::vector<Entity> created;

        auto oldEntities = source.GetEntities();

        idMap.reserve(oldEntities.size());
        created.reserve(oldEntities.size());

        try
        {
            for (Entity oldId : oldEntities)
            {
                const auto* name =
                    src.GetComponent<NameComponent>(oldId);

                Entity newId =
                    scene.CreateEntity(name->name);

                created.push_back(newId);
                idMap.emplace(oldId, newId);

                *dst.GetComponent<TransformComponent>(newId) =
                    *src.GetComponent<TransformComponent>(oldId);

                auto copy = [&]<typename T>()
                {
                    if (const auto* component =
                        src.GetComponent<T>(oldId))
                    {
                        dst.AddComponent<T>(
                            newId, *component);
                    }
                };

                copy.operator() < TerrainComponent > ();
                copy.operator() < MeshComponent > ();
                copy.operator() < AnimatorComponent > ();
                copy.operator() < UICanvasComponent > ();
                copy.operator() < MaterialComponent > ();
                copy.operator() < CameraComponent > ();
                copy.operator() < PostProcessComponent > ();
                copy.operator() < DirectionalLightComponent > ();
                copy.operator() < PointLightComponent > ();
                copy.operator() < SpotLightComponent > ();
                copy.operator() < BoxColliderComponent > ();
                copy.operator() < StandaloneBoxColliderComponent > ();
                copy.operator() < SphereColliderComponent > ();
                copy.operator() < MeshColliderComponent > ();
                copy.operator() < TerrainColliderComponent > ();
                copy.operator() < TerrainObjectComponent > ();
                copy.operator() < TerrainSplineComponent > ();
                copy.operator() < InGameStatsComponent > ();
                copy.operator() < AudioSourceComponent > ();
                copy.operator() < ParticleSystemComponent > ();
                copy.operator() < ScriptComponent > ();

                if (auto* camera =
                    dst.GetComponent<CameraComponent>(newId))
                {
                    camera->primary = false;
                }

                if (auto* collider =
                    dst.GetComponent<BoxColliderComponent>(newId))
                {
                    collider->bodyId = b3_nullBodyId;
                    collider->shapeId = b3_nullShapeId;
                    collider->isInitialized = false;
                }
            }

            for (Entity oldId : oldEntities)
            {
                Entity oldParent =
                    source.GetParent(oldId);

                Entity newId = idMap.at(oldId);

                Entity newParent =
                    oldParent == 0
                    ? parent
                    : idMap.at(oldParent);

                Require(
                    scene.SetParent(
                        newId, newParent, false),
                    "Cannot restore prefab relationship");
            }

            return idMap.at(oldRoot);
        }
        catch (...)
        {
            for (Entity entity : created)
            {
                scene.DestroyEntity(entity);
            }

            throw;
        }
    }








    std::unique_ptr<Scene> SceneSerializer::Load(const std::filesystem::path& path,
        ResourceManager& resources)
    {
        if (auto packed = AssetPack::ReadText(path))
        {
            return Decode(Json::parse(*packed), resources);
        }
        std::ifstream file(path, std::ios::binary);
        if (!file) throw std::runtime_error("Cannot open scene: " + path.string());
        return Decode(Json::parse(file), resources);
    }

    std::string SceneSerializer::Snapshot(const Scene& scene)
    {
        return Encode(scene).dump();
    }

    std::unique_ptr<Scene> SceneSerializer::RestoreSnapshot(const std::string& snapshot,
        ResourceManager& resources)
    {
        return Decode(Json::parse(snapshot), resources);
    }

    std::unique_ptr<Scene> SceneSerializer::Clone(const Scene& scene, ResourceManager& resources)
    {
        return Decode(Encode(scene), resources);
    }
}
