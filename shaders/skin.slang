import mesh_vertex;

// Use scalar pointers for the packed 60-byte Vertex layout also read by DDGI.
struct SkinInput {
    float *source;
    float *destination;
    uint *groups;
    float *transforms;
    uint count;
    uint first;
};

[[vk::push_constant]]
SkinInput skin;

[shader("compute")]
[numthreads(64, 1, 1)]
void skinMain(uint3 tid : SV_DispatchThreadID)
{
    uint vertex = skin.first + tid.x;
    if (vertex >= skin.count)
        return;
    float *src = skin.source + 15u * vertex;
    VSInput input;
    input.position = float3(src[0], src[1], src[2]);
    input.normal = float3(src[3], src[4], src[5]);
    input.color = float3(src[6], src[7], src[8]);
    input.uv = float2(src[9], src[10]);
    input.tangent = float4(src[11], src[12], src[13], src[14]);

    VSInput result = skin_vertex(input, skin.transforms + 12u * skin.groups[vertex]);
    float *dst = skin.destination + 15u * vertex;
    for (uint i = 0; i < 3; ++i) {
        dst[i] = result.position[i];
        dst[i + 3] = result.normal[i];
        dst[i + 6] = result.color[i];
    }
    dst[9] = result.uv.x;
    dst[10] = result.uv.y;
    for (uint i = 0; i < 4; ++i)
        dst[i + 11] = result.tangent[i];
}
