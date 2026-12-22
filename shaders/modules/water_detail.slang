static const float ripple_slope = 0.095;

// Smooth, tile-free wavelets. Crossfade two short advection intervals so
// neighbouring currents can turn without stretching the pattern over time.
float3 wavelets(float2 p, float t, float2 detail)
{
    float2 swell = float2(sin(dot(p, float2(1.7, 3.2)) - t * 1.3),
                          sin(dot(p, float2(-3.8, 1.1)) + t * 1.1));
    float2 q = p + 0.24 * swell;
    float2 chop = float2(sin(dot(q, float2(5, 9)) + t * 2.3),
                         cos(dot(q, float2(12, -4)) - t * 1.7));
    float2 r = q + 0.06 * chop;
    float2 fine = sin(float2(dot(r, float2(15, -21)), dot(r, float2(22, 16))) + float2(3, -4) * t);
    return float3(0.52 * swell + 0.36 * detail.x * chop + 0.12 * detail.y * fine,
                  0.5 + 0.24 * chop.x + 0.16 * fine.y + 0.1 * swell.y);
}

float3 moving_water(float2 p, float2 velocity, float t, float2 detail = float2(1))
{
    float phase = frac(t * 0.72);
    float3 a = wavelets(p - velocity * (phase - 0.5), t, detail);
    float3 b = wavelets(p - velocity * (frac(phase + 0.5) - 0.5), t, detail);
    return lerp(b, a, 1.0 - abs(phase * 2.0 - 1.0));
}

// Project neighbouring sun rays through the same perturbed interface as the
// camera. The Jacobian of this map measures compression of a light footprint.
float2 sun_footprint(float2 p, float3 sun, float depth, float time, float2 flow, float strength)
{
    // Approximate the growing penumbra below the surface by filtering out
    // short wavelengths before differentiating the refracted light footprint.
    float2 detail = 1 / (1 + depth * depth * float2(0.19, 1.1));
    float2 wave = moving_water(p, flow, time, detail).xy * (ripple_slope * strength);
    float3 ray = refract(-sun, normalize(float3(wave.x, 1, wave.y)), 1.0 / 1.333);
    return p + ray.xz * (depth / max(-ray.y, 0.15));
}

float bed_focus(float3 hit, float3 sun, float depth, float time, float2 flow, float waves, float intensity)
{
    if (intensity <= 0 || waves <= 0 || depth <= 0.02 || depth >= 5.5 || sun.y <= 0)
        return 1;
    float3 flat = refract(-sun, float3(0, 1, 0), 1.0 / 1.333);
    float2 p = hit.xz - flat.xz * depth / max(-flat.y, 0.15);
    float step = 0.035;
    float2 a = sun_footprint(p, sun, depth, time, flow, waves);
    float2 x = sun_footprint(p + float2(step, 0), sun, depth, time, flow, waves) - a;
    float2 z = sun_footprint(p + float2(0, step), sun, depth, time, flow, waves) - a;
    float compression = step * step / max(abs(x.x * z.y - x.y * z.x), step * step * 0.25);
    float weight = smoothstep(0.02, 0.24, depth) * (1 - smoothstep(0.85, 5.5, depth));
    return max(0.0, 1 + intensity * clamp(compression - 1, -0.32, 1.8) * weight * saturate(sun.y * 2));
}
