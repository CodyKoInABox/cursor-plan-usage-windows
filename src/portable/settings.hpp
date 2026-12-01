#pragma once

#include "types.hpp"

#include <string>

namespace cpu {

Settings defaultSettings();
Settings normalizeSettings(Settings settings);
Settings loadSettings(const std::string& path);
void saveSettings(const std::string& path, const Settings& settings);

// 6 hex digits, optional leading '#'. Returns false when the text is not a color.
bool parseHexColor(std::string_view text, int& r, int& g, int& b);
// How much to grow or shrink the digits inside the notification icon.
// small = -1, medium = 0, large = 1. The bitmap stays the size of the tray slot.
int iconGlyphBias(const std::string& textSize);

std::string settingsFileFor(std::string_view platform, std::string_view home,
                            std::string_view appData = {});
std::string alertsFileFor(std::string_view platform, std::string_view home,
                          std::string_view appData = {});

}  // namespace cpu
