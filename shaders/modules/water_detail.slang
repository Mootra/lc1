// Smooth, tile-free wavelets. Crossfade two short advection intervals so
// neighbouring currents can turn without stretching the pattern over time.
float3 wavelets(float2 p, float t)
{
    float2 swell = float2(sin(dot(p, float2(1.7, 3.2)) - t * 1.3),
                          sin(dot(p, float2(-3.8, 1.1)) + t * 1.1));
    float2 q = p + 0.24 * swell;
    float2 chop = float2(sin(dot(q, float2(5, 9)) + t * 2.3),
                         cos(dot(q, float2(12, -4)) - t * 1.7));
    float2 r = q + 0.06 * chop;
    float2 fine = sin(float2(dot(r, float2(15, -21)), dot(r, float2(22, 16))) + float2(3, -4) * t);
    return float3(0.52 * swell + 0.36 * chop + 0.12 * fine,
                  0.5 + 0.24 * chop.x + 0.16 * fine.y + 0.1 * swell.y);
}

float3 moving_water(float2 p, float2 velocity, float t)
{
    float phase = frac(t * 0.72);
    float3 a = wavelets(p - velocity * (phase - 0.5), t);
    float3 b = wavelets(p - velocity * (frac(phase + 0.5) - 0.5), t);
    return lerp(b, a, 1.0 - abs(phase * 2.0 - 1.0));
}

// Project neighbouring sun rays through the same perturbed interface as the
// camera. The Jacobian of this map measures compression of a light footprint.
float2 sun_footprint(float2 p, float3 sun, float depth, float time, float2 flow, float strength)
{
    float2 wave = moving_water(p, flow, time).xy * (0.085 * strength);
    float3 ray = refract(-sun, normalize(float3(wave.x, 1, wave.y)), 1.0 / 1.333);
    return p + ray.xz * (depth / max(-ray.y, 0.15));
}

float bed_caustic(float3 hit, float3 sun, float depth, float time, float2 flow, float strength)
{
    float3 flat = refract(-sun, float3(0, 1, 0), 1.0 / 1.333);
    float2 p = hit.xz - flat.xz * depth / max(-flat.y, 0.15);
    float step = 0.035;
    float2 a = sun_footprint(p, sun, depth, time, flow, strength);
    float2 x = sun_footprint(p + float2(step, 0), sun, depth, time, flow, strength) - a;
    float2 z = sun_footprint(p + float2(0, step), sun, depth, time, flow, strength) - a;
    float compression = step * step / max(abs(x.x * z.y - x.y * z.x), step * step * 0.25);
    return (compression - 1) * smoothstep(0.02, 0.24, depth) *
           (1 - smoothstep(0.85, 2.6, depth)) * saturate(sun.y * 2);
}
