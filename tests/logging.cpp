#include "../lc1/logging.hpp"
#include "lc1/error.hpp"
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <spdlog/spdlog.h>

int main()
{
    auto const directory =
        std::filesystem::temp_directory_path() /
        std::format("lc1-logging-{}", std::chrono::steady_clock::now().time_since_epoch().count());
    auto const file = directory / "session.log";
    auto check = [](bool condition, char const *message) {
        if (!condition)
            throw lc1::Error("{}", message);
    };
    auto read = [&] {
        std::ifstream stream{file};
        return std::string(std::istreambuf_iterator<char>{stream}, {});
    };
    try {
        lc1::app::configure_logging({"info", "", false});
        check(spdlog::default_logger()->sinks().size() == 1,
              "empty file must not create a file sink");
        check(!spdlog::should_log(spdlog::level::debug), "info must filter debug");
        lc1::app::configure_logging({"info", file.string(), false});
        spdlog::debug("hidden-debug");
        spdlog::warn("persisted-warning");
        check(read().contains("persisted-warning") && !read().contains("hidden-debug"),
              "warning must flush to disk and debug must be filtered");
        lc1::app::configure_logging({"debug", file.string(), true});
        spdlog::debug("visible-debug");
        spdlog::default_logger()->flush();
        check(read().contains("persisted-warning") && read().contains("visible-debug"),
              "reopening must append and debug level must persist diagnostics");
        lc1::app::configure_logging({"off", "", false});
        check(!spdlog::should_log(spdlog::level::critical), "off must disable even critical logs");
        bool rejected = false;
        try {
            lc1::app::configure_logging({"typo", "", false});
        }
        catch (lc1::Error const &) {
            rejected = true;
        }
        check(rejected, "unknown levels must fail explicitly");
        spdlog::shutdown();
        std::filesystem::remove_all(directory);
        return 0;
    }
    catch (std::exception const &error) {
        spdlog::shutdown();
        std::filesystem::remove_all(directory);
        std::cerr << error.what() << '\n';
        return 1;
    }
}
