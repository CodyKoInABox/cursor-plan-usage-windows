#include "settings.hpp"

#include "paths.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <utility>

namespace cpu {
namespace {

std::string lower(std::string s) {
  for (char& c : s) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return s;
}

int hexNibble(char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'a' && c <= 'f') {
    return c - 'a' + 10;
  }
  if (c >= 'A' && c <= 'F') {
    return c - 'A' + 10;
  }
  return -1;
}

bool parseBool(std::string_view text, bool fallback) {
  const auto v = lower(trim(std::string(text)));
  if (v == "1" || v == "true" || v == "yes" || v == "on") {
    return true;
  }
  if (v == "0" || v == "false" || v == "no" || v == "off") {
    return false;
  }
  return fallback;
}

std::string normalizeApiBase(std::string url) {
  url = trim(url);
  while (!url.empty() && url.back() == '/') {
    url.pop_back();
  }
  if (url.rfind("https://", 0) != 0) {
    return defaultSettings().apiBaseUrl;
  }
  const auto rest = url.substr(8);
  if (rest.empty() || rest.find('@') != std::string::npos || rest.find(' ') != std::string::npos) {
    return defaultSettings().apiBaseUrl;
  }
  return url;
}

std::string normalizeTextSize(std::string size) {
  size = lower(trim(size));
  if (size == "small" || size == "large") {
    return size;
  }
  return "medium";
}

std::string normalizeTheme(std::string theme) {
  theme = lower(trim(theme));
  if (theme == "light" || theme == "dark") {
    return theme;
  }
  return "system";
}

std::string normalizeColor(std::string text, const std::string& fallback) {
  int r = 0;
  int g = 0;
  int b = 0;
  if (!parseHexColor(text, r, g, b)) {
    return fallback;
  }
  char buf[8];
  std::snprintf(buf, sizeof(buf), "%02X%02X%02X", r, g, b);
  return buf;
}

}  // namespace

Settings defaultSettings() { return {}; }

bool parseHexColor(std::string_view text, int& r, int& g, int& b) {
  text = trimView(text);
  if (!text.empty() && text.front() == '#') {
    text.remove_prefix(1);
  }
  if (text.size() != 6) {
    return false;
  }
  int v = 0;
  for (char c : text) {
    const int n = hexNibble(c);
    if (n < 0) {
      return false;
    }
    v = (v << 4) | n;
  }
  r = (v >> 16) & 0xff;
  g = (v >> 8) & 0xff;
  b = v & 0xff;
  return true;
}

int iconGlyphBias(const std::string& textSize) {
  if (textSize == "small") {
    return -1;
  }
  if (textSize == "large") {
    return 1;
  }
  return 0;
}

Settings normalizeSettings(Settings settings) {
  const Settings defaults;
  if (settings.refreshIntervalSeconds < 30) {
    settings.refreshIntervalSeconds = 30;
  }
  if (settings.refreshIntervalSeconds > 24 * 60 * 60) {
    settings.refreshIntervalSeconds = 24 * 60 * 60;
  }
  settings.warnThreshold = std::max(1, std::min(100, settings.warnThreshold));
  settings.criticalThreshold = std::max(1, std::min(100, settings.criticalThreshold));
  if (settings.warnThreshold > settings.criticalThreshold) {
    std::swap(settings.warnThreshold, settings.criticalThreshold);
  }
  settings.theme = normalizeTheme(settings.theme);
  settings.textSize = normalizeTextSize(settings.textSize);
  settings.colorNormal = normalizeColor(settings.colorNormal, defaults.colorNormal);
  settings.colorWarn = normalizeColor(settings.colorWarn, defaults.colorWarn);
  settings.colorCritical = normalizeColor(settings.colorCritical, defaults.colorCritical);
  settings.apiBaseUrl = normalizeApiBase(settings.apiBaseUrl);
  return settings;
}

