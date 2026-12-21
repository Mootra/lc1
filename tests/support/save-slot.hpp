#pragma once

#include "fixtures.hpp"
#include "lc1/game/session/save.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>

namespace tests {
// Spread the roster out, leaving one NPC in reach of the player.
class TestSaveSlot {
  public:
    explicit TestSaveSlot(std::uint32_t main_hand = 0)
        : directory_(std::filesystem::temp_directory_path() /
                     std::format("lc1-world-test-{}",
                                 std::chrono::steady_clock::now().time_since_epoch().count()))
    {
        auto data = lc1::Save{fixtures / "saves/01"}.data();
        std::ranges::sort(data.characters, {}, &lc1::SerializedCharacter::keyid);
        for (std::size_t index = 0; index < data.characters.size(); ++index) {
            auto &character = data.characters[index];
            character.x = static_cast<float>(index) * 10.0F;
            character.y = 0;
            character.z = 64;
            character.body_yaw = 0;
            character.look_yaw = 0;
            character.look_pitch = 0;
            character.patrol = false;
            character.bag.clear();
            if (character.keyid == data.session.players.front().character) {
                character.x = 0;
                character.main_hand = main_hand;
            }
            if (character.keyid == 100025) {
                character.x = 0;
                character.z = 62;
            }
        }
        lc1::Save::write(directory_, data);
    }

    TestSaveSlot(TestSaveSlot const &) = delete;
    TestSaveSlot &operator=(TestSaveSlot const &) = delete;

    ~TestSaveSlot()
    {
        std::error_code ignored;
        std::filesystem::remove_all(directory_, ignored);
    }

    std::filesystem::path const &directory() const { return directory_; }

  private:
    std::filesystem::path directory_;
};
} // namespace tests
