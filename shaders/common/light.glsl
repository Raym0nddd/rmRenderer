#ifndef COMMON_LIGHT_GLSL
#define COMMON_LIGHT_GLSL

struct DirectionalLight
{
    vec4 directionIntensity;
    vec4 colorShadow;
    uvec4 shadowInfo;
};

struct PointLight
{
    vec4 positionIntensity;
    vec4 colorRange;
    uvec4 shadowInfo;
};

struct SpotLight
{
    vec4 positionIntensity;
    vec4 directionInnerCone;
    vec4 colorOuterCone;
    vec4 rangeShadow;
    uvec4 shadowInfo;
};

// Shadow data structures
struct CSMShadowData
{
    mat4 lightViewProj[4];
    vec4 cascadeSplits;
    vec4 bias;
    uvec4 metadata;
};

struct PointShadowData
{
    mat4 lightViewProj[6];
    vec4 positionFar;
    vec4 bias;
};

struct SpotShadowData
{
    mat4 lightViewProj;
    vec4 params;
    vec4 bias;
};

#endif // COMMON_LIGHT_GLSL
