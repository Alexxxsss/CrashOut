#pragma once

#include "Scene/Scene.h"
#include "Input/InputSystem.h"
#include <set>

namespace CrashOut
{
    class ScriptSystem;

    class Script
    {
    public:
        virtual ~Script() = default;

        virtual void OnStart() {}
        virtual void OnUpdate(float deltaTime) {}
        virtual void OnFixedUpdate(float fixedDeltaTime) {}
        virtual void OnDestroy() {}

        virtual void OnCollisionEnter(Entity other) {}
        virtual void OnCollisionExit(Entity other) {}

        virtual void OnTriggerEnter(Entity other) {}
        virtual void OnTriggerExit(Entity other) {}

    protected:

        Entity GetEntity() const
        {
            return myEntity;
        }

        Scene& GetScene()
        {
            return *myScene;
        }

        Registry& GetRegistry()
        {
            return myScene->GetRegistry();
        }

        PhysicsSystem& GetPhysics()
        {
            return myScene->GetPhysics();
        }

        CommonUtilities::InputHandler* GetInput()
        {
            return myInput;
        }

        template<typename T>
        T* GetComponent()
        {
            return GetRegistry().GetComponent<T>(myEntity);
        }

        template<typename T>
        T* GetComponent(Entity entity)
        {
            return GetRegistry().GetComponent<T>(entity);
        }

        void DestroyEntity(Entity entity)
        {
            myPendingDestruction->insert(entity);
        }

        void DestroySelf()
        {
            DestroyEntity(myEntity);
        }

    private:

        Entity myEntity = 0;
        Scene* myScene = nullptr;

        CommonUtilities::InputHandler* myInput = nullptr;

        std::set<Entity>* myPendingDestruction = nullptr;

        friend class ScriptSystem;
    };
}