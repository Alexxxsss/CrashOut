cbuffer SkyConstants : register(b0)
{
    row_major float4x4 inverseViewProjection;
};

struct SkyVertex
{
    float4 position : SV_Position;
    float3 direction : TEXCOORD0;
};

SkyVertex VSMain(uint id : SV_VertexID)
{
    SkyVertex output;
    float2 ndc = float2(id == 2 ? 3.0 : -1.0, id == 1 ? 3.0 : -1.0);
    output.position = float4(ndc, 1.0, 1.0);
    output.direction = mul(float4(ndc, 1.0, 1.0), inverseViewProjection).xyz;
    return output;
}

TextureCube cubeMap : register(t0);
Texture2D panorama : register(t2);
SamplerState skySampler : register(s0);

float4 PSCube(SkyVertex input) : SV_Target
{
    return float4(cubeMap.Sample(skySampler, normalize(input.direction)).rgb, 1.0);
}

float4 PSPanorama(SkyVertex input) : SV_Target
{
    float3 direction = normalize(input.direction);
    float2 uv = float2(0.5 + atan2(direction.x, direction.z) / 6.28318530718,
        acos(clamp(direction.y, -1.0, 1.0)) / 3.14159265359);

    // Avoid a 2x2-quad mipmap seam where atan2 wraps from 1.0 back to 0.0.
    float2 dx = ddx(uv);
    float2 dy = ddy(uv);
    dx.x = frac(dx.x + 0.5) - 0.5;
    dy.x = frac(dy.x + 0.5) - 0.5;

    return float4(panorama.SampleGrad(skySampler, uv, dx, dy).rgb, 1.0);
}
