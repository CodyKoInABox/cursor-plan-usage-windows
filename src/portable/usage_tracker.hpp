#pragma once

#include "alerts.hpp"
#include "present.hpp"
#include "usage_fetcher.hpp"

#include <optional>
#include <vector>

namespace cpu {

struct ApplyResult {
  bool iconChanged = false;
  bool hasError = false;
};

class UsageTracker {
 public:
  explicit UsageTracker(Settings settings = {});

  // True when the caller should start a fetch. A fetch already in flight is not
  // started again; a forced request is remembered and consumeAgain() reports it.
  bool requestFetch(int64_t nowMs, bool force);
  bool consumeAgain();

  ApplyResult apply(const FetchResult& result, int64_t nowMs);

  bool hasSnapshot() const { return snapshot_.has_value(); }
  const UsageSnapshot* snapshot() const { return snapshot_ ? &*snapshot_ : nullptr; }
  const std::string& error() const { return error_; }
  const std::string& iconText() const { return iconText_; }
  AlertLevel level() const { return level_; }
  int64_t nextFetchAtMs() const { return nextFetchAtMs_; }
  bool inFlight() const { return inFlight_; }
  const Settings& settings() const { return settings_; }
  void updateSettings(Settings settings);

  PopupModel popup(int64_t nowMs) const;
  std::string tooltip(int64_t nowMs) const;

  std::vector<PendingAlert> takeNewAlerts();
  bool alertsDirty() const { return alertsDirty_; }
  const AlertState& alertState() const { return alerts_; }
  void setAlertState(AlertState state);
  void clearAlertsDirty() { alertsDirty_ = false; }

 private:
  void recomputeLevel();
  std::string updatedText() const;

  Settings settings_;
  std::optional<UsageSnapshot> snapshot_;
  std::string error_;
  std::string iconText_ = kEmptyStatusText;
  AlertLevel level_ = AlertLevel::Normal;
  bool inFlight_ = false;
  bool again_ = false;
  int64_t nextFetchAtMs_ = 0;
  int64_t lastSuccessMs_ = 0;
  bool hasSuccess_ = false;
  AlertState alerts_;
  bool alertsDirty_ = false;
  std::vector<PendingAlert> pendingAlerts_;
};

}  // namespace cpu
