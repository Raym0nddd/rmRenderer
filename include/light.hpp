#pragma once
#include "my_glm.hpp"

/* Light */
struct PointLight
{
    glm::vec3 position;
    alignas(16) glm::vec3 color;
    alignas(16) float intensity;
};

struct DirectionalLight
{
    glm::vec3 direction;
    alignas(16) glm::vec3 color;
    alignas(16)float intensity;
};

struct SpotLight
{
    glm::vec3 position;
    alignas(16) glm::vec3 direction;
    alignas(16) glm::vec3 color;
    alignas(16) float intensity;
    float innerConeAngle;
    float outerConeAngle;
};