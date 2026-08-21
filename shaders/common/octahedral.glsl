#ifndef COMMON_OCTAHEDRAL_GLSL
#define COMMON_OCTAHEDRAL_GLSL

vec2 OctSignNotZero(vec2 value)
{
    return vec2(
        value.x >= 0.0 ? 1.0 : -1.0,
        value.y >= 0.0 ? 1.0 : -1.0);
}

vec2 OctEncode(vec3 normal)
{
    normal /= abs(normal.x) + abs(normal.y) + abs(normal.z);
    vec2 encoded = normal.xy;
    if (normal.z < 0.0)
    {
        encoded = (1.0 - abs(encoded.yx)) * OctSignNotZero(encoded.xy);
    }
    return encoded;
}

vec3 OctDecode(vec2 encoded)
{
    vec3 normal = vec3(encoded, 1.0 - abs(encoded.x) - abs(encoded.y));
    if (normal.z < 0.0)
    {
        normal.xy = (1.0 - abs(normal.yx)) * OctSignNotZero(normal.xy);
    }
    return normalize(normal);
}

#endif
