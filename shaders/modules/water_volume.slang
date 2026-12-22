static const float3 water_absorption_rgb = float3(0.085, 0.043, 0.038);

// Integrate single scattering along the submerged segment, with visibility
// sampled towards the first directional light. Distance is in metres.
float3 in_water(float3 origin, float3 direction, float distance, float3 incoming)
{
    ConstantBuffer<FrameBufferObject> frame = ResourceDescriptorHeap[push_data.frame_buffer_index];
    float3 absorption = water_absorption_rgb * frame.water_optics.x;
    float sigma = frame.water_budget.y > 0 ? frame.water_optics.y : 0;
    float3 extinction = absorption + sigma;
    float3 transmission = exp(-extinction * distance);
    float3 result = incoming * transmission;
    if (sigma <= 0 || distance <= 0) return result;
    ConstantBuffer<LightsData> lights = ResourceDescriptorHeap[frame.lights_index];
    for (uint l = 0; l < min(lights.count, 10u); ++l) {
        if (lights.lights[l].type != 0 || lights.lights[l].intensity <= 0) continue;
        float3 sun = -lights.lights[l].direction;
        if (sun.y <= 0) continue;
        float cosine = dot(direction, sun);
        float phase = (1 - 0.35 * 0.35) / (12.56637 * pow(1.1225 - 0.7 * cosine, 1.5));
        float ds = min(distance, 12.0) / frame.water_budget.y;
        float3 integral = 0;
        RaytracingAccelerationStructure scene = RaytracingAccelerationStructure(frame.scene);
        for (uint i = 0; i < frame.water_budget.y; ++i) {
            float d = (i + 0.5) * ds;
            float3 p = origin + direction * d;
            float visible = frame.shadow_visibility_index == 0xffffffffu ? 1.0 :
                trace_shadow_visibility(scene, p, sun, 1e7);
            float light_path = abs(origin.y - p.y) / max(sun.y, 0.18);
            integral += visible * exp(-extinction * (d + light_path));
        }
        result += integral * (ds * sigma * phase * lights.lights[l].intensity) * lights.lights[l].color;
        break;
    }
    return result;
}
