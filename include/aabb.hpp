#pragma once

#include "my_glm.hpp"

#include <array>
#include <limits>

namespace rmRenderer
{
    struct AABB
    {
        glm::vec3 min{std::numeric_limits<float>::max()};
        glm::vec3 max{std::numeric_limits<float>::lowest()};

        bool isValid() const
        {
            return min.x <= max.x && min.y <= max.y && min.z <= max.z;
        }

        void expand(const glm::vec3 &point)
        {
            min = glm::min(min, point);
            max = glm::max(max, point);
        }

        void expand(const AABB &bounds)
        {
            if (!bounds.isValid())
            {
                return;
            }

            expand(bounds.min);
            expand(bounds.max);
        }

        AABB transformed(const glm::mat4 &transform) const
        {
            AABB result{};
            if (!isValid())
            {
                return result;
            }

            const std::array<glm::vec3, 8> corners = {
                glm::vec3(min.x, min.y, min.z),
                glm::vec3(max.x, min.y, min.z),
                glm::vec3(min.x, max.y, min.z),
                glm::vec3(max.x, max.y, min.z),
                glm::vec3(min.x, min.y, max.z),
                glm::vec3(max.x, min.y, max.z),
                glm::vec3(min.x, max.y, max.z),
                glm::vec3(max.x, max.y, max.z),
            };

            for (const glm::vec3 &corner : corners)
            {
                result.expand(glm::vec3(transform * glm::vec4(corner, 1.0f)));
            }
            return result;
        }
    };
} // namespace rmRenderer
