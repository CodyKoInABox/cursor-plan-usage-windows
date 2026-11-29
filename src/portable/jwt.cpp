#include "jwt.hpp"

#include "base64.hpp"
#include "strings.hpp"

#include <string>

namespace cpu {
namespace {

std::optional<int64_t> expFromJson(std::string_view json) {
  const auto key = json.find("\"exp\"");
  if (key == std::string_view::npos) {
    return std::nullopt;
  }
  size_t i = key + 5;
  while (i < json.size() && (json[i] == ' ' || json[i] == '\t' || json[i] == '\n' || json[i] == '\r')) {
    ++i;
  }
  if (i >= json.size() || json[i] != ':') {
    return std::nullopt;
  }
  ++i;
  while (i < json.size() && (json[i] == ' ' || json[i] == '\t')) {
    ++i;
  }
  if (i >= json.size() || json[i] == '"') {
    return std::nullopt;
  }
  const size_t start = i;
  if (json[i] == '-') {
    ++i;
  }
  bool saw = false;
  while (i < json.size() && json[i] >= '0' && json[i] <= '9') {
    saw = true;
    ++i;
  }
  if (!saw) {
    return std::nullopt;
  }
  // A fractional exp is not a numeric claim the extension accepts.
  if (i < json.size() && json[i] == '.') {
    return std::nullopt;
  }
  try {
    const auto seconds = std::stoll(std::string(json.substr(start, i - start)));
    return seconds * 1000;
  } catch (...) {
    return std::nullopt;
  }
}

}  // namespace

std::optional<int64_t> jwtExpiresAtMs(std::string_view token) {
  const auto first = token.find('.');
  if (first == std::string_view::npos) {
    return std::nullopt;
  }
  const auto second = token.find('.', first + 1);
  if (second == std::string_view::npos) {
    return std::nullopt;
  }
  if (token.find('.', second + 1) != std::string_view::npos) {
    return std::nullopt;
  }
  const auto payload = base64UrlDecode(token.substr(first + 1, second - first - 1));
  if (!payload) {
    return std::nullopt;
  }
  const std::string_view json(reinterpret_cast<const char*>(payload->data()), payload->size());
  return expFromJson(json);
}

bool isExpired(std::optional<int64_t> expiresAtMs, int64_t nowMs) {
  return expiresAtMs.has_value() && *expiresAtMs - kExpirySkewMs <= nowMs;
}

std::string normalizeSessionToken(std::string_view raw) {
  const std::string_view trimmed = trimView(raw);
  if (trimmed.empty()) {
    return {};
  }
  const auto sep = trimmed.find("::");
  if (sep != std::string_view::npos) {
    const std::string_view maybe = trimView(trimmed.substr(sep + 2));
    if (!maybe.empty()) {
      return std::string(maybe);
    }
  }
  return std::string(trimmed);
}

}  // namespace cpu
