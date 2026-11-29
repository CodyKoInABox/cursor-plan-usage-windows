#include "billing.hpp"

#include "strings.hpp"

#include <cmath>
#include <cstdio>
#include <ctime>

namespace cpu {
namespace {

bool allDigits(std::string_view s) {
  if (s.empty()) {
    return false;
  }
  for (char c : s) {
    if (c < '0' || c > '9') {
      return false;
    }
  }
  return true;
}

bool parseIntStrict(std::string_view s, int& out) {
  if (!allDigits(s)) {
    return false;
  }
  long v = 0;
  for (char c : s) {
    v = v * 10 + (c - '0');
  }
  out = static_cast<int>(v);
  return true;
}

bool isLeap(int y) {
  return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
}

int daysInMonth(int y, int m) {
  static const int kDays[] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (m == 2 && isLeap(y)) {
    return 29;
  }
  if (m < 1 || m > 12) {
    return 0;
  }
  return kDays[m];
}

// Howard Hinnant, days since 1970-01-01.
int64_t daysFromCivil(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return static_cast<int64_t>(era) * 146097 + static_cast<int64_t>(doe) - 719468;
}

struct Ymd {
  int y;
  unsigned m;
  unsigned d;
};

Ymd civilFromDays(int64_t z) {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = static_cast<unsigned>(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  int y = static_cast<int>(yoe) + static_cast<int>(era) * 400;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  const unsigned d = doy - (153 * mp + 2) / 5 + 1;
  const unsigned m = mp < 10 ? mp + 3 : mp - 9;
  y += (m <= 2);
  return {y, m, d};
}

const char* monthName(unsigned m) {
  static const char* kNames[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                 "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  if (m < 1 || m > 12) {
    return "???";
  }
  return kNames[m - 1];
}

bool isNumericCycle(std::string_view s) {
  if (s.empty()) {
    return false;
  }
  size_t i = 0;
  if (s[i] == '.') {
    return false;
  }
  bool sawDigit = false;
  for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i) {
    sawDigit = true;
  }
  if (!sawDigit) {
    return false;
  }
  if (i == s.size()) {
    return true;
  }
  if (s[i] != '.') {
    return false;
  }
  ++i;
  if (i == s.size()) {
    return false;
  }
  for (; i < s.size(); ++i) {
    if (s[i] < '0' || s[i] > '9') {
      return false;
    }
  }
  return true;
}

std::optional<int64_t> fromNumeric(double n) {
  if (!std::isfinite(n)) {
    return std::nullopt;
  }
  if (n < 1e12) {
    return static_cast<int64_t>(n * 1000.0);
  }
  return static_cast<int64_t>(n);
}

std::optional<int64_t> parseIso(std::string_view s) {
  if (s.size() < 10 || s[4] != '-' || s[7] != '-') {
    return std::nullopt;
  }
  int y = 0;
  int m = 0;
  int d = 0;
  if (!parseIntStrict(s.substr(0, 4), y) || !parseIntStrict(s.substr(5, 2), m) ||
      !parseIntStrict(s.substr(8, 2), d)) {
    return std::nullopt;
  }
  int hh = 0;
  int mm = 0;
  int ss = 0;
  int millis = 0;
  int offsetMin = 0;
  size_t i = 10;
  if (i < s.size()) {
    if (s[i] != 'T' && s[i] != 't' && s[i] != ' ') {
      return std::nullopt;
    }
    ++i;
    if (i + 8 > s.size() || s[i + 2] != ':' || s[i + 5] != ':') {
      return std::nullopt;
    }
    if (!parseIntStrict(s.substr(i, 2), hh) || !parseIntStrict(s.substr(i + 3, 2), mm) ||
        !parseIntStrict(s.substr(i + 6, 2), ss)) {
      return std::nullopt;
    }
    i += 8;
    if (i < s.size() && s[i] == '.') {
      ++i;
      int digits = 0;
      int frac = 0;
      while (i < s.size() && s[i] >= '0' && s[i] <= '9' && digits < 3) {
        frac = frac * 10 + (s[i] - '0');
        ++digits;
        ++i;
      }
      while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
        ++i;
      }
      while (digits < 3) {
        frac *= 10;
        ++digits;
      }
      millis = frac;
    }
    if (i < s.size() && (s[i] == 'Z' || s[i] == 'z')) {
      ++i;
    } else if (i < s.size() && (s[i] == '+' || s[i] == '-')) {
      const int sign = s[i] == '+' ? 1 : -1;
      ++i;
      int oh = 0;
      int om = 0;
      if (i + 5 <= s.size() && s[i + 2] == ':') {
        if (!parseIntStrict(s.substr(i, 2), oh) || !parseIntStrict(s.substr(i + 3, 2), om)) {
          return std::nullopt;
        }
        i += 5;
      } else if (i + 4 <= s.size()) {
        if (!parseIntStrict(s.substr(i, 2), oh) || !parseIntStrict(s.substr(i + 2, 2), om)) {
          return std::nullopt;
        }
        i += 4;
      } else {
        return std::nullopt;
      }
      offsetMin = sign * (oh * 60 + om);
    }
  }
  if (i != s.size()) {
    return std::nullopt;
  }
  if (m < 1 || m > 12 || d < 1 || d > daysInMonth(y, m)) {
    return std::nullopt;
  }
  if (hh > 23 || mm > 59 || ss > 60) {
    return std::nullopt;
  }
  const int64_t days = daysFromCivil(y, static_cast<unsigned>(m), static_cast<unsigned>(d));
  const int64_t epoch = days * 86400000LL + (static_cast<int64_t>(hh) * 3600 + mm * 60 + ss) * 1000LL +
                        millis;
  return epoch - static_cast<int64_t>(offsetMin) * 60000LL;
}

}  // namespace

