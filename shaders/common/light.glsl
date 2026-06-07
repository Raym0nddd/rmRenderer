#ifndef COMMON_LIGHT_GLSL
#define COMMON_LIGHT_GLSL

// cpp defined
// struct PointLight
// {
//     glm::vec3 position;
//     float intensity;
//     glm::vec3 color;
//     float _padding;
// };

// struct DirectionalLight
// {
//     glm::vec3 direction;
//     float intensity;
//     glm::vec3 color;
//     float _padding;
// };

// struct SpotLight
// {
//     glm::vec3 position;
//     float intensity;
//     glm::vec3 direction;
//     float innerConeAngle;
//     glm::vec3 color;
//     float outerConeAngle;
// };
struct PointLight
{
    vec4 positionIntensity; // w component is intensity
    vec4 color;
};

struct DirectionalLight
{
    vec4 directionIntensity; // w component is intensity
    vec4 color;
};

struct SpotLight
{
    vec4 positionIntensity; // w component is intensity
    vec4 directionInnerCone; // w component is inner cone angle (in radians)
    vec4 colorOuterCone; // w component is outer cone angle (in radians)
};


#endif // COMMON_LIGHT_GLSL