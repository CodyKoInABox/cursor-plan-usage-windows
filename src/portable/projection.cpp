#include "projection.hpp"

#include <algorithm>
#include <cmath>

namespace cpu {

std::optional<double> cycleProgressPct(std::optional<int64_t> startMs, std::optional<int64_t> endMs,
                                       int64_t nowMs) {
  if (!startMs || !endMs) {
    return std::nullopt;
  }
  const double total = static_cast<double>(*endMs - *startMs);
  if (!(total > 0)) {
    return std::nullopt;
  }
  double pct = (static_cast<double>(nowMs - *startMs) / total) * 100.0;
  if (pct < 0) {
    pct = 0;
  }
  if (pct > 100) {
    pct = 100;
  }
  return pct;
}

std::optional<double> projectCyclePct(double usedPct, std::optional<double> progressPct,
                                      double minProgressPct) {
  if (!progressPct || !std::isfinite(usedPct) || *progressPct < minProgressPct) {
    return std::nullopt;
  }
  const double projected = (std::max(0.0, usedPct) / *progressPct) * 100.0;
  if (!std::isfinite(projected)) {
    return std::nullopt;
  }
  return projected;
}

UsageForecast forecastUsage(double cmPct, double omPct, const OnDemandUsage* onDemand,
                            std::optional<double> progressPct, double minProgressPct) {
  UsageForecast forecast;
  forecast.cmEndPct = projectCyclePct(cmPct, progressPct, minProgressPct);
  forecast.omEndPct = projectCyclePct(omPct, progressPct, minProgressPct);
  if (onDemand && onDemand->mode != OnDemandMode::Disabled) {
    forecast.onDemandEndCents = projectCyclePct(onDemand->usedCents, progressPct, minProgressPct);
  }
  return forecast;
}

}  // namespace cpu
