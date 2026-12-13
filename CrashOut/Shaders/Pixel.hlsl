#include "ShaderData.hlsli"

float SampleSunShadow(float3 worldPosition)
{
    if (cShadowSettings.x < 0.5f)
        return 1.0f;

    float4 lightClip = mul(float4(worldPosition, 1.0f), cShadowViewProjection);
    if (lightClip.w <= 0.0f)
        return 1.0f;

    float3 projected = lightClip.xyz / lightClip.w;
    float2 uv = float2(projected.x * 0.5f + 0.5f,
                       0.5f - projected.y * 0.5f);

    // Outside the shadow camera = treat as lit, not black.
    if (uv.x < 0.0f || uv.x > 1.0f ||
        uv.y < 0.0f || uv.y > 1.0f ||
        projected.z < 0.0f || projected.z > 1.0f)
        return 1.0f;

    // Comparison sampler does the depth test and filters 4 neighbors (PCF).
    float shadow = gShadowMap.SampleCmpLevelZero(
        gShadowSampler, uv, projected.z - cShadowSettings.y);
    // Fade at the edge instead of exposing a hard rectangular cutoff.
    float edge = min(min(uv.x,1.0-uv.x),min(uv.y,1.0-uv.y));
    return lerp(1.0,shadow,smoothstep(0.0,0.04,edge));
}

float3 SurfaceLight(float3 n, float3 l, float3 v, float3 base, float roughness, float metallic)
{
    float nl = saturate(dot(n,l));
#ifdef CRASHOUT_TERRAIN_FOLIAGE
    // Texture foliage is a matte cutout. Do not let the camera-dependent
    // specular half-vector brighten or darken the cards as the view rotates.
    return nl * base;
#else
    float3 h = l + v;
    h *= rsqrt(max(dot(h,h), 1e-8));
    float power = max(2.0, 2.0 / max(roughness*roughness, 0.0025) - 2.0);
    float3 f0 = lerp(float3(0.04,0.04,0.04), base, metallic);
    return nl * (base * (1.0-metallic) + f0 * pow(saturate(dot(n,h)),power));
#endif
}
float3 CalculateLighting(float3 worldPosition, float3 normal, float3 base, float roughness, float metallic, float ao)
{
    float3 total = cAmbient.rgb * cAmbient.a * base * ao;
    float3 v = cCameraPosition.xyz-worldPosition;
    v *= rsqrt(max(dot(v,v), 1e-8));

    // 1. Directional (sun): same light direction everywhere.
    for (uint i = 0; i < cDirectionalCount; ++i)
    {
        float3 toLight = -normalize(cDirectionalLights[i].direction.xyz);
        float3 lambert = SurfaceLight(normal,toLight,v,base,roughness,metallic);
        total += cDirectionalLights[i].colorIntensity.rgb *
                 cDirectionalLights[i].colorIntensity.a * lambert *
                 SampleSunShadow(worldPosition);
    }

    // 2. Point (bulb): light spreads from a position and fades with distance.
    for (uint j = 0; j < cPointCount; ++j)
    {
        float3 delta = cPointLights[j].positionRange.xyz - worldPosition;
        float distanceToLight = length(delta);
        float range = cPointLights[j].positionRange.w;
        if (distanceToLight >= range || distanceToLight < 0.0001f)
            continue;

        float3 toLight = delta / distanceToLight;
        float3 lambert = SurfaceLight(normal,toLight,v,base,roughness,metallic);
        float falloff = saturate(1.0f - distanceToLight / range);
        falloff *= falloff;
        total += cPointLights[j].colorIntensity.rgb *
                 cPointLights[j].colorIntensity.a * lambert * falloff;
    }

    // 3. Spot (flashlight): point light clipped to a soft cone.
    for (uint k = 0; k < cSpotCount; ++k)
    {
        float3 delta = cSpotLights[k].positionRange.xyz - worldPosition;
        float distanceToLight = length(delta);
        float range = cSpotLights[k].positionRange.w;
        if (distanceToLight >= range || distanceToLight < 0.0001f)
            continue;

        float3 toLight = delta / distanceToLight;
        float3 lambert = SurfaceLight(normal,toLight,v,base,roughness,metallic);
        float falloff = saturate(1.0f - distanceToLight / range);
        falloff *= falloff;

        // -toLight points from the light toward this surface pixel.
        float cosAngle = dot(-toLight, normalize(cSpotLights[k].directionInner.xyz));
        float innerCos = cSpotLights[k].directionInner.w;
        float outerCos = cSpotLights[k].colorOuter.w;
        float cone = saturate((cosAngle - outerCos) / max(innerCos - outerCos, 0.0001f));
        cone = cone * cone * (3.0f - 2.0f * cone);

        total += cSpotLights[k].colorOuter.rgb *
                 cSpotLights[k].intensityPad.x * lambert * falloff * cone;
    }
    return total;
}

