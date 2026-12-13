#pragma once

#include "lc1/game/character/bag.hpp"
#include <array>
#include <optional>
#include <string_view>
#include <vector>

namespace lc1 {
class ItemList {
  public:
    enum class Category { All, Equipment, Items };
    void reset_selection();
    void set_category(Category category);
    std::vector<game::ResourceStack> items(game::Bag const &bag, std::string_view query = {}) const;
    void move_before(game::Bag const &bag, std::uint32_t source, std::uint32_t target);
    game::ResourceDefinition const *selection(game::Bag const &bag) const;
    void draw(game::Bag const &bag, float width, float footer);

  private:
    Category category_ = Category::All;
    std::optional<std::uint32_t> selected_;
    std::array<char, 64> search_{};
    std::vector<std::uint32_t> order_;
};

} // namespace lc1
