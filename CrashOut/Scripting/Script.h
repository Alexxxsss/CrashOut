#pragma once

#include "Scene/Scene.h"
#include "Input/InputSystem.h"
#include <set>
#include "Scene/SceneSerializer.h"
#include "Core/AssetPath.h"
#include "Core/Debug.h"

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
        Entity InstantiatePrefab(const std::filesystem::path& assetPath, Entity parent = 0)
        {
            if (!myScene || !myResources)
            {
                throw std::runtime_error(
                    "Script is not initialized");
            }

            return SceneSerializer::InstantiatePrefab(*myScene, AssetPath(assetPath), *myResources, parent);
        }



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

        void Log(const std::string& aMessage) const
        {
            Debug::Log(aMessage, "Script");
        }

        void LogWarning(const std::string& aMessage) const
        {
            Debug::LogWarning(aMessage, "Script");
        }

        void LogError(const std::string& aMessage) const
        {
            Debug::LogError(aMessage, "Script");
        }

    private:

        Entity myEntity = 0;
        Scene* myScene = nullptr;
        ResourceManager* myResources = nullptr;

        CommonUtilities::InputHandler* myInput = nullptr;

        std::set<Entity>* myPendingDestruction = nullptr;

        friend class ScriptSystem;
    };
}