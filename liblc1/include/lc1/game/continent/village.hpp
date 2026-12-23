#pragma once

#include "lc1/game/continent/continent.hpp"

namespace lc1::village {

// Shared authored landmarks for layout and presentation.
inline constexpr LocationId smithy{101};
inline constexpr LocationId market{102};
inline constexpr LocationId tower{103};
inline constexpr glm::vec3 grain_stall{16, 0, 123.4F};
inline constexpr glm::vec3 counter{29.5F, 0, 146.3F};
inline constexpr glm::vec3 bedside{29.2F, 3, 139.6F};
inline constexpr glm::vec3 hearth{-25.5F, 1.5F, 109.5F};
inline constexpr glm::vec3 chimney{-27.5F, 9, 109};

} // namespace lc1::village
