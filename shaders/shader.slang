import modules.triplanar;
import frame_uniforms;
import lights;
import shadow_values;
import modules.pbr;
#include "generated/modules/material.slang"
import modules.normal;
import ddgi_screen;

struct PushData {
    uint frame_buffer_index;
};

[[vk::push_constant]]
PushData push_data;

struct FrameBufferObject {
    float4 sky_radiance;

    uint camera_index; // view projection
    uint lights_index;
    uint object_data_index; // model
    uint material_index;
    uint shadow_visibility_index;
    uint diffuse_gi_index;
};

struct VSInput {
    float3 position;
    float3 normal;
    float3 color;
    float2 uv;
    float4 tangent;
};

struct VSOutput {
    float4 pos : SV_Position;
    float3 world_position;
    float2 uv;
    float3 color;
    float3 world_normal;
    float4 world_tangent;
    float water_depth;
};

[shader("vertex")]
VSOutput vertMain(VSInput input)
{
    ConstantBuffer<FrameBufferObject> frame_buffer =
        ResourceDescriptorHeap[push_data.frame_buffer_index];
    ConstantBuffer<CameraData> camera = ResourceDescriptorHeap[frame_buffer.camera_index];
    ConstantBuffer<ObjectData> object_data = ResourceDescriptorHeap[frame_buffer.object_data_index];
    VSOutput output;
    output.water_depth = 0;
    if (object_data.water_pitch != 0)
        output.water_depth = water_vertex(object_data.water, object_data.water_pitch, object_data.water_layer,
                     object_data.water_layers, object_data.water_blend, input.uv,
                     input.position, input.color, input.normal);
    // Read GLM's stored columns explicitly: whole-matrix loads through heap
    // (untyped Uniform) pointers are mishandled here; see docs/external-defects.md.
    float4 world_position = object_data.model[0] * input.position.x +
                            object_data.model[1] * input.position.y +
                            object_data.model[2] * input.position.z + object_data.model[3];
    float4 view_position = camera.view[0] * world_position.x + camera.view[1] * world_position.y +
                           camera.view[2] * world_position.z + camera.view[3] * world_position.w;
    output.pos = camera.proj[0] * view_position.x + camera.proj[1] * view_position.y +
                 camera.proj[2] * view_position.z + camera.proj[3] * view_position.w;
    output.world_position = world_position.xyz;
    output.uv = input.uv;
    output.color = input.color;
    output.world_normal = (object_data.normal_transform[0].xyz * input.normal.x +
                           object_data.normal_transform[1].xyz * input.normal.y +
                           object_data.normal_transform[2].xyz * input.normal.z);
    float handedness = dot(object_data.model[0].xyz,
                           cross(object_data.model[1].xyz, object_data.model[2].xyz)) < 0.0
                           ? -1.0
                           : 1.0;
    output.world_tangent = float4((object_data.model[0].xyz * input.tangent.x +
                                   object_data.model[1].xyz * input.tangent.y +
                                   object_data.model[2].xyz * input.tangent.z),
                                  input.tangent.w * handedness);
    return output;
}

