#pragma once

#include "strings.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace cpu {

enum class OnDemandMode { Disabled, Unlimited, Fixed };

struct OnDemandUsage {
  OnDemandMode mode = OnDemandMode::Disabled;
  double usedCents = 0;
  double limitCents = 0;
};

struct UsageSnapshot {
  std::string planName = "Pro";
  std::string membershipType;
  double autoPercentUsed = 0;
  double apiPercentUsed = 0;
  std::optional<double> includedSpendCents;
  std::optional<double> includedLimitCents;
  bool hasCycleStart = false;
  bool hasCycleEnd = false;
  std::string cycleStartRaw;
  std::string cycleEndRaw;
  std::string refreshedAt;
  int64_t refreshedAtMs = 0;
  bool hasOnDemand = false;
  OnDemandUsage onDemand;
  std::optional<int64_t> tokenExpiresAtMs;
};

// Access token lives in memory only. The destructor zeroes it.
struct AuthMaterial {
  std::string accessToken;
  std::string membershipType;
  bool sealed = false;
  std::optional<int64_t> expiresAtMs;

  AuthMaterial() = default;
  AuthMaterial(const AuthMaterial& other)
      : accessToken(other.accessToken),
        membershipType(other.membershipType),
        sealed(other.sealed),
        expiresAtMs(other.expiresAtMs) {}
  AuthMaterial& operator=(const AuthMaterial& other) {
    if (this != &other) {
      wipe(accessToken);
      accessToken = other.accessToken;
      membershipType = other.membershipType;
      sealed = other.sealed;
      expiresAtMs = other.expiresAtMs;
    }
    return *this;
  }
  AuthMaterial(AuthMaterial&& other) noexcept
      : accessToken(std::move(other.accessToken)),
        membershipType(std::move(other.membershipType)),
        sealed(other.sealed),
        expiresAtMs(other.expiresAtMs) {
    wipe(other.accessToken);
  }
  AuthMaterial& operator=(AuthMaterial&& other) noexcept {
    if (this != &other) {
      wipe(accessToken);
      accessToken = std::move(other.accessToken);
      wipe(other.accessToken);
      membershipType = std::move(other.membershipType);
      sealed = other.sealed;
      expiresAtMs = other.expiresAtMs;
    }
    return *this;
  }
  ~AuthMaterial() { wipe(accessToken); }
};

enum class AlertLevel { Normal, Warn, Critical };

struct Settings {
  int refreshIntervalSeconds = 180;
  int warnThreshold = 80;
  int criticalThreshold = 95;
  bool startWithWindows = false;
  // system follows the Windows app theme. light and dark override it.
  std::string theme = "system";
  // Compact popup: Cursor and Other Models percents, bars, and pace lines only.
  bool liteMode = false;
  // Screen coordinates of the popup after the user drops it. Absent until then.
  bool hasPopupPosition = false;
  int popupX = 0;
  int popupY = 0;
  std::string textSize = "medium";
  std::string colorNormal = "E8EEF7";
  std::string colorWarn = "E6B422";
  std::string colorCritical = "E85D4C";
  std::string apiBaseUrl = "https://api2.cursor.sh";
};

}  // namespace cpu
