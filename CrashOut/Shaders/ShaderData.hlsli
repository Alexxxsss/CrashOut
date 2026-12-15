// Object constants: vertex shader b0.
cbuffer ObjectBuffer : register(b0)
{
    matrix cModelViewProjection;
    matrix cWorld;
    matrix cWorldInverseTranspose;
};

struct VertexInput
{
    float3 position : POSITION;
    float2 tex : TEXTURE;
    float3 normal : NORMAL;
};

struct PixelInput
{
    float4 position : SV_POSITION;
    float2 tex : TEXTURE;
    float3 worldPosition : TEXCOORD0;
    float3 worldNormal : TEXCOORD1;
    float3 localPosition : TEXCOORD2;
#ifdef CRASHOUT_TERRAIN
    // Interpolate the smooth, terrain-local normal for triplanar projection.
    float3 localNormal : TEXCOORD9;
#endif
#ifdef CRASHOUT_FOLIAGE_INSTANCED
    nointerpolation float4 foliageWeights : TEXCOORD3;
    nointerpolation float4 foliageAnchor : TEXCOORD4;
    nointerpolation float4 foliageWeights1 : TEXCOORD5;
    nointerpolation float4 foliageWeights2 : TEXCOORD6;
    nointerpolation float4 foliageWeights3 : TEXCOORD7;
    nointerpolation float4 foliageWeights4 : TEXCOORD8;
    nointerpolation float3 foliageGroundNormal : TEXCOORD10;
#endif
};

SamplerState gTextureSampler : register(s0);
Texture2D gTextureDiffuse : register(t0);

// Lighting constants: pixel shader b1. Must match LightingSystem.cpp exactly.
struct DirectionalLightData
{
    float4 direction;
    float4 colorIntensity;
};
struct PointLightData
{
    float4 positionRange;
    float4 colorIntensity;
};
struct SpotLightData
{
    float4 positionRange;
    float4 directionInner;
    float4 colorOuter;
    float4 intensityPad;
};

cbuffer LightBuffer : register(b1)
{
    float4 cAmbient;
    uint cDirectionalCount;
    uint cPointCount;
    uint cSpotCount;
    uint cPadding;
    DirectionalLightData cDirectionalLights[1];
    PointLightData cPointLights[8];
    SpotLightData cSpotLights[4];
};


// Directional shadow map. PS slot b2, texture t1, comparison sampler s1.
cbuffer ShadowBuffer : register(b2)
{
    matrix cShadowViewProjection;
    float4 cShadowSettings; // x: shadows enabled, y: depth comparison bias
};
Texture2D<float> gShadowMap : register(t1);
SamplerComparisonState gShadowSampler : register(s1);

// Shared material contract, also available to custom VS/PS shaders.
cbuffer MaterialBuffer : register(b3)
{
    float4 cBaseColor;
    float4 cEmission;
    float4 cSurface; // normal strength, roughness, metallic, alpha cutoff (0 = disabled)
    float4 cCameraPosition;
    float4 cCustomParameters;
    uint cTextureFlags; // albedo, normal, roughness, metallic, AO, emission
    uint cTransparent;
    uint cUnlit;
    uint cMaterialPadding;
    float4 cUVTileSize; // x/y: UV units per texture repeat
};
Texture2D gNormalMap : register(t2);
Texture2D gRoughnessMap : register(t3);
Texture2D gMetallicMap : register(t4);
Texture2D gOcclusionMap : register(t5);
Texture2D gEmissiveMap : register(t6);
