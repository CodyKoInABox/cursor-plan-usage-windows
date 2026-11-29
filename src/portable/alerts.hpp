#pragma once

#include "types.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cpu {

inline constexpr int kDefaultAlertThresholds[] = {80, 95};

enum class AlertKind { Usage, Budget };

struct MeterReading {
  std::string id;
  std::string label;
  double percent = 0;
  AlertKind kind = AlertKind::Usage;
  std::vector<int> thresholds;
  bool hasOwnThresholds = false;
};

struct AlertState {
  std::string cycle;
  std::vector<std::string> notified;
};

struct PendingAlert {
  std::string label;
  int threshold = 0;
  double percent = 0;
  AlertKind kind = AlertKind::Usage;
};

struct AlertDecision {
  std::vector<PendingAlert> alerts;
  AlertState state;
  bool changed = false;
};

std::vector<int> normalizeThresholds(bool isArray, const std::vector<double>& values);
int normalizeBudget(std::optional<double> value);

std::string cycleKeyFor(const UsageSnapshot& snapshot);

std::optional<AlertState> parseAlertStateJson(std::string_view json);
std::string serializeAlertState(const AlertState& state);

AlertDecision decideAlerts(const AlertState* stored, const std::string& cycle,
                           const std::vector<MeterReading>& readings,
                           const std::vector<int>& thresholds);

std::string alertMessage(const PendingAlert& alert);

std::vector<MeterReading> budgetReadings(int budget, std::optional<double> projectedAuto,
                                         std::optional<double> projectedApi);

}  // namespace cpu
