#pragma once
#include "my_glm.hpp"

/* Light */
struct PointLight
{
    alignas(16) glm::vec3 position;
    alignas(16) glm::vec3 color;
    float intensity;
};

struct DirectionalLight
{
    alignas(16) glm::vec3 direction;
    alignas(16) glm::vec3 color;
    float intensity;
};

struct SpotLight
{
    alignas(16) glm::vec3 position;
    alignas(16) glm::vec3 direction;
    alignas(16) glm::vec3 color;
    float intensity;
    float innerConeAngle;
    float outerConeAngle;
};