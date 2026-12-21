#pragma once

#include "check.hpp"

#include <cstdlib>
#include <exception>
#include <iostream>
#include <string_view>

namespace tests {
inline int run_case(std::string_view name, auto &&run)
{
    try {
        run();
        std::cout << name << " passed\n";
        return EXIT_SUCCESS;
    }
    catch (lc1::Error const &error) {
        std::cerr << name << ": " << error.diagnostic() << '\n';
    }
    catch (std::exception const &error) {
        std::cerr << name << ": " << error.what() << '\n';
    }
    return EXIT_FAILURE;
}

inline int run(auto const &cases, int argc, char **argv, auto const &...args)
{
    if (argc != 1 && (argc != 3 || std::string_view{argv[1]} != "--case")) {
        std::cerr << "usage: " << argv[0] << " [--case NAME]\n";
        return EXIT_FAILURE;
    }
    int status = EXIT_SUCCESS;
    for (auto const &test : cases) {
        if (argc == 3 && test.name != argv[2])
            continue;
        auto const result = run_case(test.name, [&] { test.run(args...); });
        if (argc == 3)
            return result;
        if (result != EXIT_SUCCESS)
            status = result;
    }
    if (argc == 3) {
        std::cerr << "unknown case: " << argv[2] << '\n';
        return EXIT_FAILURE;
    }
    return status;
}
} // namespace tests
