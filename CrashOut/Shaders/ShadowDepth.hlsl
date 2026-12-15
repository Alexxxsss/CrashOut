// Shadow vertex shader. Opaque casters need no PS; masked casters also use UVs.
cbuffer ShadowObjectBuffer : register(b0)
{
    matrix cWorldLightViewProjection;
};

struct DepthVertexInput
{
    float3 position : POSITION;
    float2 tex : TEXTURE;
};
struct DepthPixelInput
{
    float4 position : SV_POSITION;
    float2 tex : TEXTURE;
};

DepthPixelInput main(DepthVertexInput input)
{
    DepthPixelInput output;
    output.position = mul(float4(input.position, 1.0f), cWorldLightViewProjection);
    output.tex = input.tex;
    return output;
}
