#include "logging.hpp"
#include "lc1/error.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <memory>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>
#include <string_view>
#include <vector>

namespace lc1::app {
void configure_logging(LoggingConfig const &config)
{
    constexpr std::array<std::string_view, 7> names{"trace", "debug",    "info", "warn",
                                                    "error", "critical", "off"};
    auto const found = std::ranges::find(names, config.level);
    if (found == names.end())
        throw Error(
            "logging.level must be trace, debug, info, warn, error, critical or off; got '{}'",
            config.level);
    auto const level = static_cast<spdlog::level::level_enum>(found - names.begin());
    std::vector<spdlog::sink_ptr> sinks{std::make_shared<spdlog::sinks::stdout_color_sink_mt>()};
    if (!config.file.empty())
        sinks.push_back(std::make_shared<spdlog::sinks::rotating_file_sink_mt>(
            config.file, 10 * 1024 * 1024, 3, false));
    auto logger = std::make_shared<spdlog::logger>("", sinks.begin(), sinks.end());
    logger->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%^%l%$] [thread %t] %v");
    logger->set_level(level);
    logger->flush_on(spdlog::level::warn);
    spdlog::set_default_logger(std::move(logger));
    if (!config.file.empty())
        spdlog::flush_every(std::chrono::seconds(1));
}
} // namespace lc1::app
