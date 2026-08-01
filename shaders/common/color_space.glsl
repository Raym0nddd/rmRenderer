#ifndef COMMON_COLOR_SPACE_GLSL
#define COMMON_COLOR_SPACE_GLSL

vec3 LinearToSrgb(vec3 linearColor)
{
    bvec3 useLinearSegment =
        lessThanEqual(linearColor, vec3(0.0031308));
    vec3 linearSegment = linearColor * 12.92;
    vec3 nonlinearSegment =
        1.055 * pow(linearColor, vec3(1.0 / 2.4)) - 0.055;
    return mix(nonlinearSegment, linearSegment, useLinearSegment);
}

#endif // COMMON_COLOR_SPACE_GLSL
