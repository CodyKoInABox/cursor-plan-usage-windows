#pragma once

#include "alerts.hpp"
#include "types.hpp"

#include <optional>
#include <string>

namespace cpu {

// Cursor treats this individualLimit (cents) as "no cap" (2^31 - 1).
inline constexpr double kUnlimitedLimitCents = 2147483647.0;

std::string fmtUsd(double cents);

struct OnDemandView {
  OnDemandMode mode = OnDemandMode::Disabled;
  std::string headline;
  std::string subtitle;
  std::optional<double> barPct;
  bool atLimit = false;
};

OnDemandView onDemandView(const OnDemandUsage& od);
std::optional<MeterReading> onDemandReading(const OnDemandUsage* od);

}  // namespace cpu
