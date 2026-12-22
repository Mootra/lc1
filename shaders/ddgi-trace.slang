import scene_trace;
import modules.triplanar;
import ddgi_emission;
import ddgi_common;
import frame_uniforms;
import lights;
import ray_shadows;

[[vk::push_constant]] uint ddgi_index;

[shader("vertex")]
float4 ddgiVert(uint id : SV_VertexID) : SV_Position
{
    float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * 2.0 - 1.0, 0, 1);
}

[shader("fragment")]
float4 ddgiTrace(float4 pixel : SV_Position) : SV_Target
{
    ConstantBuffer<DdgiData> data = ResourceDescriptorHeap[ddgi_index];
    uint cascade = uint(pixel.x) / data.emission_info.y;
    if (uint(pixel.y) >= data.update[cascade].y)
        return float4(0);
    uint ray_index = uint(pixel.x) % data.emission_info.y;
    uint probe = data.update[cascade].x + uint(pixel.y);
    float3 origin = data.origin_spacing[cascade].xyz + float3(ddgi_probe_coord(probe)) * data.origin_spacing[cascade].w;
    if (ray_index >= data.resolve.w)
        return ddgi_emission(ddgi_index, ray_index - data.resolve.w, origin, false, float3(0));
    float3 direction = ddgi_ray_direction(ddgi_index, ray_index);
    return trace_scene(data.scene, data.geometry, data.outputs.z, origin, direction,
                       16.0 * data.origin_spacing[cascade].w, data.sky_radiance.rgb,
                       float3(0), false, true, float4(0), 0);
}
