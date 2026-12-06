#pragma once

#include <cstdint>
#include <format>
#include <string>
#include <string_view>

namespace lc1::game {

enum class ResourceCategory : std::uint8_t {
    Currency,
    Material,
    Equipment,
};

struct ResourceDefinition {
    std::uint32_t keyid;
    std::string name;
    ResourceCategory category;
    std::uint32_t weight; // Grams per unit.
    std::uint32_t salvage_moneta{};
};

// A reference to an item definition and how many of it. Entries carry the keyid instead of a
// borrowed definition, so a stack can be stored, copied and serialized; the definition is
// resolved wherever its name or weight is needed.
struct ResourceStack {
    std::uint32_t keyid;
    std::uint32_t quantity;
};

} // namespace lc1::game

template <> struct std::formatter<lc1::game::ResourceCategory> : std::formatter<std::string_view> {
    std::format_context::iterator format(lc1::game::ResourceCategory value,
                                         std::format_context &ctx) const;
};
