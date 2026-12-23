#pragma once
#include <string>

namespace lc1::app {
struct LoggingConfig {
    std::string level;
    std::string file;
    bool performance;
};

void configure_logging(LoggingConfig const &config);
} // namespace lc1::app
