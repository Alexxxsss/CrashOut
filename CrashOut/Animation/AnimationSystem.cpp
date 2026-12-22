#include "AnimationSystem.h"
#include "Renderer/Model.h"
#include <cmath>
#include <iostream>

namespace CrashOut
{
    void UpdateAnimations(Registry& registry,float dt)
    {
        auto* pool=registry.GetPool<AnimatorComponent>();
        if(!pool) return;
        for(auto& [entity,a]:pool->data)
        {
            auto* mesh=registry.GetComponent<MeshComponent>(entity);
            if(!mesh || !mesh->model || !mesh->model->HasSkeleton())
            {
                a.posedModel.reset();
                continue;
            }
            auto previous=a.posedModel.lock();
            auto oldGraph=a.evaluatedGraph.lock();
            if(previous!=mesh->model || oldGraph!=a.graph)
            {
                if(previous) a.player.Reset();
                a.posedModel=mesh->model;
                a.evaluatedGraph=a.graph;
                a.playbackError.clear();
                try
                {
                    if(a.graph) a.graph->ValidateForModel(mesh->model->GetSkeleton(),mesh->model->GetAnimations());
                }
                catch(const std::exception& e)
                {
                    a.playbackError=e.what();
                    std::cerr<<"Animator "<<entity<<": "<<e.what()<<'\n';
                }
            }
            if(!a.enabled || !IsEntityActive(registry, entity) || !a.playbackError.empty()) continue;
            auto speed=std::isfinite(a.speed) && a.speed>=0?a.speed:0.f;
            a.player.Update(mesh->model->GetSkeleton(),mesh->model->GetAnimations(),a.graph.get(),dt*speed);
        }
    }
    const Pose* GetAnimationPose(const Registry& registry,Entity entity,const MeshComponent& mesh)
    {
        auto* a=registry.GetComponent<AnimatorComponent>(entity);
        if(!a || !a->enabled || !IsEntityActive(registry, entity) || !a->playbackError.empty() || !mesh.model || a->posedModel.lock()!=mesh.model) return nullptr;
        const auto& pose=a->player.GetPose();
        return pose.empty()?nullptr:&pose;
    }
}
