// Compute skinning for the engine's existing position/UV/normal vertex format.
// The output is consumed unchanged by main, custom and shadow vertex shaders.
struct SourceVertex
{
    float3 position;
    float2 uv;
    float3 normal;
};

struct Influence
{
    uint binding;
    float weight;
};

struct SkinMatrix
{
    row_major float4x4 position;
    row_major float4x4 normal;
};

StructuredBuffer<SourceVertex> SourceVertices : register(t0);
StructuredBuffer<uint2> InfluenceRanges : register(t1);
StructuredBuffer<Influence> Influences : register(t2);
StructuredBuffer<SkinMatrix> Palette : register(t3);
RWByteAddressBuffer SkinnedVertices : register(u0);

[numthreads(64, 1, 1)]
void main(uint3 group : SV_GroupID, uint3 localId : SV_GroupThreadID)
{
    uint index = (group.y * 65535 + group.x) * 64 + localId.x;
    uint count, stride;
    SourceVertices.GetDimensions(count, stride);
    if (index >= count)
        return;

    SourceVertex source = SourceVertices[index];
    uint2 range = InfluenceRanges[index];
    float3 position = 0;
    float3 normal = 0;
    [loop] for (uint i = 0; i < range.y; ++i)
    {
        Influence influence = Influences[range.x + i];
        SkinMatrix bone = Palette[influence.binding];
        float4 p = mul(float4(source.position, 1), bone.position);
        position += (p.xyz / p.w) * influence.weight;
        normal += mul(float4(source.normal, 0), bone.normal).xyz * influence.weight;
    }
    normal = dot(normal, normal) > 1e-12 ? normalize(normal) : source.normal;

    uint address = index * 32;
    SkinnedVertices.Store3(address, asuint(position));
    SkinnedVertices.Store2(address + 12, asuint(source.uv));
    SkinnedVertices.Store3(address + 20, asuint(normal));
}