std::optional<int64_t> parseCycleEndMs(double value) { return fromNumeric(value); }

std::optional<int64_t> parseCycleEndMs(std::string_view value) {
  const std::string_view s = trimView(value);
  if (s.empty()) {
    return std::nullopt;
  }
  if (isNumericCycle(s)) {
    try {
      return fromNumeric(std::stod(std::string(s)));
    } catch (...) {
      return std::nullopt;
    }
  }
  return parseIso(s);
}

std::optional<std::string> fmtResetCountdown(std::optional<int64_t> endMs, int64_t nowMs) {
  if (!endMs) {
    return std::nullopt;
  }
  const int64_t remaining = *endMs - nowMs;
  if (remaining <= 0) {
    return std::string("reset pending");
  }
  const int64_t mins = remaining / 60000;
  if (mins < 1) {
    return std::string("resets in <1m");
  }
  if (mins < 60) {
    return "resets in " + std::to_string(mins) + "m";
  }
  const int64_t hours = mins / 60;
  if (hours < 24) {
    return "resets in " + std::to_string(hours) + "h " + std::to_string(mins % 60) + "m";
  }
  return "resets in " + std::to_string(hours / 24) + "d " + std::to_string(hours % 24) + "h";
}

std::string formatIsoUtc(int64_t ms) {
  int64_t secs = ms / 1000;
  int millis = static_cast<int>(ms % 1000);
  if (millis < 0) {
    millis += 1000;
    --secs;
  }
  const std::time_t t = static_cast<std::time_t>(secs);
  std::tm tm{};
#if defined(_WIN32)
  gmtime_s(&tm, &t);
#else
  gmtime_r(&t, &tm);
#endif
  char buf[80];
  std::snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", tm.tm_year + 1900,
                tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, millis);
  return buf;
}

std::string formatUtcDate(int64_t ms) {
  int64_t secs = ms / 1000;
  if (ms < 0 && ms % 1000 != 0) {
    --secs;
  }
  const Ymd ymd = civilFromDays(secs / 86400);
  // floor div for negative is not needed for billing dates.
  return monthName(ymd.m) + std::string(" ") + std::to_string(ymd.d) + ", " + std::to_string(ymd.y);
}

std::string formatLocalTime(int64_t ms) {
  const std::time_t t = static_cast<std::time_t>(ms / 1000);
  std::tm tm{};
#if defined(_WIN32)
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
  char buf[64];
  if (std::strftime(buf, sizeof(buf), "%b %d, %H:%M", &tm) == 0) {
    return formatIsoUtc(ms);
  }
  return buf;
}

}  // namespace cpu
