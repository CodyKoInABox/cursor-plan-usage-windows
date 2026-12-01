#pragma once

#include "win_text.hpp"

namespace cpu::win {

// Colors, fonts, and brushes for one window. Follows the Windows app theme
// (AppsUseLightTheme) unless setPreference is "light" or "dark". Also follows
// the window DPI. GDI objects are created in update() and released in destroy().
class Theme {
 public:
  void destroy();
  // "system" reads AppsUseLightTheme. "light" and "dark" override it.
  void setPreference(std::string_view preference);
  // Returns true when the colors or fonts were recreated.
  bool update(HWND hwnd);

  bool light = false;
  int dpi = 96;
  COLORREF window = 0;
  COLORREF text = 0;
  COLORREF muted = 0;
  COLORREF track = 0;
  COLORREF line = 0;
  COLORREF button = 0;
  COLORREF buttonHot = 0;
  COLORREF field = 0;
  HBRUSH windowBrush = nullptr;
  HBRUSH trackBrush = nullptr;
  HBRUSH buttonBrush = nullptr;
  HBRUSH buttonHotBrush = nullptr;
  HBRUSH fieldBrush = nullptr;
  HPEN linePen = nullptr;
  HFONT small = nullptr;
  HFONT body = nullptr;
  HFONT title = nullptr;
  HFONT hero = nullptr;

 private:
  // 0 system, 1 light, 2 dark.
  int preference_ = 0;
  bool ready_ = false;
};

// HKCU\...\Themes\Personalize\AppsUseLightTheme. Missing value means light.
bool appsUseLightTheme();
// Resolved app theme: an explicit light or dark preference, otherwise the registry.
bool resolvedLightTheme(std::string_view preference);
// WM_SETTINGCHANGE that carries the Windows app theme ("ImmersiveColorSet").
bool immersiveColorSet(WPARAM wparam, LPARAM lparam);

// Darkens or lightens `fg` when it would disappear on `bg`. Hue is kept.
COLORREF readableOn(COLORREF fg, COLORREF bg);

void roundWindow(HWND hwnd, int radius);
void paintRoundRect(HDC dc, RECT rc, int radius, HBRUSH fill);
void strokeRoundRect(HDC dc, RECT rc, int radius, HPEN pen);

}  // namespace cpu::win
