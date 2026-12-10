#pragma once
#include "TerrainData.h"
#include <memory>

namespace CrashOut { struct TerrainRenderCache; }

// Scene-owned authoring data. The renderer owns the generated chunk resources;
// copies (including prefabs) deliberately start with no GPU cache.
struct TerrainComponent : CrashOut::TerrainData
{
    struct Runtime
    {
        std::shared_ptr<CrashOut::TerrainRenderCache> cache;
        Runtime() = default;
        Runtime(const Runtime&) {}
        Runtime& operator=(const Runtime&) { cache.reset(); return *this; }
        Runtime(Runtime&&) noexcept = default;
        Runtime& operator=(Runtime&&) noexcept = default;
    } runtime;
};
