#include "ShaderData.hlsli"

cbuffer WaterBuffer : register(b4)
{
    float4 cWaterTimeLevel; // x: time (sec), y: water level (local Y), z: style (0..3), w: opacity
    float4 cWaterWaves;     // x: wave height, y: wave speed, z: wave scale, w: foam width
    float4 cWaterBounds;    // x: terrain width, y: terrain depth, z: min height, w: max height
    float4 cWaterShallow;   // rgb: shallow color, w: hasHeightmap (0/1)
    float4 cWaterDeep;      // rgb: deep color, w: extendEnabled (0/1)
    float4 cWaterFoam;      // rgb: foam color, w: extendRange
    float4 cWaterEye;       // xyz: camera world position, w: 0
};

float SampleWaterWave(float2 xz, float time, float scale)
{
    float w = 0.0;
    w += sin(dot(xz, float2(0.82, 0.57)) * scale + time * 1.45) * 0.45;
    w += sin(dot(xz, float2(-0.54, 0.84)) * scale * 1.37 - time * 1.15) * 0.30;
    w += sin(dot(xz, float2(0.28, -0.96)) * scale * 2.13 + time * 2.05) * 0.16;
    w += cos(dot(xz, float2(-0.91, -0.41)) * scale * 0.71 - time * 0.82) * 0.22;
    return w;
}

PixelInput main(VertexInput input)
{
    PixelInput output;

    float time = cWaterTimeLevel.x * cWaterWaves.y;
    float amp = cWaterWaves.x;
    float scale = max(0.01, cWaterWaves.z);
    float2 xz = input.position.xz;

    // Smooth wave height displacement and matching analytical slope normal.
    float h = SampleWaterWave(xz, time, scale) * amp;
    float eps = max(0.25, 0.35 / scale);
    float hx = SampleWaterWave(xz + float2(eps, 0.0), time, scale) * amp;
    float hz = SampleWaterWave(xz + float2(0.0, eps), time, scale) * amp;

    float3 localPos = float3(input.position.x, input.position.y + cWaterTimeLevel.y + h, input.position.z);
    float3 localNormal = normalize(float3(h - hx, eps, h - hz));

    output.position = mul(float4(localPos, 1.0), cModelViewProjection);
    output.worldPosition = mul(float4(localPos, 1.0), cWorld).xyz;
    output.worldNormal = normalize(mul(float4(localNormal, 0.0), cWorldInverseTranspose).xyz);
    output.localPosition = localPos;
    output.tex = input.tex;
    return output;
}
