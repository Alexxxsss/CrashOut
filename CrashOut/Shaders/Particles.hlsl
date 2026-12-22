cbuffer ParticleCamera : register(b0)
{
    row_major float4x4 projection;
};

Texture2D particleTexture : register(t0);
SamplerState particleSampler : register(s0);

struct Instance
{
    float3 center : POSITION; // View space.
    float2 size : SIZE;
    float4 color : COLOR;
    float rotation : ROTATION;
    float textured : TEXTURED;
};

struct Varyings
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float4 color : COLOR;
    nointerpolation float textured : TEXCOORD1;
};

Varyings VSMain(Instance particle, uint vertex : SV_VertexID)
{
    // Six generated vertices per instance; there is no static quad mesh.
    static const float2 corners[6] = {
        float2(-0.5,  0.5), float2( 0.5,  0.5), float2(-0.5, -0.5),
        float2(-0.5, -0.5), float2( 0.5,  0.5), float2( 0.5, -0.5)
    };
    float2 corner = corners[vertex];
    float2 scaled = corner * particle.size;
    float s, c;
    sincos(particle.rotation, s, c);
    float2 offset = float2(c*scaled.x-s*scaled.y, s*scaled.x+c*scaled.y);
    Varyings output;
    output.position = mul(float4(particle.center + float3(offset, 0), 1), projection);
    output.uv = float2(corner.x+0.5, 0.5-corner.y);
    output.color = particle.color;
    output.textured = particle.textured;
    return output;
}

float4 PSMain(Varyings input) : SV_Target
{
    float4 mask;
    if (input.textured > 0.5)
        mask = particleTexture.Sample(particleSampler, input.uv);
    else
    {
        float radius = length(input.uv*2-1);
        mask = float4(1, 1, 1, 1-smoothstep(0.15, 1.0, radius));
    }
    return input.color * mask;
}
