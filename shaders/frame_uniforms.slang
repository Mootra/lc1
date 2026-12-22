import lights;

// Matches CameraData, ObjectData and LightsData in render-data.hpp.
struct CameraData {
    float4x4 view;
    float4x4 proj;
    float4 position;
    float4 fog_radiance;
    float4 fog_distances;
};

struct ObjectData {
    float4x4 model;
    float4x4 normal_transform;
    float4 *water;
    uint water_pitch;
    uint water_layer;
    float water_blend;
    float water_time;
    uint water_layers;
    uint padding;
};

// Return water depth and proximity to a dry bank.
float2 water_vertex(float4 *samples, uint pitch, uint layer, uint layers, float blend,
                  float2 corner, inout float3 position, inout float3 color, inout float3 normal)
{
    uint2 cell = uint2(position.xz) + 1;
    float spacing = position.y;
    uint stride = pitch * pitch;
    float4 center = samples[layer * stride + cell.y * pitch + cell.x];
    if (center.z == 0) {
        position = float3(0);
        return 0;
    }

    uint2 origin = cell + uint2(corner) - 1;
    float2 edge = 0;
    float level = 0;
    float depth = 0;
    float count = 0;
    float2 gradient = 0;
    bool open = frac(center.w) > 0;
    [unroll]
    for (uint k = 0; k < 4; ++k) {
        uint2 offset = uint2(k & 1, k >> 1);
        uint2 neighbour = origin + offset;
        uint index = neighbour.y * pitch + neighbour.x;
        for (uint l = 0; l < layers; ++l) {
            float4 s = samples[index + l * stride];
            if (s.z == 0) break;
            // Open-air rapids can drop several grid steps between samples.
            // Never weld them to a separate pool under the cave roof.
            if (abs(s.y - center.y) >= spacing && (!open || frac(s.w) == 0)) continue;
            float h = lerp(s.x, s.y, blend);
            level += h;
            gradient += (float2(offset) - 0.5) * h;
            depth += s.z;
            edge += 0.5 - float2(offset);
            count += 1;
            break;
        }
    }
    // Round exposed convex corners and fill concave notches. Every cell
    // sharing the corner sees the same four samples, including page borders.
    float reach = count == 1 ? 0.42 : (count == 3 ? 1.22 : 0.95 / count);
    float2 xz = (float2(origin) - 0.5 + edge * reach) * spacing;
    position = float3(xz.x, level / count, xz.y);
    gradient = (gradient + edge * (level / count)) * (4.0 / (count * spacing));
    normal = normalize(float3(-gradient.x, 1, -gradient.y));
    color = lerp(float3(0.055, 0.28, 0.255), float3(0.012, 0.115, 0.16),
                 smoothstep(0.0, 1.0, depth / count));
    return float2(depth / count, saturate((4.0 - count) * 0.5));
};

struct LightsData {
    uint count;
    Light lights[10];
};
