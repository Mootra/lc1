// One entry per 128 vertices. Scalar addressing preserves Vertex's 60-byte stride
// and the packed 3x4 affine transforms supplied by GLM.
struct SkinJob {
    float *bind;
    float *output;
    float *palette;
    uint count;
    uint padding;
};
[[vk::push_constant]] SkinJob *jobs;

float3 read3(float *p)
{
    return float3(p[0], p[1], p[2]);
}

void write3(float *p, float3 v)
{
    p[0] = v.x;
    p[1] = v.y;
    p[2] = v.z;
}

[shader("compute")]
[numthreads(128, 1, 1)]
void skinMain(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
    SkinJob job = jobs[group.x];
    if (lane >= job.count)
        return;
    float *src = job.bind + lane * 23;
    float *dst = job.output + lane * 15;
    float3 x = 0, y = 0, z = 0, translation = 0;
    [unroll]
    for (uint j = 0; j < 4; ++j) {
        float weight = src[19 + j];
        if (weight == 0)
            continue;
        float *matrix = job.palette + asuint(src[15 + j]) * 12;
        x += read3(matrix) * weight;
        y += read3(matrix + 3) * weight;
        z += read3(matrix + 6) * weight;
        translation += read3(matrix + 9) * weight;
    }
    float3 p = read3(src);
    write3(dst, x * p.x + y * p.y + z * p.z + translation);
    float3 a = cross(y, z), b = cross(z, x), c = cross(x, y);
    float sign_det = dot(x, a) < 0 ? -1.0 : 1.0;
    float3 normal = normalize(a * src[3] + b * src[4] + c * src[5]) * sign_det;
    write3(dst + 3, normal);
    for (uint k = 6; k < 11; ++k)
        dst[k] = src[k];
    float3 tangent = read3(src + 11);
    if (src[14] != 0) {
        tangent = x * tangent.x + y * tangent.y + z * tangent.z;
        tangent = normalize(tangent - normal * dot(normal, tangent));
    }
    write3(dst + 11, tangent);
    dst[14] = src[14] * sign_det;
}