Settings applySettingsDialog(const Settings& current, const Settings& dialog) {
  Settings next = current;
  next.refreshIntervalSeconds = dialog.refreshIntervalSeconds;
  next.warnThreshold = dialog.warnThreshold;
  next.criticalThreshold = dialog.criticalThreshold;
  next.startWithWindows = dialog.startWithWindows;
  next.theme = dialog.theme;
  return normalizeSettings(next);
}

Settings loadSettings(const std::string& path) {
  Settings settings;
  std::ifstream in(path);
  if (!in) {
    return settings;
  }
  std::string line;
  bool sawPopupX = false;
  bool sawPopupY = false;
  int popupX = 0;
  int popupY = 0;
  while (std::getline(in, line)) {
    const auto trimmed = trim(line);
    if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';') {
      continue;
    }
    const auto eq = trimmed.find('=');
    if (eq == std::string::npos) {
      continue;
    }
    const auto key = lower(trim(trimmed.substr(0, eq)));
    auto value = trim(trimmed.substr(eq + 1));
    // Ignore anything that looks like a credential, even if a hand-edited file has it.
    if (key.find("token") != std::string::npos || key.find("password") != std::string::npos ||
        key.find("email") != std::string::npos || key == "authorization") {
      continue;
    }
    try {
      if (key == "refresh_interval_seconds") {
        settings.refreshIntervalSeconds = std::stoi(value);
      } else if (key == "warn_threshold") {
        settings.warnThreshold = std::stoi(value);
      } else if (key == "critical_threshold") {
        settings.criticalThreshold = std::stoi(value);
      } else if (key == "start_with_windows") {
        settings.startWithWindows = parseBool(value, false);
      } else if (key == "theme") {
        settings.theme = value;
      } else if (key == "lite_mode") {
        settings.liteMode = parseBool(value, false);
      } else if (key == "popup_x") {
        popupX = std::stoi(value);
        sawPopupX = true;
      } else if (key == "popup_y") {
        popupY = std::stoi(value);
        sawPopupY = true;
      } else if (key == "api_base_url") {
        settings.apiBaseUrl = value;
      }
    } catch (...) {
      // Keep the default for this key.
    }
  }
  if (sawPopupX && sawPopupY) {
    settings.hasPopupPosition = true;
    settings.popupX = popupX;
    settings.popupY = popupY;
  }
  return normalizeSettings(settings);
}

void saveSettings(const std::string& path, const Settings& input) {
  const Settings settings = normalizeSettings(input);
  const auto parent = std::filesystem::path(path).parent_path();
  if (!parent.empty()) {
    std::filesystem::create_directories(parent);
  }
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) {
    return;
  }
  out << "# cursor-plan-usage-windows settings. Never store a token here.\n";
  out << "refresh_interval_seconds=" << settings.refreshIntervalSeconds << "\n";
  out << "warn_threshold=" << settings.warnThreshold << "\n";
  out << "critical_threshold=" << settings.criticalThreshold << "\n";
  out << "start_with_windows=" << (settings.startWithWindows ? "1" : "0") << "\n";
  out << "theme=" << settings.theme << "\n";
  out << "lite_mode=" << (settings.liteMode ? "1" : "0") << "\n";
  if (settings.hasPopupPosition) {
    out << "popup_x=" << settings.popupX << "\n";
    out << "popup_y=" << settings.popupY << "\n";
  }
  out << "api_base_url=" << settings.apiBaseUrl << "\n";
}

std::string settingsFileFor(std::string_view platform, std::string_view home,
                            std::string_view appData) {
  return pathJoin(platform == "win32", {appConfigDirFor(platform, home, appData), "settings.ini"});
}

std::string alertsFileFor(std::string_view platform, std::string_view home,
                          std::string_view appData) {
  return pathJoin(platform == "win32", {appConfigDirFor(platform, home, appData), "alerts.json"});
}

}  // namespace cpu
