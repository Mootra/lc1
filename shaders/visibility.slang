import frame_uniforms;
import mesh_vertex;
import lights;
import ray_shadows;
import octahedral;
import shadow_values;

// SamplerDescriptorHeap
// ResourceDescriptorHeap

struct VisibilityPushData {
    uint camera;
    uint lights;
    uint object;
    uint temporal;
    uint64_t scene;
    uint surface_id;
    uint moving;
};
[[vk::push_constant]] ConstantBuffer<VisibilityPushData> pass_data;

[shader("vertex")]
VSOutput vertMain(VSInput input)
{
    return mesh_vertex(input, pass_data.camera, pass_data.object);
}

// Single-sampled raster pass: cache visibility at pixel frequency, 8 bits per light.
// The MSAA material pass reuses these values instead of tracing per sample.
[shader("fragment")]
[earlydepthstencil]
ShadowOutput visibilityMain(VSOutput input)
{
    ConstantBuffer<LightsData> lights = ResourceDescriptorHeap[pass_data.lights];
    ConstantBuffer<TemporalShadowData> temporal = ResourceDescriptorHeap[pass_data.temporal];
    RaytracingAccelerationStructure shadow_scene = RaytracingAccelerationStructure(pass_data.scene);
    float3 normal =
        input.world_normal * rsqrt(max(dot(input.world_normal, input.world_normal), 1e-8));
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
        light.padding = 0;
        LightSample sample = sample_light(light, input.world_position);
        if (!any(sample.radiance > 0.0) || dot(normal, sample.direction) <= 0.0)
            continue;
        float value =
            shadow_visibility(shadow_scene, input.world_position, normal, light, sample.direction,
                              uint2(input.pos.xy), i, temporal.frame_info.y);
        pack_visibility(visibility, i, value);
    }
    visibility.z = (visibility.z & 65535u) | (pass_data.surface_id << 16);
    visibility.w = pass_data.moving;
    ShadowOutput output;
    output.visibility = visibility;
    output.surface = float4(input.world_position, pack_normal(normal));
    return output;
}

[shader("fragment")]
[earlydepthstencil]
ShadowOutput surfaceMain(VSOutput input)
{
    ShadowOutput output;
    output.visibility = uint4(0xffffffffu);
    float3 normal = input.world_normal * rsqrt(max(dot(input.world_normal, input.world_normal), 1e-8));
    output.surface = float4(input.world_position, pack_normal(normal));
    return output;
}
