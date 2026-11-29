#pragma once

#include <cctype>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace cpu {

inline void wipe(std::string& s) {
  if (s.empty()) {
    return;
  }
  volatile char* p = &s[0];
  for (size_t i = 0; i < s.size(); ++i) {
    p[i] = '\0';
  }
  s.clear();
}

inline std::string_view trimView(std::string_view s) {
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) {
    s.remove_prefix(1);
  }
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) {
    s.remove_suffix(1);
  }
  return s;
}

inline std::string trim(std::string_view s) {
  return std::string(trimView(s));
}

// JavaScript Math.round for non-negative values (half away from zero / half up).
inline int jsRound(double v) {
  if (!(v == v) || v > 1e15 || v < -1e15) {
    return 0;
  }
  if (v >= 0) {
    return static_cast<int>(v + 0.5);
  }
  return static_cast<int>(v - 0.5);
}

inline std::string formatPercent(double v) {
  if (!(v == v)) {
    v = 0;
  }
  const int tenths = static_cast<int>(v >= 0 ? v * 10.0 + 0.5 : v * 10.0 - 0.5);
  const int sign = tenths < 0 ? -1 : 1;
  const int absTenths = tenths < 0 ? -tenths : tenths;
  const int whole = absTenths / 10;
  const int frac = absTenths % 10;
  std::string out = sign < 0 ? "-" : "";
  out += std::to_string(whole);
  if (frac != 0) {
    out.push_back('.');
    out.push_back(static_cast<char>('0' + frac));
  }
  out.push_back('%');
  return out;
}

// "CM 45% · OM 20%" — U+00B7 MIDDLE DOT, matching the extension status bar.
inline std::string statusText(int cm, int om) {
  return "CM " + std::to_string(cm) + "% \xC2\xB7 OM " + std::to_string(om) + "%";
}

inline constexpr const char* kEmptyStatusText = "CM -- \xC2\xB7 OM --";

// Always quote a Windows Run-key command. Internal quotes are backslash-escaped.
inline std::string quoteWindowsCommand(std::string_view exe) {
  std::string out = "\"";
  for (char c : exe) {
    if (c == '"') {
      out += "\\\"";
    } else {
      out.push_back(c);
    }
  }
  out.push_back('"');
  return out;
}

}  // namespace cpu
