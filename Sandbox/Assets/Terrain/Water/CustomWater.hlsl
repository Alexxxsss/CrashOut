struct PixelInput
{
    float4 position : SV_POSITION;
    float2 tex : TEXTURE;
    float3 worldPosition : TEXCOORD0;
    float3 worldNormal : TEXCOORD1;
    float3 localPosition : TEXCOORD2;
};

cbuffer WaterBuffer : register(b4)
{
    float4 cWaterTimeLevel; // x: time (sec), y: water level (local Y), z: style, w: opacity
    float4 cWaterWaves;     // x: wave height, y: wave speed, z: wave scale, w: foam width
    float4 cWaterBounds;    // x: terrain width, y: terrain depth, z: min height, w: max height
    float4 cWaterShallow;   // rgb: shallow color, w: hasHeightmap (0/1)
    float4 cWaterDeep;      // rgb: deep color, w: extendEnabled (0/1)
    float4 cWaterFoam;      // rgb: foam color, w: extendRange
    float4 cWaterEye;       // xyz: camera world position, w: 0
};

SamplerState gTextureSampler : register(s0);
Texture2D<float> gWaterHeightmap : register(t8);

float4 main(PixelInput input) : SV_Target
{
    float depth = 8.0;
    if (cWaterShallow.w > 0.5 && cWaterBounds.x > 0.001 && cWaterBounds.y > 0.001)
    {
        float2 uv = input.localPosition.xz / cWaterBounds.xy;
        if (uv.x >= 0.0 && uv.x <= 1.0 && uv.y >= 0.0 && uv.y <= 1.0)
        {
            depth = max(0.0, cWaterTimeLevel.y - gWaterHeightmap.SampleLevel(gTextureSampler, uv, 0));
        }
    }
    float t = saturate(1.0 - exp(-depth * 0.25));
    float3 color = lerp(cWaterShallow.rgb, cWaterDeep.rgb, t);
    float foam = (cWaterShallow.w > 0.5) ? (1.0 - smoothstep(0.0, max(0.05, cWaterWaves.w), depth)) : 0.0;
    color = lerp(color, cWaterFoam.rgb, foam * 0.85);
    return float4(color, saturate(max(foam, cWaterTimeLevel.w)));
}
