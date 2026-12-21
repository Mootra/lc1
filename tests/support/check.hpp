#pragma once

#include "lc1/error.hpp"

#include <source_location>
#include <string>
#include <string_view>

namespace tests {
inline void check(bool condition, std::string_view message,
                  std::source_location location = std::source_location::current())
{
    if (!condition)
        throw lc1::Error(std::string{message}, location);
}
} // namespace tests
