#pragma once

#include "types.hpp"

#include <cstdint>
#include <optional>

namespace cpu {

// Below this share of the cycle, a linear projection is mostly noise.
// Budget alerts wait for this much progress. The popup uses the lower floor below.
inline constexpr double kMinProjectionProgressPct = 5.0;

// The extension sidebar shows a projection from 1% of the cycle (view.js passes 1).
inline constexpr double kDisplayProjectionProgressPct = 1.0;

std::optional<double> cycleProgressPct(std::optional<int64_t> startMs, std::optional<int64_t> endMs,
                                       int64_t nowMs);

// Linear end-of-cycle projection: used / progress * 100. May exceed 100.
// `usedPct` is any quantity in the same units as the result (a percent, or cents).
// Undefined when progress is missing or below minProgressPct.
std::optional<double> projectCyclePct(double usedPct, std::optional<double> progressPct,
                                      double minProgressPct = kMinProjectionProgressPct);

// End-of-cycle pace for the popup. CM and OM are percents. On-demand cents are set
// only when on-demand is fixed or unlimited; the extension sidebar does not project
// on-demand, so that field is this app's use of the same formula.
struct UsageForecast {
  std::optional<double> cmEndPct;
  std::optional<double> omEndPct;
  std::optional<double> onDemandEndCents;
};

UsageForecast forecastUsage(double cmPct, double omPct, const OnDemandUsage* onDemand,
                            std::optional<double> progressPct,
                            double minProgressPct = kDisplayProjectionProgressPct);

}  // namespace cpu
