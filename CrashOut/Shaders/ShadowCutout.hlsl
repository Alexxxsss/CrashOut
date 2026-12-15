#include "ShaderData.hlsli"

// Same material alpha, tiling and sampler as the lit mesh pixel shader.
// Discard before writing shadow-map depth; no color target is bound.
void main(float2 tex : TEXTURE)
{
    float2 materialUV = tex / max(cUVTileSize.xy,float2(.001,.001));
    float alpha = cBaseColor.a;
    if (cTextureFlags & 1u) alpha *= gTextureDiffuse.Sample(gTextureSampler,materialUV).a;
    clip(alpha - cSurface.w);
}
