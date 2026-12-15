#include "Core/Profiler.h"
#include "SceneRuntime.h"
#include "SceneSerializer.h"
#include "Animation/AnimationSystem.h"
#include "Particles/ParticleSystem.h"

#include <algorithm>

namespace CrashOut
{
    void SceneRuntime::Start(
        const Scene& editScene,
        ResourceManager& resources,
        const ScriptRegistry& registry,
        CommonUtilities::InputHandler* input)
    {
        if (IsPlaying())
            return;

        Profiler::Scope timing(Profiler::Stage::Runtime);
        try
        {
            myScene =
                SceneSerializer::Clone(editScene, resources);

            myAccumulator = 0.0f;
            myResources = &resources;
            myUIRegistry=&registry.GetUIObjects();
            myUIInput=input;

            myScene->GetPhysics().EnsureBodies(
                myScene->GetRegistry()
            );

            myScriptSystem.Start(
                *myScene,
                registry,
                input,
                resources
            );

            myUIObjects.Update(*myScene,myScene->GetRegistry(),resources,*myUIRegistry,0.f,myUIInput);
            UpdateAnimations(myScene->GetRegistry(),0);
            UpdateParticles(myScene->GetRegistry(),0);
            myAudioSystem.Update(*myScene, resources);
        }
        catch (...)
        {
            Stop();
            throw;
        }
    }

    void SceneRuntime::Stop() noexcept
    {
        myUIObjects.Stop();
        myUIRegistry=nullptr;
        myUIInput=nullptr;
        myScriptSystem.Stop();
        myAudioSystem.Stop();

        myScene.reset();
        myResources = nullptr;

        myAccumulator = 0.0f;
    }

    void SceneRuntime::DestroyEntity(Entity entity)
    {
        if (IsPlaying())
            myScriptSystem.RequestDestroy(entity);
    }


    void SceneRuntime::Tick(
        float deltaTime,
        const std::function<void(float)>& onFixedUpdate,
        const std::function<void(const CollisionEvent&)>&
        onCollision)
    {
        if (!IsPlaying())
            return;

        constexpr float fixedStep = 1.0f / 60.0f;

        deltaTime = std::clamp(deltaTime, 0.0f, 0.25f);

        Profiler::Scope timing(Profiler::Stage::Runtime);
        auto& registry = myScene->GetRegistry();
        auto& physics = myScene->GetPhysics();

        myScriptSystem.FlushDestruction();

        physics.EnsureBodies(registry);

        myScriptSystem.FlushNewScripts();

        myScriptSystem.FlushDestruction();

        myScriptSystem.Update(deltaTime);

        myAccumulator += deltaTime;

        while (myAccumulator >= fixedStep)
        {
            if (auto* sample = Profiler::GetFrame()) ++sample->fixedSteps;
            physics.EnsureBodies(registry);

            if (onFixedUpdate)
                onFixedUpdate(fixedStep);

            myScriptSystem.FixedUpdate(fixedStep);

            myScriptSystem.FlushDestruction();

            physics.UpdateTransforms(registry, fixedStep);

            if (auto* sample = Profiler::GetFrame())
                sample->collisionEvents += physics.GetCollisionEvents().size();
            for (const auto& event : physics.GetCollisionEvents())
            {
                if (onCollision)
                    onCollision(event);

                myScriptSystem.DispatchCollision(event);
            }

            myScriptSystem.FlushDestruction();

            myAccumulator -= fixedStep;
        }

        if(myUIRegistry)myUIObjects.Update(*myScene,registry,*myResources,*myUIRegistry,deltaTime,myUIInput);
        // Consume one-frame clicks after both scene scripts and custom UI
        // callbacks, even when the game viewport is temporarily hidden.
        for(auto id:registry.GetEntities())
            if(auto* canvas=registry.GetComponent<UICanvasComponent>(id))
                for(auto& element:canvas->layout.elements)element.clicked=element.pointerPressed=element.pointerReleased=false;
        UpdateAnimations(registry,deltaTime);
        UpdateParticles(registry,deltaTime);
        myAudioSystem.Update(*myScene, *myResources);
    }
}