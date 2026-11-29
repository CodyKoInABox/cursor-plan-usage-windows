#pragma once

#include <cstdint>
#include <optional>

namespace cpu {

// Below this share of the cycle, a linear projection is mostly noise.
inline constexpr double kMinProjectionProgressPct = 5.0;

std::optional<double> cycleProgressPct(std::optional<int64_t> startMs, std::optional<int64_t> endMs,
                                       int64_t nowMs);

// Linear end-of-cycle projection. May exceed 100. Undefined below minProgressPct.
std::optional<double> projectCyclePct(double usedPct, std::optional<double> progressPct,
                                      double minProgressPct = kMinProjectionProgressPct);

}  // namespace cpu
