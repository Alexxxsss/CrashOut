#define CRASHOUT_FOLIAGE_INSTANCED
#include "ShaderData.hlsli"

// Match FoliageInstance in TerrainSystem.cpp. Cached terrain-local data:
// no per-frame world or inverse-transpose matrix for each plant.
struct FoliageInstance
{
    float4 rootYaw;
    float4 scaleWindBillboard; // width/depth, height, wind influence, billboard
    float4 alignment0Radius;   // xyz: ground alignment row, w: CPU culling radius
    float4 alignment1;
    float4 alignment2;
    float4 weights[5];
    float4 groundNormalHeight; // terrain-local normal xyz, unoffset ground height w
};
StructuredBuffer<FoliageInstance> gFoliageInstances : register(t8);

// One update per terrain/view. Shared by the color and shadow passes.
cbuffer FoliageFrameBuffer : register(b5)
{
    float4 cFoliageEyeTime; // local eye xyz, time * wind speed
    float4 cFoliageWind;    // direction cos/sin, strength (0 when off), gust
};

float2 FoliageWind(float2 root, float influence)
{
    float2 result = float2(0, 0);
    if (cFoliageWind.z > 0 && influence > 0)
    {
        float2 dir = cFoliageWind.xy;
        float along = dot(root, dir);
        float across = dot(root, float2(-dir.y, dir.x));
        float t = cFoliageEyeTime.w;
        float wave = sin(t * 2.1 - along * .23 + across * .065);
        float pulse = .5 + .5 * sin(t * .72 - along * .075);
        float amount = cFoliageWind.z * influence;
        float bend = amount * (.40 + .35 * wave + cFoliageWind.w * .45 * pulse);
        float side = amount * .14 * sin(t * 1.5 - along * .13 - across * .19);
        result = dir * bend + float2(-dir.y, dir.x) * side;
    }
    return result;
}

// Same row-vector convention as XMMatrixRotationY.
float3 RotateFoliageY(float3 v,float s,float c)
{
    return float3(v.x*c+v.z*s, v.y, -v.x*s+v.z*c);
}

PixelInput main(VertexInput input, uint instanceID : SV_InstanceID)
{
    FoliageInstance data = gFoliageInstances[instanceID];
    float3 root = data.rootYaw.xyz;
    float3 scale = data.scaleWindBillboard.xyx;
    float s,c;
    if (data.scaleWindBillboard.w > .5)
    {
        // The horizontal normalized camera vector directly supplies yaw sin/cos.
        float2 delta = cFoliageEyeTime.xz-root.xz;
        float lenSq = dot(delta,delta);
        float2 facing = lenSq > 1e-12 ? delta*rsqrt(max(lenSq,1e-12)) : float2(0,1);
        s=facing.x; c=facing.y;
    }
    else sincos(data.rootYaw.w,s,c);

    float3x3 alignment = float3x3(data.alignment0Radius.xyz,data.alignment1.xyz,data.alignment2.xyz);
    float3 p = mul(RotateFoliageY(input.position*scale,s,c),alignment);
    float3 normal = mul(RotateFoliageY(input.normal/scale,s,c),alignment);
    float2 bend = FoliageWind(root.xz,data.scaleWindBillboard.z);
    // Shear the tips while keeping the root fixed. Apply the exact inverse
    // transpose of that shear to normals so lighting follows the deformation.
    p.xz += p.y*bend;
    normal.y -= dot(normal.xz,bend);
    p += root;

    PixelInput output;
    output.position = mul(float4(p,1),cModelViewProjection);
    output.worldPosition = mul(float4(p,1),cWorld).xyz;
    output.worldNormal = mul(float4(normal,0),cWorldInverseTranspose).xyz;
    output.tex = input.tex;
    output.localPosition = input.position;
    output.foliageWeights = data.weights[0];
    output.foliageWeights1 = data.weights[1];
    output.foliageWeights2 = data.weights[2];
    output.foliageWeights3 = data.weights[3];
    output.foliageWeights4 = data.weights[4];
    output.foliageAnchor = float4(root.x,data.groundNormalHeight.w,root.z,0);
    output.foliageGroundNormal = data.groundNormalHeight.xyz;
    return output;
}
