#include "present.hpp"

#include "billing.hpp"
#include "on_demand.hpp"
#include "projection.hpp"
#include "token_expiry.hpp"

#include <algorithm>
#include <cmath>

namespace cpu {
namespace {

std::string paceLine(double projectedPct) {
  return "At this pace: about " + formatPercent(projectedPct) + " by cycle end";
}

std::string spendLine(double projectedCents, const OnDemandUsage& od) {
  std::string text = "At this pace: about " + fmtUsd(projectedCents);
  if (od.mode == OnDemandMode::Fixed && od.limitCents > 0) {
    text += " / ";
    text += fmtUsd(od.limitCents);
  }
  text += " by cycle end";
  return text;
}

}  // namespace

AlertLevel levelFor(double cm, double om, std::optional<double> onDemandPct, int warn, int critical) {
  double worst = std::max(cm, om);
  if (onDemandPct) {
    worst = std::max(worst, *onDemandPct);
  }
  if (critical >= 1 && worst >= critical) {
    return AlertLevel::Critical;
  }
  if (warn >= 1 && worst >= warn) {
    return AlertLevel::Warn;
  }
  return AlertLevel::Normal;
}

std::string iconTextFor(const UsageSnapshot* snapshot) {
  if (!snapshot) {
    return kEmptyStatusText;
  }
  return statusText(jsRound(snapshot->autoPercentUsed), jsRound(snapshot->apiPercentUsed));
}

PopupModel buildPopup(const UsageSnapshot* snapshot, const std::string& error, int64_t nowMs,
                      const std::string& updatedText, const Settings& settings) {
  PopupModel model;
  model.error = error;
  model.updated = updatedText;
  model.iconText = iconTextFor(snapshot);
  if (!snapshot) {
    model.title = "Cursor Plan Usage";
    model.cmText = "--";
    model.omText = "--";
    model.cycleEnd = "Unknown";
    model.onDemandHeadline = "Off";
    model.onDemandDetail = "";
    model.level = AlertLevel::Normal;
    return model;
  }
  model.title = "Cursor Plan Usage — " + snapshot->planName;
  model.cmPct = snapshot->autoPercentUsed;
  model.omPct = snapshot->apiPercentUsed;
  model.cmText = formatPercent(snapshot->autoPercentUsed);
  model.omText = formatPercent(snapshot->apiPercentUsed);
  const auto start = snapshot->hasCycleStart ? parseCycleEndMs(snapshot->cycleStartRaw) : std::nullopt;
  const auto end = snapshot->hasCycleEnd ? parseCycleEndMs(snapshot->cycleEndRaw) : std::nullopt;
  std::optional<double> progress;
  if (auto elapsed = cycleProgressPct(start, end, nowMs)) {
    model.hasCycle = true;
    model.cyclePct = *elapsed;
    progress = elapsed;
  }
  const OnDemandUsage* demand = snapshot->hasOnDemand ? &snapshot->onDemand : nullptr;
  const auto forecast = forecastUsage(model.cmPct, model.omPct, demand, progress);
  if (forecast.cmEndPct) {
    model.cmForecast = paceLine(*forecast.cmEndPct);
  }
  if (forecast.omEndPct) {
    model.omForecast = paceLine(*forecast.omEndPct);
  }
  if (forecast.onDemandEndCents && demand) {
    model.onDemandForecast = spendLine(*forecast.onDemandEndCents, *demand);
  }
  if (end) {
    model.cycleEnd = formatUtcDate(*end);
    if (auto countdown = fmtResetCountdown(end, nowMs)) {
      model.countdown = *countdown;
    }
  } else {
    model.cycleEnd = "Unknown";
  }
  if (!snapshot->hasOnDemand || snapshot->onDemand.mode == OnDemandMode::Disabled) {
    const OnDemandUsage off = snapshot->hasOnDemand ? snapshot->onDemand
                                                    : OnDemandUsage{OnDemandMode::Disabled, 0, 0};
    const auto view = onDemandView(snapshot->hasOnDemand ? snapshot->onDemand : off);
    model.onDemandHeadline = view.headline;
    model.onDemandDetail = view.subtitle;
  } else {
    const auto view = onDemandView(snapshot->onDemand);
    model.onDemandHeadline = view.headline;
    model.onDemandDetail = view.subtitle;
    if (view.barPct) {
      model.onDemandBar = true;
      model.onDemandPct = *view.barPct;
    }
  }
  std::optional<double> odPct;
  if (snapshot->hasOnDemand && snapshot->onDemand.mode == OnDemandMode::Fixed &&
      snapshot->onDemand.limitCents > 0) {
    odPct = (snapshot->onDemand.usedCents / snapshot->onDemand.limitCents) * 100.0;
  }
  model.level = levelFor(model.cmPct, model.omPct, odPct, settings.warnThreshold,
                         settings.criticalThreshold);
  if (shouldWarnTokenExpiry(snapshot->tokenExpiresAtMs, nowMs, std::nullopt) &&
      snapshot->tokenExpiresAtMs) {
    model.tokenWarning = tokenExpiryMessage(*snapshot->tokenExpiresAtMs, nowMs);
  }
  return model;
}

std::string buildTooltip(const std::string& iconText, const std::string& updated,
                         const std::string& error) {
  std::string text = iconText;
  if (!updated.empty()) {
    text += "\nUpdated ";
    text += updated;
  }
  if (!error.empty()) {
    text += "\n";
    text += error;
  }
  return text;
}

}  // namespace cpu
