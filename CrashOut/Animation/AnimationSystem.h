#pragma once
#include "Ecs/Components.h"

namespace CrashOut
{
    // Update after game scripts and before any render passes.
    void UpdateAnimations(Registry& registry,float dt);
    const Pose* GetAnimationPose(const Registry& registry,Entity entity,const MeshComponent& mesh);
}
