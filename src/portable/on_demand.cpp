#include "on_demand.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace cpu {

std::string fmtUsd(double cents) {
  const bool neg = cents < 0;
  const auto absCents = static_cast<long long>(std::llround(std::fabs(cents)));
  const long long dollars = absCents / 100;
  const int frac = static_cast<int>(absCents % 100);
  std::string digits = std::to_string(dollars);
  std::string withCommas;
  const int n = static_cast<int>(digits.size());
  for (int i = 0; i < n; ++i) {
    if (i > 0 && (n - i) % 3 == 0) {
      withCommas.push_back(',');
    }
    withCommas.push_back(digits[static_cast<size_t>(i)]);
  }
  char buf[8];
  std::snprintf(buf, sizeof(buf), ".%02d", frac);
  return std::string(neg ? "-$" : "$") + withCommas + buf;
}

OnDemandView onDemandView(const OnDemandUsage& od) {
  const std::string used = fmtUsd(od.usedCents);
  OnDemandView view;
  view.mode = od.mode;
  if (od.mode == OnDemandMode::Disabled) {
    view.headline = "Off";
    view.subtitle = od.usedCents > 0 ? used + " used this cycle"
                                      : "Spend beyond your plan is not allowed";
    view.barPct = std::nullopt;
    view.atLimit = false;
    return view;
  }
  if (od.mode == OnDemandMode::Unlimited) {
    view.headline = used + " used";
    view.subtitle = "No spend limit set";
    view.barPct = std::nullopt;
    view.atLimit = false;
    return view;
  }
  const double limit = od.limitCents;
  const double ratio = limit > 0 ? od.usedCents / limit : 0;
  view.atLimit = od.usedCents >= limit;
  const double left = std::max(0.0, limit - od.usedCents);
  view.headline = used + " / " + fmtUsd(limit);
  view.subtitle = view.atLimit ? "Limit reached"
                               : std::to_string(jsRound(ratio * 100)) + "% of limit · " +
                                     fmtUsd(left) + " left";
  view.barPct = std::min(100.0, ratio * 100.0);
  return view;
}

std::optional<MeterReading> onDemandReading(const OnDemandUsage* od) {
  if (!od || od->mode != OnDemandMode::Fixed || !(od->limitCents > 0)) {
    return std::nullopt;
  }
  MeterReading reading;
  reading.id = "ondemand";
  reading.label = "On-demand";
  reading.percent = (od->usedCents / od->limitCents) * 100.0;
  return reading;
}

}  // namespace cpu
