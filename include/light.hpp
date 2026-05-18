#pragma once
#include "my_glm.hpp"

/* Light */
struct PointLight
{
    glm::vec3 position;
    float intensity;
    glm::vec3 color;
    float _padding;
};

struct DirectionalLight
{
    glm::vec3 direction;
    float intensity;
    glm::vec3 color;
    float _padding;
};

struct SpotLight
{
    glm::vec3 position;
    float intensity;
    glm::vec3 direction;
    float innerConeAngle;
    glm::vec3 color;
    float outerConeAngle;
};