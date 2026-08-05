#include "util/math_util.hpp"

namespace rmRenderer
{
    float halton(uint64_t index, uint32_t base)
    {
        float result = 0.0f;
        float fraction = 1.0f;
        while (index > 0)
        {
            fraction /= static_cast<float>(base);
            result += fraction * static_cast<float>(index % base);
            index /= base;
        }
        return result;
    }
} // namespace rmRenderer
