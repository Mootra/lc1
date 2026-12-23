import frame_uniforms;

struct VSInput {
    float3 position;
    float3 normal;
    float3 color;
    float2 uv;
    float4 tangent;
};

VSInput skin_vertex(VSInput input, float *m)
{
    // One column-major affine transform for each group of identical skin weights.
    // Scalar addressing matches GLM's 12-float mat4x3 without vec3 padding.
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
    return input;
}

struct VSOutput {
    float4 pos : SV_Position;
    float3 world_position;
    float2 uv;
    float3 color;
    float3 world_normal;
    float4 world_tangent;
};

VSOutput mesh_vertex(VSInput input, uint camera_index, uint object_index)
{
    ConstantBuffer<CameraData> camera = ResourceDescriptorHeap[camera_index];
    ConstantBuffer<ObjectData> object_data = ResourceDescriptorHeap[object_index];
    VSOutput output;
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

// Flat geometry is unindexed. Three consecutive positions share one face record.
VSOutput flat_vertex(float3 position, uint vertex, float *faces, uint camera, uint object)
{
    uint base = (vertex / 3u) * 6u;
    VSInput input;
    input.position = position;
    input.normal = float3(faces[base], faces[base + 1u], faces[base + 2u]);
    input.color = float3(faces[base + 3u], faces[base + 4u], faces[base + 5u]);
    input.uv = 0;
    input.tangent = 0;
    return mesh_vertex(input, camera, object);
}
