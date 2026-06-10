#ifndef IBL_HEADER_GLSL
#define IBL_HEADER_GLSL

#ifndef PI
#define PI 3.1415926535897932384626433832795
#endif

// convert a 3D direction to UV coordinates on the equirectangular map
vec2 dirToUV(vec3 dir)
{
    dir = normalize(dir);
    // uv in [0, 1]
    return vec2
    (
        atan(dir.z, dir.x) / (2.0 * PI) + 0.5,  // phi
        0.5 - asin(dir.y) / PI                  // theta, +Y at the top of the equirectangular map
    );
}

// convert a UV coordinate on the cubemap face to a 3D direction
vec3 uvToDir(uint face, vec2 uv)
{
    uv = uv * 2.0 - 1.0; // [0,1] -> [-1,1]
    if (face == 0) return vec3(1.0, -uv.y, -uv.x);   // +X
    if (face == 1) return vec3(-1.0, -uv.y, uv.x);   // -X
    if (face == 2) return vec3(uv.x, 1.0, uv.y);     // +Y
    if (face == 3) return vec3(uv.x, -1.0, -uv.y);   // -Y
    if (face == 4) return vec3(uv.x, -uv.y, 1.0);    // +Z
    return vec3(-uv.x, -uv.y, -1.0);                 // -Z
}


#endif // IBL_HEADER_GLSL
