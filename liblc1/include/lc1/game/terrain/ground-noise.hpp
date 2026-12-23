#pragma once

#include <cstdint>
#include <glm/glm.hpp>

namespace lc1 {

// Smooth value noise; wrapping the lattice also makes the generated maps seamless.
inline float ground_noise(glm::vec2 point, int period)
{
    auto const cell = glm::ivec2{glm::floor(point)};
    auto const f = glm::fract(point);
    auto const t = f * f * (3.0F - 2.0F * f);
    auto hash = [period](int x, int y) {
        x = (x % period + period) % period;
        y = (y % period + period) % period;
        auto value =
            static_cast<std::uint32_t>(x) * 374761393U + static_cast<std::uint32_t>(y) * 668265263U;
        value = (value ^ (value >> 13)) * 1274126177U;
        return static_cast<float>((value ^ (value >> 16)) & 0xffffU) / 65535.0F;
    };
    return glm::mix(glm::mix(hash(cell.x, cell.y), hash(cell.x + 1, cell.y), t.x),
                    glm::mix(hash(cell.x, cell.y + 1), hash(cell.x + 1, cell.y + 1), t.x), t.y);
}

} // namespace lc1
