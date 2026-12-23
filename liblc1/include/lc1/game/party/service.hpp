#pragma once
#include <cstdint>

namespace lc1 {
enum class ServiceType { Companion, Volunteer, Mercenary };

struct Recruitment {
    ServiceType type = ServiceType::Companion;
    std::uint32_t signing_bonus = 0;
    std::uint32_t weekly_wage = 0;
    std::uint32_t minimum_renown = 0;
};

struct ServiceContract {
    std::uint32_t member;
    std::uint32_t home_party;
    ServiceType type;
    std::uint32_t weekly_wage;
    double hours_remaining = 168;
    std::uint32_t missed_weeks = 0;

    std::uint64_t arrears() const { return std::uint64_t{weekly_wage} * missed_weeks; }
};
} // namespace lc1
