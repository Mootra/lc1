#pragma once

#include <filesystem>

namespace tests {
inline std::filesystem::path const fixtures{LC1_TEST_FIXTURES_DIR};
inline auto const dialog_catalog = fixtures / "dialogs/catalog.yaml";
} // namespace tests
