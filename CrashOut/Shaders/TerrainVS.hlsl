#define CRASHOUT_TERRAIN
#include "ShaderData.hlsli"

// Dedicated terrain vertex shader leaves the standard mesh shader unchanged.
PixelInput main(VertexInput input)
{
    PixelInput output;
    output.position = mul(float4(input.position,1),cModelViewProjection);
    output.tex = input.tex;
    output.localPosition = input.position;
    output.localNormal = input.normal;
    output.worldPosition = mul(float4(input.position,1),cWorld).xyz;
    output.worldNormal = mul(float4(input.normal,0),cWorldInverseTranspose).xyz;
    return output;
}
