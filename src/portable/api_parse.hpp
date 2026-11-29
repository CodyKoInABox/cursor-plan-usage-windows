#pragma once

#include "types.hpp"

#include <optional>
#include <string_view>

namespace cpu {

// Throws AppError("unexpected-response") when the body is not a usage response
// the sidebar would understand. A zero-usage cycle (spend fields only, with a
// cycle end) is accepted.
void assertUsageShapeJson(std::string_view json);

// Undefined when spendLimitUsage is absent, so the UI can show "Off".
std::optional<OnDemandUsage> parseOnDemandJson(std::string_view json);

// planInfoJson may be empty. Throws if the usage body fails assertUsageShapeJson.
UsageSnapshot buildUsageSnapshot(std::string_view usageJson, std::string_view planInfoJson,
                                 std::string_view membershipFallback, int64_t nowMs,
                                 std::optional<int64_t> tokenExpiresAtMs);

std::string titleCasePlan(std::string_view membershipType);

}  // namespace cpu
