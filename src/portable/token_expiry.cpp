#include "token_expiry.hpp"

#include <algorithm>
#include <cmath>

namespace cpu {

bool shouldWarnTokenExpiry(std::optional<int64_t> expiresAtMs, int64_t nowMs,
                           std::optional<int64_t> warnedFor) {
  if (!expiresAtMs) {
    return false;
  }
  if (warnedFor && *warnedFor == *expiresAtMs) {
    return false;
  }
  const int64_t remaining = *expiresAtMs - nowMs;
  return remaining > 0 && remaining <= kExpiryWarningMs;
}

std::string fmtTokenExpiry(std::optional<int64_t> expiresAtMs, int64_t nowMs) {
  if (!expiresAtMs) {
    return "unknown (no exp)";
  }
  const int64_t remaining = *expiresAtMs - nowMs;
  if (remaining <= 0) {
    return "expired";
  }
  const int64_t hours = remaining / 3'600'000;
  if (hours >= 1) {
    return "in " + std::to_string(hours) + "h";
  }
  const int64_t mins = std::max<int64_t>(1, remaining / 60'000);
  return "in " + std::to_string(mins) + "m";
}

std::string tokenExpiryMessage(int64_t expiresAtMs, int64_t nowMs) {
  return "Plan Usage: session token expires " + fmtTokenExpiry(expiresAtMs, nowMs) +
         ". Keep Cursor (Grok Build) signed in, or set a new session token.";
}

}  // namespace cpu
