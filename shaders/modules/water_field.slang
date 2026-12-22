// Same two float4 rows as WaterField::Sample. Multiple cave layers may share a key.
struct WaterSample {
    float4 position;
    float4 motion;
};

WaterSample water_at(WaterSample *cells, uint mask, int2 cell, float y, bool include_dry)
{
    uint slot = ((uint(cell.x) * 73856093u) ^ (uint(cell.y) * 19349663u)) & mask;
    WaterSample best = {float4(0), float4(0)};
    // Regional river surfaces can be visible without a fine water field.
    if (mask == 0) return best;
    float distance = 1e20;
    [loop]
    for (uint i = 0; i <= mask; ++i) {
        WaterSample s = cells[slot];
        if (s.position.w == 0) break;
        if (all(s.position.xy == float2(cell)) && (include_dry || s.motion.z > 0)) {
            float d = abs(y - s.position.z);
            if (d < distance) {
                best = s;
                distance = d;
            }
        }
        slot = (slot + 1u) & mask;
    }
    return best;
}

float wet_bank(WaterSample *cells, uint mask, float3 p)
{
    float2 q = p.xz * 4;
    float wet = 0;
    [unroll]
    for (int i = 0; i < 4; ++i) {
        int2 cell = int2(floor(q)) + int2(i & 1, i >> 1);
        WaterSample s = water_at(cells, mask, cell, p.y, true);
        float dz = p.y - s.position.z;
        float proximity = (1 - smoothstep(0.03, 0.36, dz)) * smoothstep(-0.48, -0.08, dz);
        // A neighbour must fade to zero before it leaves the four-cell footprint.
        float2 weight = 1 - abs(q - cell);
        wet += s.position.w * proximity * weight.x * weight.y;
    }
    return wet;
}

float2 current_at(WaterSample *cells, uint mask, float3 p)
{
    float2 q = p.xz * 4;
    float2 v = 0;
    [unroll]
    for (int i = 0; i < 4; ++i) {
        int2 cell = int2(floor(q)) + int2(i & 1, i >> 1);
        float2 weight = 1 - abs(q - cell);
        v += water_at(cells, mask, cell, p.y, false).motion.xy * weight.x * weight.y;
    }
    return v;
}
