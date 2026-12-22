// Shared clear-sky gradient for the visible sky and optical ray misses.
float3 sky_gradient(float3 sky, float horizon)
{
    return sky * lerp(float3(0.45, 0.65, 1.15), float3(1.9, 1.5, 1.15), horizon);
}
