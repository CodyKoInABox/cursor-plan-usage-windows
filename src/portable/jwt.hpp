#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace cpu {

// Treat a token as expired this long before its exp.
inline constexpr int64_t kExpirySkewMs = 60'000;

// exp claim as epoch ms. No signature check. Undefined when there is no numeric exp.
std::optional<int64_t> jwtExpiresAtMs(std::string_view token);

bool isExpired(std::optional<int64_t> expiresAtMs, int64_t nowMs);

// Prefer the JWT segment of `user_…::jwt`. Plain values pass through.
std::string normalizeSessionToken(std::string_view raw);

}  // namespace cpu
