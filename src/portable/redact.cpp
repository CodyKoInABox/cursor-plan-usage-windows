#include "redact.hpp"

#include <regex>

namespace cpu {

std::string redactSecrets(std::string_view text) {
  static const std::regex kJwt(R"(eyJ[A-Za-z0-9_-]{4,}\.[A-Za-z0-9_-]+\.[A-Za-z0-9_-]*)");
  static const std::regex kUser(R"(user_[A-Za-z0-9]+::)");
  static const std::regex kEmail(R"([A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,})");
  static const std::regex kSealed(R"(cursor-safe-storage:v1:[A-Za-z0-9+/=]+)");
  std::string out(text);
  out = std::regex_replace(out, kJwt, "<jwt>");
  out = std::regex_replace(out, kUser, "user_<redacted>::");
  out = std::regex_replace(out, kEmail, "<email>");
  out = std::regex_replace(out, kSealed, "<sealed>");
  return out;
}

}  // namespace cpu
