#pragma once

#include "lc1/error.hpp"
#include "lc1/game/dialog/dialog.hpp"
#include <string_view>

namespace tests {
inline int response_index(lc1::Dialog const &dialog, std::string_view id)
{
    for (std::size_t i = 0; i < dialog.candidate_responses().size(); ++i)
        if (dialog.response_id(i) == id)
            return static_cast<int>(i);
    throw lc1::Error("missing response '{}' in node '{}'", id, dialog.current_node_id());
}
} // namespace tests