#if defined(CRASHOUT_TERRAIN) || defined(CRASHOUT_TERRAIN_FOLIAGE)
cbuffer TerrainBuffer : register(b4)
{
    float4 cTileX;
    float4 cTileY;
    float4 cGroundWeights;
    float4 cGroundAnchor;
};
float2 TerrainUV(float2 pos, int layer)
{
    return pos / max(float2(cTileX[layer], cTileY[layer]), float2(0.00001,0.00001));
}
#endif
#ifdef CRASHOUT_TERRAIN_FOLIAGE
SamplerState gFoliageClampSampler : register(s2);
#endif
#ifdef CRASHOUT_TERRAIN
Texture2D gTerrainSplat : register(t7);
#endif
float4 main(PixelInput input) : SV_TARGET
{
#ifdef CRASHOUT_TERRAIN
    // Texel-centred coordinates keep shared edge samples identical.
    float2 blendUV = (saturate(input.tex)*32.0+0.5)/33.0;
    float4 weights = gTerrainSplat.Sample(gTextureSampler,blendUV);
    // Continuous terrain-local coordinates avoid seams even at fractional scales.
    // Splat sampling above still uses chunk-local UVs.
    float2 pos = input.localPosition.xz;
    float3 a = (cTextureFlags & 1u) ? gTextureDiffuse.Sample(gTextureSampler,TerrainUV(pos,0)).rgb : float3(.28,.43,.20);
    float3 b = (cTextureFlags & 2u) ? gNormalMap.Sample(gTextureSampler,TerrainUV(pos,1)).rgb : float3(.36,.24,.13);
    float3 c = (cTextureFlags & 4u) ? gRoughnessMap.Sample(gTextureSampler,TerrainUV(pos,2)).rgb : float3(.44,.45,.43);
    float3 d = (cTextureFlags & 8u) ? gMetallicMap.Sample(gTextureSampler,TerrainUV(pos,3)).rgb : float3(.72,.65,.42);
    float3 base = a*weights.x+b*weights.y+c*weights.z+d*weights.w;
    return float4(CalculateLighting(input.worldPosition,normalize(input.worldNormal),base,.85,0,1),1);
#else
    float2 materialUV=input.tex / max(cUVTileSize.xy,float2(.001,.001));
    float4 albedo = cBaseColor;
#ifdef CRASHOUT_TERRAIN_FOLIAGE
    // Card UVs must never wrap: bottom-row opaque texels can otherwise bleed into the top.
    if (cTextureFlags & 1u) albedo *= gTextureDiffuse.Sample(gFoliageClampSampler,saturate(materialUV));
    clip(albedo.a-max(cCustomParameters.x,0.001f));
    if(cCustomParameters.y>0)
    {
#ifdef CRASHOUT_FOLIAGE_INSTANCED
        float2 pos=input.foliageAnchor.xy;
        float4 groundWeights=input.foliageWeights;
#else
        float2 pos=cGroundAnchor.xy;
        float4 groundWeights=cGroundWeights;
#endif
        float3 a=(cTextureFlags & 2u) ? gNormalMap.Sample(gTextureSampler,TerrainUV(pos,0)).rgb : float3(.28,.43,.20);
        float3 b=(cTextureFlags & 4u) ? gRoughnessMap.Sample(gTextureSampler,TerrainUV(pos,1)).rgb : float3(.36,.24,.13);
        float3 c=(cTextureFlags & 8u) ? gMetallicMap.Sample(gTextureSampler,TerrainUV(pos,2)).rgb : float3(.44,.45,.43);
        float3 d=(cTextureFlags & 16u) ? gOcclusionMap.Sample(gTextureSampler,TerrainUV(pos,3)).rgb : float3(.72,.65,.42);
        float3 ground=dot(groundWeights, float4(1,1,1,1))>0 ?
            a*groundWeights.x+b*groundWeights.y+c*groundWeights.z+d*groundWeights.w : a;
        albedo.rgb=lerp(albedo.rgb,ground,saturate(cCustomParameters.y));
    }
    return float4(CalculateLighting(input.worldPosition,normalize(input.worldNormal),albedo.rgb,.85,0,1),1);
#else
    if (cTextureFlags & 1u) albedo *= gTextureDiffuse.Sample(gTextureSampler,materialUV);
    float3 normal = normalize(input.worldNormal);
    // Derivative tangent frame supports existing OBJ meshes without tangent vertices.
    float3 dpdx = ddx(input.worldPosition), dpdy = ddy(input.worldPosition);
    float2 duvdx = ddx(materialUV), duvdy = ddy(materialUV);
    float det = duvdx.x*duvdy.y - duvdx.y*duvdy.x;
    if ((cTextureFlags & 2u) && cSurface.x>0 && abs(det)>1e-8)
    {
        float3 tangent = (dpdx*duvdy.y-dpdy*duvdx.y)/det;
        float3 bitangent = (dpdy*duvdx.x-dpdx*duvdy.x)/det;
        tangent -= normal*dot(normal,tangent);
        if (dot(tangent,tangent)>1e-10)
        {
            tangent = normalize(tangent);
            float handedness = dot(cross(normal,tangent),bitangent)<0 ? -1 : 1;
            bitangent = cross(normal,tangent)*handedness;
            float3 mapped = gNormalMap.SampleGrad(gTextureSampler,materialUV,duvdx,duvdy).xyz*2-1;
            // Tangent-space normal maps may be RGB or two-channel (BC5).
            mapped.z = max(1e-4,sqrt(saturate(1-dot(mapped.xy,mapped.xy))));
            mapped.xy *= cSurface.x;
            normal = normalize(tangent*mapped.x+bitangent*mapped.y+normal*mapped.z);
        }
    }
    float roughness = saturate(cSurface.y * ((cTextureFlags & 4u) ? gRoughnessMap.Sample(gTextureSampler,materialUV).r : 1));
    float metallic = saturate(cSurface.z * ((cTextureFlags & 8u) ? gMetallicMap.Sample(gTextureSampler,materialUV).r : 1));
    float ao = (cTextureFlags & 16u) ? gOcclusionMap.Sample(gTextureSampler,materialUV).r : 1;
    float3 emission = cEmission.rgb * ((cTextureFlags & 32u) ? gEmissiveMap.Sample(gTextureSampler,materialUV).rgb : float3(1,1,1));
    float3 lit = cUnlit ? albedo.rgb : CalculateLighting(input.worldPosition,normal,albedo.rgb,roughness,metallic,ao);
    return float4(lit+emission,cTransparent ? albedo.a : 1);
#endif
#endif
}
