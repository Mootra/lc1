// Integrate single scattering along the submerged segment, with visibility
// sampled towards the first directional light. Distance is in metres.
float3 in_water(float3 origin, float3 direction, float distance, float3 incoming, float3 tint)
{
    ConstantBuffer<FrameBufferObject> frame = ResourceDescriptorHeap[push_data.frame_buffer_index];
    float3 absorption = float3(1.12, 0.52, 0.38) * frame.water_optics.x;
    float sigma = frame.water_budget.y > 0 ? frame.water_optics.y : 0;
    float3 extinction = absorption + sigma;
    float3 transmission = exp(-extinction * distance);
    float3 result = incoming * transmission + tint * (1 - transmission);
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

// Follow the dominant branch at subsequent crossings; evaluate the other
// branch once. The traversal budget bounds work even under total reflection.
float3 water_path(float3 origin, float3 direction, bool submerged, float3 tint,
                  float depth, float4 caustic)
{
    ConstantBuffer<FrameBufferObject> frame = ResourceDescriptorHeap[push_data.frame_buffer_index];
    DdgiGeometry *meshes = (DdgiGeometry *)frame.geometry;
    bool shadows = frame.shadow_visibility_index != 0xffffffffu;
    float3 accumulated = 0;
    float3 weight = 1;
    const float limit = 1024;
    [loop]
    for (uint bounce = 1; bounce <= frame.water_budget.x; ++bounce) {
        float4 hit = trace_scene(frame.scene, meshes, frame.lights_index, origin, direction,
                                 limit, frame.sky_color.rgb, frame.sky_radiance.rgb, true,
                                 shadows, submerged ? caustic : float4(0), frame.water_optics.z);
        float crossing = 0;
        float3 n = 0;
        if (bounce < frame.water_budget.x) {
            // Search the quarter-metre surface field before the opaque hit.
            // Require a sign change between adjacent wet samples, not a dry bank.
            float previous = 0;
            float last_distance = 0;
            float d = 0.2;
            [loop]
            for (int i = 0; i < 14; ++i) {
                if (d >= hit.w || d > 9.6) break;
                float3 p = origin + direction * d;
                WaterSample s = water_at(frame.water_field, frame.water_budget.z,
                                         int2(round(p.xz * 4)), p.y, false);
                float signed_height = (p.y - s.position.z) * (submerged ? -1 : 1);
                if (s.motion.z < 0.005) break;
                if (previous > 0 && signed_height <= 0) {
                    crossing = lerp(last_distance, d, previous / (previous - signed_height));
                    float2 wave = moving_water(p.xz, s.motion.xy, caustic.x).xy * frame.water_optics.z;
                    n = normalize(float3(0.018 * wave.x, 1, 0.018 * wave.y)) * (submerged ? -1 : 1);
                    if (dot(n, direction) >= 0) n = -direction;
                    caustic.zw = s.motion.xy;
                    depth = s.motion.z;
                    break;
                }
                previous = signed_height;
                last_distance = d;
                // Resolve the near field at sub-cell spacing, then take larger
                // steps as the ray moves away from the surface.
                d += d < 0.6 ? 0.2 : clamp(0.2 + abs(signed_height) * 0.65, 0.25, 1.4);
            }
        }
        if (crossing == 0) {
            float travel = hit.w < limit ? hit.w : depth / max(0.23, abs(direction.y));
            float3 radiance = submerged ? in_water(origin, direction, travel, hit.rgb, tint) : hit.rgb;
            return accumulated + weight * radiance;
        }
        if (submerged) {
            accumulated += weight * in_water(origin, direction, crossing, float3(0), tint);
            float sigma = frame.water_budget.y > 0 ? frame.water_optics.y : 0;
            weight *= exp(-(float3(1.12, 0.52, 0.38) * frame.water_optics.x + sigma) * crossing);
        }
        origin += direction * (crossing + 0.002);
        float3 mirror = reflect(direction, n);
        float3 through = refract(direction, n, submerged ? 1.333 : 1.0 / 1.333);
        float f = 0.02037 + 0.97963 * pow(1 - saturate(-dot(direction, n)), 5.0);
        if (dot(through, through) < 1e-6) f = 1;
        bool follow_mirror = f >= 0.5;
        if (f < 1) {
            float3 secondary = follow_mirror ? through : mirror;
            bool wet = follow_mirror ? !submerged : submerged;
            float4 other = trace_scene(frame.scene, meshes, frame.lights_index, origin, secondary,
                                       limit, frame.sky_color.rgb, frame.sky_radiance.rgb, true,
                                       shadows, wet ? caustic : float4(0), frame.water_optics.z);
            float3 light = wet ? in_water(origin, secondary, min(other.w, 12.0), other.rgb, tint) : other.rgb;
            accumulated += weight * min(f, 1 - f) * light;
        }
        weight *= max(f, 1 - f);
        direction = follow_mirror ? mirror : through;
        if (!follow_mirror) submerged = !submerged;
    }
    return accumulated;
}
