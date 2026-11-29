#include "usage_tracker.hpp"

#include "billing.hpp"
#include "on_demand.hpp"
#include "settings.hpp"

namespace cpu {

UsageTracker::UsageTracker(Settings settings) : settings_(normalizeSettings(std::move(settings))) {}

bool UsageTracker::requestFetch(int64_t nowMs, bool force) {
  if (inFlight_) {
    if (force) {
      again_ = true;
    }
    return false;
  }
  if (!force && nowMs < nextFetchAtMs_) {
    return false;
  }
  inFlight_ = true;
  return true;
}

bool UsageTracker::consumeAgain() {
  const bool again = again_;
  again_ = false;
  return again;
}

void UsageTracker::recomputeLevel() {
  if (!snapshot_) {
    level_ = AlertLevel::Normal;
    return;
  }
  std::optional<double> odPct;
  if (snapshot_->hasOnDemand && snapshot_->onDemand.mode == OnDemandMode::Fixed &&
      snapshot_->onDemand.limitCents > 0) {
    odPct = (snapshot_->onDemand.usedCents / snapshot_->onDemand.limitCents) * 100.0;
  }
  level_ = levelFor(snapshot_->autoPercentUsed, snapshot_->apiPercentUsed, odPct,
                    settings_.warnThreshold, settings_.criticalThreshold);
}

ApplyResult UsageTracker::apply(const FetchResult& result, int64_t nowMs) {
  inFlight_ = false;
  nextFetchAtMs_ = nowMs + static_cast<int64_t>(settings_.refreshIntervalSeconds) * 1000;
  ApplyResult applied;
  if (result.ok) {
    snapshot_ = result.snapshot;
    error_.clear();
    hasSuccess_ = true;
    lastSuccessMs_ = result.snapshot.refreshedAtMs > 0 ? result.snapshot.refreshedAtMs : nowMs;
    std::vector<MeterReading> readings;
    MeterReading cm;
    cm.id = "auto";
    cm.label = "Cursor Models";
    cm.percent = snapshot_->autoPercentUsed;
    readings.push_back(cm);
    MeterReading om;
    om.id = "api";
    om.label = "Other Models";
    om.percent = snapshot_->apiPercentUsed;
    readings.push_back(om);
    if (auto od = onDemandReading(snapshot_->hasOnDemand ? &snapshot_->onDemand : nullptr)) {
      readings.push_back(*od);
    }
    const auto decision =
        decideAlerts(alerts_.cycle.empty() && alerts_.notified.empty() ? nullptr : &alerts_,
                     cycleKeyFor(*snapshot_), readings,
                     {settings_.warnThreshold, settings_.criticalThreshold});
    // An empty stored state must not look like "same cycle" with a blank key.
    // decideAlerts treats a null stored state as a new cycle. After the first
    // success, alerts_ is always a real state.
    if (decision.changed) {
      alerts_ = decision.state;
      alertsDirty_ = true;
    }
    pendingAlerts_ = decision.alerts;
  } else {
    error_ = result.error;
    applied.hasError = true;
    pendingAlerts_.clear();
  }
  const auto previousLevel = level_;
  const std::string nextIcon = iconTextFor(snapshot());
  recomputeLevel();
  applied.iconChanged = nextIcon != iconText_ || level_ != previousLevel;
  iconText_ = nextIcon;
  return applied;
}

void UsageTracker::updateSettings(Settings settings) {
  const auto previous = level_;
  settings_ = normalizeSettings(std::move(settings));
  recomputeLevel();
  (void)previous;
}

std::string UsageTracker::updatedText() const {
  if (!hasSuccess_) {
    return {};
  }
  return formatLocalTime(lastSuccessMs_);
}

PopupModel UsageTracker::popup(int64_t nowMs) const {
  return buildPopup(snapshot(), error_, nowMs, updatedText(), settings_);
}

std::string UsageTracker::tooltip(int64_t nowMs) const {
  (void)nowMs;
  return buildTooltip(iconText_, updatedText(), error_);
}

std::vector<PendingAlert> UsageTracker::takeNewAlerts() {
  std::vector<PendingAlert> out;
  out.swap(pendingAlerts_);
  return out;
}

void UsageTracker::setAlertState(AlertState state) { alerts_ = std::move(state); }

}  // namespace cpu
