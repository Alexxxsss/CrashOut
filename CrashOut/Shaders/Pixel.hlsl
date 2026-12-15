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
// Match TerrainShaderData. Texture slot 0 is single base/fallback,
// slots 1..8 are rules, and 9..16 are manually painted textures.
cbuffer TerrainBuffer : register(b4)
{
    float4 cGroundLayers[17]; // xy = tile size, w = texture present
    float4 cGroundColors[17]; // albedo tint or fallback color
    float4 cGroundWeights[5];
    float4 cGroundAnchor;
};
Texture2D gGroundTextures[17] : register(t16);

float3 TerrainProjectionWeights(float3 normal)
{
    // Fourth-power weights make the dominant projection sharp, while still
    // blending continuously between axes on oblique slopes. Tiny weights fade
    // smoothly to zero, avoiding unnecessary texture samples on flat ground.
    float3 n=abs(normal)*rsqrt(max(dot(normal,normal),1e-12));
    float3 axis=n*n;
    axis=max(axis*axis-.0001,0);
    float total=axis.x+axis.y+axis.z;
    return total>1e-8 ? axis/total : float3(0,1,0);
}

float3 GroundColor(float3 pos, float3 localNormal, float4 w0, float4 w1, float4 w2, float4 w3, float4 w4)
{
    // Use terrain-local 3D coordinates, not chunk UVs or world coordinates.
    // The XZ projection is unchanged on flat terrain. On slopes, project
    // onto ZY and XY to avoid stretching textures vertically.
    // Derivatives must be calculated before branching for correct mip filtering.
    float3 dx=ddx(pos),dy=ddy(pos);
    float3 axis=TerrainProjectionWeights(localNormal);
    float3 result=0;
    // The standalone foliage variant may be called without authored weights.
    if(dot(w0+w1+w2+w3+w4,float4(1,1,1,1))<=0) w0.x=1;
    // Literal indices support SM5 resource arrays without dynamic indexing.
#define GROUND_LAYER(I,W) \
    [branch] if ((W)>0) { \
        float4 info=cGroundLayers[I]; \
        float2 tile=max(info.xy,float2(.00001,.00001)); \
        float3 color=cGroundColors[I].rgb; \
        [branch] if(info.w>0) { \
            float3 projected=0; \
            [branch] if(axis.x>0) projected+=axis.x*gGroundTextures[I].SampleGrad(gTextureSampler,pos.zy/tile,dx.zy/tile,dy.zy/tile).rgb; \
            [branch] if(axis.y>0) projected+=axis.y*gGroundTextures[I].SampleGrad(gTextureSampler,pos.xz/tile,dx.xz/tile,dy.xz/tile).rgb; \
            [branch] if(axis.z>0) projected+=axis.z*gGroundTextures[I].SampleGrad(gTextureSampler,pos.xy/tile,dx.xy/tile,dy.xy/tile).rgb; \
            color*=projected; \
        } \
        result+=color*(W); \
    }
    GROUND_LAYER(0,w0.x)
    GROUND_LAYER(1,w0.y)
    GROUND_LAYER(2,w0.z)
    GROUND_LAYER(3,w0.w)
    GROUND_LAYER(4,w1.x)
    GROUND_LAYER(5,w1.y)
    GROUND_LAYER(6,w1.z)
    GROUND_LAYER(7,w1.w)
    GROUND_LAYER(8,w2.x)
    GROUND_LAYER(9,w2.y)
    GROUND_LAYER(10,w2.z)
    GROUND_LAYER(11,w2.w)
    GROUND_LAYER(12,w3.x)
    GROUND_LAYER(13,w3.y)
    GROUND_LAYER(14,w3.z)
    GROUND_LAYER(15,w3.w)
    GROUND_LAYER(16,w4.x)
#undef GROUND_LAYER
    return result;
}
#endif
#ifdef CRASHOUT_TERRAIN_FOLIAGE
SamplerState gFoliageClampSampler : register(s2);
#endif
#ifdef CRASHOUT_TERRAIN
Texture2DArray gTerrainSplat : register(t7);
#endif
float4 main(PixelInput input, bool frontFace : SV_IsFrontFace) : SV_TARGET
{
#ifdef CRASHOUT_TERRAIN
    // Texel-centred coordinates keep shared edge samples identical.
    uint splatWidth,splatHeight,splatSlices;
    gTerrainSplat.GetDimensions(splatWidth,splatHeight,splatSlices);
    float2 splatSize=max(float2(splatWidth,splatHeight),float2(1,1));
    float2 blendUV = (saturate(input.tex)*(splatSize-1.0)+0.5)/splatSize;
    float3 base = GroundColor(input.localPosition,input.localNormal,
        gTerrainSplat.Sample(gTextureSampler,float3(blendUV,0)),
        gTerrainSplat.Sample(gTextureSampler,float3(blendUV,1)),
        gTerrainSplat.Sample(gTextureSampler,float3(blendUV,2)),
        gTerrainSplat.Sample(gTextureSampler,float3(blendUV,3)),
        gTerrainSplat.Sample(gTextureSampler,float3(blendUV,4)));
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
        float3 ground=GroundColor(input.foliageAnchor.xyz,input.foliageGroundNormal,input.foliageWeights,input.foliageWeights1,
            input.foliageWeights2,input.foliageWeights3,input.foliageWeights4);
#else
        float3 ground=GroundColor(float3(cGroundAnchor.x,0,cGroundAnchor.y),float3(0,1,0),cGroundWeights[0],cGroundWeights[1],
            cGroundWeights[2],cGroundWeights[3],cGroundWeights[4]);
#endif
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
    // Masked foliage draws in the opaque pass, with depth writes and two-sided normals.
    if (cSurface.w > 0.0f)
    {
        clip(albedo.a - cSurface.w);
        if (!frontFace) normal = -normal;
    }
    float3 lit = cUnlit ? albedo.rgb : CalculateLighting(input.worldPosition,normal,albedo.rgb,roughness,metallic,ao);
    return float4(lit+emission,cTransparent ? albedo.a : 1);
#endif
#endif
}