[shader("fragment")]
[earlydepthstencil]
float4 fragMain(VSOutput input, uint sample_index: SV_SampleIndex) : SV_TARGET
{
    ConstantBuffer<FrameBufferObject> frame_buffer =
        ResourceDescriptorHeap[push_data.frame_buffer_index];
    ConstantBuffer<CameraData> camera = ResourceDescriptorHeap[frame_buffer.camera_index];
    ConstantBuffer<LightsData> lights = ResourceDescriptorHeap[frame_buffer.lights_index];
    // Shader objects have no sampleShadingEnable state. A static SampleId read
    // enables full sample shading; evaluate UVs at that sample for texture detail.
    input.uv = EvaluateAttributeAtSample(input.uv, sample_index);
    Material material = load_material(frame_buffer.material_index);
    uint4 visibility = uint4(0xffffffffu);
    if (frame_buffer.shadow_visibility_index != 0xffffffffu) {
        Texture2D<uint4> shadow_visibility_values = ResourceDescriptorHeap[frame_buffer.shadow_visibility_index];
        visibility = shadow_visibility_values.Load(int3(int2(input.pos.xy), 0));
    }
    float3 surface_normal =
        input.world_normal * rsqrt(max(dot(input.world_normal, input.world_normal), 1e-8));
    float3 normal = surface_normal;
    // Sample the primary plane once, outside projection-dependent control flow.
    bool projected = material.triplanar_scale > 0;
    float3 p = input.world_position * material.triplanar_scale;
    float2 masks = 0;
    if (projected)
        masks = ground_masks(material.metallic_roughness_texture, material.metallic_roughness_texture_sampler, p);
    float2 primary = projected ? float2(p.x, -p.z) : input.uv;
    float4 albedo = material.base_color_texture.Sample(material.base_color_texture_sampler, primary);
    float4 mr = material.metallic_roughness_texture.Sample(
        material.metallic_roughness_texture_sampler, primary);
    float3 w = projection_weights(surface_normal);
    if (projected) {
        albedo = projected_texture(material.base_color_texture, material.base_color_texture_sampler,
                                   albedo, p, w);
        mr = projected_texture(material.metallic_roughness_texture,
                               material.metallic_roughness_texture_sampler, mr, p, w);
        ground_finish(masks, input.color, surface_normal, albedo, mr);
    }
    if ((material.flags & 1u) != 0 && material.normal_scale > 0.0) {
        float3 texel = material.normal_texture.Sample(material.normal_texture_sampler, primary).rgb;
        if (projected)
            normal = projected_normal(material.normal_texture, material.normal_texture_sampler,
                                      texel, p, w, surface_normal, material.normal_scale);
        else
            normal = mapped_normal(surface_normal, input.world_tangent, texel, material.normal_scale);
    }
    ConstantBuffer<ObjectData> surface = ResourceDescriptorHeap[frame_buffer.object_data_index];
    float foam_coverage = 0;
    if (surface.water_pitch != 0) {
        float2 p = input.world_position.xz;
        float t = surface.water_time;
        float2 ripple = float2(sin(dot(p, float2(5, 9)) + t * 2.3),
                               cos(dot(p, float2(12, -4)) - t * 1.7));
        float rapid = 1.0 - smoothstep(0.62, 0.99, surface_normal.y);
        // Height is a continuous downstream coordinate, even around bends.
        float drop = input.world_position.y + 1.8 * t;
        float2 eddy = float2(p.x + 0.17 * sin(3.1 * p.y + drop),
                            p.y + 0.11 * cos(4.3 * p.x + 2.1 * drop));
        float foam = sin(6.1 * drop + 2.7 * eddy.x + 3.3 * sin(6.2 * eddy.y)) +
                     cos(9.7 * eddy.y + 3.2 * drop + 2.5 * sin(5.1 * eddy.x)) +
                     0.65 * sin(18.0 * eddy.y - 8.3 * eddy.x + 9.1 * drop);
        foam_coverage = rapid * (0.13 + 0.77 * smoothstep(-0.4, 2.3, foam));
        input.color = lerp(input.color, float3(0.58, 0.78, 0.82), foam_coverage);
        normal = normalize(normal + float3(ripple.x, 0, ripple.y) * (0.065 + 0.14 * rapid));
    }
    float3 base_color = saturate(albedo.rgb * material.base_color_factor.rgb * input.color);
    float metallic = saturate(material.metallic_factor * mr.b);
    float roughness = saturate(material.roughtness_factor * mr.g);
    float3 to_view = camera.position.xyz - input.world_position;
    float3 view_direction = to_view * rsqrt(max(dot(to_view, to_view), 1e-8));
    // Direct lighting until IBL is added. Emission is independent of shadows.
    float3 color =
        material.emissive_texture.Sample(material.emissive_texture_sampler, input.uv).rgb *
        material.emissive_factor;
    if (frame_buffer.diffuse_gi_index != 0xffffffffu) {
        float3 irradiance = ddgi_screen_irradiance(frame_buffer.diffuse_gi_index,
                                                 input.pos.xy, input.world_position, surface_normal);
        color += irradiance * base_color * (1.0 - metallic) / 3.14159265359;
    }
    else {
        // Cosine-weighted integral of a uniform upper hemisphere, divided by pi.
        float sky_fraction = 0.5 * (1.0 + normal.y);
        color += frame_buffer.sky_radiance.rgb * sky_fraction * base_color * (1.0 - metallic);
    }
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
        float n_dot_l = saturate(dot(normal, sample.direction));
        // Visibility uses the unperturbed normal. Do not let a normal map light
        // the back of that surface using a skipped/default-white shadow value.
        if (!any(sample.radiance > 0.0) || n_dot_l <= 0.0 ||
            dot(surface_normal, sample.direction) <= 0.0 ||
            dot(surface_normal, view_direction) <= 0.0)
            continue;

        float3 brdf =
            evaluate_pbr(base_color, metallic, roughness, normal, view_direction, sample.direction);
        color += unpack_visibility(visibility, i) * sample.radiance * brdf * n_dot_l;
    }

    if (camera.fog_radiance.w > 0) {
        float distance = length(to_view);
        float amount = smoothstep(camera.fog_distances.x, camera.fog_distances.y, distance);
        color = lerp(color, camera.fog_radiance.rgb, amount);
    }
    float opacity = 1;
    if (surface.water_pitch != 0) {
        // Beer attenuation along the approximate view path through the column.
        float cosine = saturate(dot(normal, view_direction));
        float path = input.water_depth / max(0.23, cosine);
        float reflection = 0.02 + 0.98 * pow(1.0 - cosine, 5.0);
        float transmission = exp(-0.92 * path) * (1.0 - reflection);
        opacity = 1.0 - 0.88 * transmission * (1.0 - foam_coverage);
        color += frame_buffer.sky_radiance.rgb * reflection;
    }
    return float4(min(color, float3(65504.0)), opacity);
}

