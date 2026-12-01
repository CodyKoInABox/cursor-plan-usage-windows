#pragma once

#include "types.hpp"

#include <optional>
#include <string>

namespace cpu {

struct PopupModel {
  std::string title;
  std::string cmText;
  std::string omText;
  double cmPct = 0;
  double omPct = 0;
  bool hasCycle = false;
  double cyclePct = 0;
  std::string cycleEnd;
  std::string countdown;
  std::string onDemandHeadline;
  std::string onDemandDetail;
  bool onDemandBar = false;
  double onDemandPct = 0;
  // Empty until 1% of the cycle has elapsed. See forecastUsage.
  std::string cmForecast;
  std::string omForecast;
  std::string onDemandForecast;
  std::string updated;
  std::string error;
  std::string tokenWarning;
  AlertLevel level = AlertLevel::Normal;
  std::string iconText;
};

AlertLevel levelFor(double cm, double om, std::optional<double> onDemandPct, int warn, int critical);

std::string iconTextFor(const UsageSnapshot* snapshot);

// updatedText is already formatted for display (local time). nowMs drives the countdown.
PopupModel buildPopup(const UsageSnapshot* snapshot, const std::string& error, int64_t nowMs,
                      const std::string& updatedText, const Settings& settings);

// Hover text: icon line, last update, and any error. Callers truncate to the tray limit.
std::string buildTooltip(const std::string& iconText, const std::string& updated,
                         const std::string& error);

}  // namespace cpu
