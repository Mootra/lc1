import frame_uniforms;
import lights;
import ray_shadows;
import shadow_values;

// ResourceDescriptorHeap
struct ShadowTraceData {
    uint surface;
    uint receivers;
    uint lights;
    uint temporal;
    uint64_t scene;
};
[[vk::push_constant]] ConstantBuffer<ShadowTraceData> pass_data;

[shader("compute")]
[numthreads(8, 8, 1)]
void traceMain(uint3 id : SV_DispatchThreadID)
{
    Texture2D<float4> surface = ResourceDescriptorHeap[pass_data.surface];
    RWTexture2D<uint4> receivers = ResourceDescriptorHeap[pass_data.receivers];
    uint width, height;
    surface.GetDimensions(width, height);
    uint2 pixel = id.xy;
    if (pixel.x >= width || pixel.y >= height)
        return;

    // Each thread reads and replaces only its own pixel. Uncovered centers
    // retain the fully lit clear value for MSAA edge samples.
    uint4 receiver = receivers[pixel];
    if (receiver.w == 0)
        return;
    float3 position = surface.Load(int3(pixel, 0)).xyz;
    float3 normal = asfloat(receiver.xyz);
    ConstantBuffer<LightsData> lights = ResourceDescriptorHeap[pass_data.lights];
    ConstantBuffer<TemporalShadowData> temporal = ResourceDescriptorHeap[pass_data.temporal];
    RaytracingAccelerationStructure shadow_scene = RaytracingAccelerationStructure(pass_data.scene);
    uint4 visibility = uint4(0xffffffffu);
    for (uint i = 0; i < min(lights.count, 10u); ++i) {
        // Read fields before passing the light by value: nested arrays read
        // through a heap ConstantBuffer are mishandled; see docs/external-defects.md.
        Light light;
        light.position = lights.lights[i].position;
        light.type = lights.lights[i].type;
        light.direction = lights.lights[i].direction;
        light.radius = lights.lights[i].radius;
        light.color = lights.lights[i].color;
        light.intensity = lights.lights[i].intensity;
        light.spot_angles = lights.lights[i].spot_angles;
        light.shadow_sample_count = lights.lights[i].shadow_sample_count;
        light.range = lights.lights[i].range;
        LightSample sample = sample_light(light, position);
        if (!any(sample.radiance > 0.0) || dot(normal, sample.direction) <= 0.0)
            continue;
        float value =
            shadow_visibility(shadow_scene, position, normal, light, sample.direction,
                              pixel, i, temporal.frame_info.y);
        pack_visibility(visibility, i, value);
    }
    visibility.z = (visibility.z & 65535u) | (receiver.w & 0xffff0000u);
    visibility.w = receiver.w & 1u;
    receivers[pixel] = visibility;
}
