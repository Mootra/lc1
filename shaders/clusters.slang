import frame_uniforms;

struct ClusterInputs {
    uint camera;
    uint lights;
};
[[vk::push_constant]] ConstantBuffer<ClusterInputs> inputs;

// One writer per 32-light mask. The cluster's enclosing view-space box is
// conservative even for lights crossing the near plane or outside the viewport.
[shader("compute")]
[numthreads(8, 8, 1)]
void clusterMain(uint3 id : SV_DispatchThreadID)
{
    if (id.y >= cluster_dim.y) return;
    ConstantBuffer<CameraData> camera = ResourceDescriptorHeap[inputs.camera];
    ConstantBuffer<LightsData> lights = ResourceDescriptorHeap[inputs.lights];
    uint word = id.z / cluster_dim.z;
    uint z = id.z % cluster_dim.z;
    float nearZ = z == 0 ? 0 : exp2(float(z) * 0.5 - 2);
    float farZ = z == cluster_dim.z - 1 ? 1e10 : exp2(float(z + 1) * 0.5 - 2);
    float2 scale = 1 / float2(camera.proj[0].x, camera.proj[1].y);
    float2 a = (float2(id.xy) * 2 / cluster_dim.xy - 1) * scale;
    float2 b = (float2(id.xy + 1) * 2 / cluster_dim.xy - 1) * scale;
    float2 lo = min(a, b), hi = max(a, b);
    float3 lower = float3(min(lo * nearZ, lo * farZ), nearZ);
    float3 upper = float3(max(hi * nearZ, hi * farZ), farZ);
    uint mask = 0;
    for (uint i = word * 32; i < min(lights.count, (word + 1) * 32); ++i) {
        float3 p = lights.lights[i].position;
        float3 v = camera.view[0].xyz * p.x + camera.view[1].xyz * p.y +
                   camera.view[2].xyz * p.z + camera.view[3].xyz;
        v.z = -v.z;
        float3 delta = v - clamp(v, lower, upper);
        float r = lights.lights[i].range;
        if (lights.lights[i].type == 0 || dot(delta, delta) <= r * r)
            mask |= 1u << (i & 31u);
    }
    lights.clusters[word * cluster_dim.x * cluster_dim.y * cluster_dim.z +
                    cluster_index(uint3(id.xy, z))] = mask;
}
