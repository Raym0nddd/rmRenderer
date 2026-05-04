#pragma once
#include "my_glm.hpp"

namespace rmRenderer
{
    /* Light */
    struct PointLight
    {
        glm::vec3 position;
        glm::vec3 color;
        float intensity;
    };

    struct DirectionalLight
    {
        glm::vec3 direction;
        glm::vec3 color;
        float intensity;
    };

    struct SpotLight
    {
        glm::vec3 position;
        glm::vec3 direction;
        glm::vec3 color;
        float intensity;
        float innerConeAngle;
        float outerConeAngle;
    };
} // namespace rmRenderer
