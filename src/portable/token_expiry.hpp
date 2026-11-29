#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace cpu {

inline constexpr int64_t kExpiryWarningMs = 24LL * 60 * 60 * 1000;

bool shouldWarnTokenExpiry(std::optional<int64_t> expiresAtMs, int64_t nowMs,
                           std::optional<int64_t> warnedFor);

std::string fmtTokenExpiry(std::optional<int64_t> expiresAtMs, int64_t nowMs);
std::string tokenExpiryMessage(int64_t expiresAtMs, int64_t nowMs);

}  // namespace cpu
