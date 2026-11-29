#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace cpu {

// Epoch ms from a billing-cycle bound. Numbers below 1e12 are seconds.
std::optional<int64_t> parseCycleEndMs(double value);
std::optional<int64_t> parseCycleEndMs(std::string_view value);

// "resets in 3d 4h" / "resets in 4h 12m" / "resets in 42m" / "resets in <1m"
// or "reset pending". Empty when the end time is unknown.
std::optional<std::string> fmtResetCountdown(std::optional<int64_t> endMs, int64_t nowMs);

std::string formatIsoUtc(int64_t ms);
std::string formatUtcDate(int64_t ms);
std::string formatLocalTime(int64_t ms);

}  // namespace cpu
