import frame_uniforms;
import mesh_vertex;
import lights;
import shadow_values;
import modules.pbr;
#include "generated/modules/material.slang"
import modules.normal;
import ddgi_screen;

struct PushData {
    uint camera_index; // view projection
    uint lights_index;
    uint object_data_index; // model
    uint material_index;
    uint shadow_visibility_index;
    uint diffuse_gi_index;
    uint *skin_groups;
    float *skin_transforms;
    float *flat_faces;
};

[[vk::push_constant]]
PushData frame_buffer;

[shader("vertex")]
VSOutput vertMain(VSInput input, uint vertex : SV_VertexID)
{
    if (frame_buffer.skin_groups != nullptr) {
        // One column-major affine transform for each group of identical skin weights.
        // Scalar addressing matches GLM's 12-float mat4x3 without vec3 padding.
        uint offset = 12u * frame_buffer.skin_groups[vertex];
        float *m = frame_buffer.skin_transforms + offset;
        float3 x = float3(m[0], m[1], m[2]);
        float3 y = float3(m[3], m[4], m[5]);
        float3 z = float3(m[6], m[7], m[8]);
        float3 t = float3(m[9], m[10], m[11]);
        input.position = x * input.position.x + y * input.position.y + z * input.position.z + t;

        float3 cofactor = cross(y, z);
        float sign = dot(x, cofactor) < 0.0 ? -1.0 : 1.0;
        input.normal = normalize(sign * (cofactor * input.normal.x + cross(z, x) * input.normal.y +
                                         cross(x, y) * input.normal.z));
        if (input.tangent.w != 0.0) {
            float3 tangent = x * input.tangent.x + y * input.tangent.y + z * input.tangent.z;
            input.tangent = float4(normalize(tangent - input.normal * dot(input.normal, tangent)),
                                   input.tangent.w * sign);
        }
    }
    return mesh_vertex(input, frame_buffer.camera_index, frame_buffer.object_data_index);
}

[shader("vertex")]
VSOutput flatVert(float3 position, uint vertex : SV_VertexID)
{
    return flat_vertex(position, vertex, frame_buffer.flat_faces,
                       frame_buffer.camera_index, frame_buffer.object_data_index);
}

[shader("fragment")]
[earlydepthstencil]
float4 fragMain(VSOutput input, uint sample_index: SV_SampleIndex, bool front: SV_IsFrontFace) : SV_TARGET
{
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
    float3 base_color = saturate(
        material.base_color_texture.Sample(material.base_color_texture_sampler, input.uv).rgb *
        material.base_color_factor.rgb * input.color);
    float4 mr = material.metallic_roughness_texture.Sample(
        material.metallic_roughness_texture_sampler, input.uv);
    float metallic = saturate(material.metallic_factor * mr.b);
    float roughness = saturate(material.roughtness_factor * mr.g);
    float3 surface_normal =
        input.world_normal * rsqrt(max(dot(input.world_normal, input.world_normal), 1e-8));
    if (!front)
        surface_normal = -surface_normal;
    float3 normal = surface_normal;
    // Missing maps and zero scale use the unperturbed mesh normal, with no sample.
    if ((material.flags & 1u) != 0 && material.normal_scale > 0.0)
        normal = mapped_normal(
            surface_normal, input.world_tangent,
            material.normal_texture.Sample(material.normal_texture_sampler, input.uv).rgb,
            material.normal_scale);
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
    // Opaque output; preserve HDR up to the largest finite RGBA16F value.
    return float4(min(color, float3(65504.0)), 1.0);
}

