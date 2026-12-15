#pragma once
class Registry;

namespace CrashOut
{
    // Call once per simulation tick, not once per camera/render pass.
    void UpdateParticles(Registry& registry, float deltaTime);

    // Call only for the editor's edit scene; only checked emitters simulate.
    // Passing false clears preview particles while retaining their checkboxes.
    void UpdateParticlePreviews(Registry& registry, float deltaTime, bool enabled);
}
