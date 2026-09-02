#ifndef COMMON_MATH_GLSL
#define COMMON_MATH_GLSL

#ifndef PI
#define PI 3.1415926535897932384626433832795
#endif

// Hammersley Points on the Hemisphere
// https://holger.dammertz.org/stuff/notes_HammersleyOnHemisphere.html
float radicalInverseVdc(uint bits)
{
    bits = (bits << 16u) | (bits >> 16u);
    bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
    bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
    bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
    bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
    return float(bits) * 2.3283064365386963e-10; // / 0x100000000
}

vec2 hammersley(uint sampleIndex, uint sampleCount)
{
    return vec2(
        float(sampleIndex) / float(sampleCount),
        radicalInverseVdc(sampleIndex));
}

vec3 cosineSampleHemisphere(vec2 xi)
{
    float phi = 2.0 * PI * xi.x;
    float cosTheta = sqrt(1.0 - xi.y);
    float sinTheta = sqrt(1.0 - cosTheta * cosTheta);
    return vec3(cos(phi) * sinTheta, sin(phi) * sinTheta, cosTheta);
}

vec3 uniformSampleHemisphere(vec2 xi)
{
    float phi = 2.0 * PI * xi.x;
    float cosTheta = 1.0 - xi.y;
    float sinTheta = sqrt(1.0 - cosTheta * cosTheta);
    return vec3(cos(phi) * sinTheta, sin(phi) * sinTheta, cosTheta);
}

#endif // COMMON_MATH_GLSL
