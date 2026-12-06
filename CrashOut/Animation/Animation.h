#pragma once
#include <DirectXMath.h>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace CrashOut
{
    struct BoneTransform
    {
        DirectX::XMFLOAT3 translation{0,0,0};
        DirectX::XMFLOAT4 rotation{0,0,0,1};
        DirectX::XMFLOAT3 scale{1,1,1};
        DirectX::XMMATRIX Matrix() const;
    };
    using Pose = std::vector<BoneTransform>;
    struct SkeletonNode
    {
        std::string name;
        int parent = -1; // Parents precede children.
        BoneTransform rest;
    };
    struct Skeleton
    {
        std::vector<SkeletonNode> nodes;
        Pose RestPose() const;
        std::vector<DirectX::XMFLOAT4X4> GlobalMatrices(const Pose& pose) const;
    };
    struct SkinBinding
    {
        unsigned node = 0;
        DirectX::XMFLOAT4X4 inverseBind;
    };
    struct SkinInfluence
    {
        unsigned binding = 0;
        float weight = 0;
    };
    template<class T> struct Key { double time; T value; };
    struct AnimationTrack
    {
        std::vector<Key<DirectX::XMFLOAT3>> translations, scales;
        std::vector<Key<DirectX::XMFLOAT4>> rotations;
    };
    struct AnimationClip
    {
        std::string name;
        double duration = 0; // Seconds.
        std::unordered_map<std::string, AnimationTrack> tracks;
        Pose Sample(const Skeleton& skeleton, double seconds) const;
    };
    // Removes FBX namespace prefixes (e.g. mixamorig:Hips).
    std::string AnimationBoneName(const std::string& name);
    Pose BlendPoses(const Pose& a, const Pose& b, float alpha);
    std::vector<AnimationClip> LoadFbxAnimations(const std::filesystem::path& file);

    struct BlendChild
    {
        float threshold = 0;
        unsigned clipIndex = 0;
        std::shared_ptr<const AnimationClip> externalClip; // null = model's embedded clip
        float thresholdY = 0; // 2D motion coordinate; threshold is X
    };
    struct AnimationState
    {
        std::string name;
        std::string blendParameter;
        std::vector<BlendChild> children;
        bool loop = true;
        float speed = 1;
        std::string blendParameterY; // non-empty for a 2D tree
    };
    enum class AnimationComparison { Greater, Less, GreaterEqual, LessEqual, Equal, NotEqual };
    struct AnimationCondition
    {
        std::string parameter;
        AnimationComparison comparison = AnimationComparison::Greater;
        float value = 0;
    };
    struct AnimationTransition
    {
        std::string from; // "*" = any state, except self
        std::string to;
        float duration = 0.15f; // Crossfade seconds
        float exitTime = -1; // Negative = immediate; otherwise normalized time
        std::vector<AnimationCondition> conditions; // ALL must pass
    };
    struct AnimationGraph
    {
        std::string initialState;
        std::unordered_map<std::string,float> parameters;
        std::vector<AnimationState> states;
        std::vector<AnimationTransition> transitions;
        // Resolver receives project-relative FBX paths; throws on invalid assets.
        static std::shared_ptr<const AnimationGraph> Load(
            const std::filesystem::path& file,
            const std::function<std::filesystem::path(const std::string&)>& resolve);
        void Validate() const;
        void ValidateForModel(const Skeleton& skeleton,const std::vector<AnimationClip>& embedded) const;
    };

    // One player per entity. Graphs and clips may be shared.
    class AnimationPlayer
    {
    public:
        void Reset();
        void SetFloat(const std::string& name, float value);
        void SetBool(const std::string& name, bool value) { SetFloat(name, value ? 1.f : 0.f); }
        float GetFloat(const std::string& name, float fallback = 0) const;
        const std::string& CurrentState() const { return current; }
        double NormalizedTime() const { return phase; }
        void Update(const Skeleton& skeleton, const std::vector<AnimationClip>& embedded,
            const AnimationGraph* graph, float seconds);
        const Pose& GetPose() const { return pose; }
    private:
        std::unordered_map<std::string,float> values;
        std::string current, previous;
        double phase = 0, previousPhase = 0;
        float fadeTime = 0, fadeDuration = 0;
        Pose pose;
    };
}
