#include "theme.hpp"

#include <cctype>
#include <cstdlib>
#include <string>

namespace cpu::win {
namespace {

int luma(COLORREF color) {
  return (GetRValue(color) * 299 + GetGValue(color) * 587 + GetBValue(color) * 114) / 1000;
}

int CALLBACK fontFound(const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM param) {
  *reinterpret_cast<bool*>(param) = true;
  return 0;
}

bool fontInstalled(const wchar_t* name) {
  HDC dc = GetDC(nullptr);
  LOGFONTW lf{};
  lf.lfCharSet = DEFAULT_CHARSET;
  wcsncpy(lf.lfFaceName, name, LF_FACESIZE - 1);
  lf.lfFaceName[LF_FACESIZE - 1] = L'\0';
  bool found = false;
  EnumFontFamiliesExW(dc, &lf, fontFound, reinterpret_cast<LPARAM>(&found), 0);
  ReleaseDC(nullptr, dc);
  return found;
}

const wchar_t* textFace() {
  static const wchar_t* face = nullptr;
  if (!face) {
    face = fontInstalled(L"Segoe UI Variable Text") ? L"Segoe UI Variable Text" : L"Segoe UI";
  }
  return face;
}

const wchar_t* displayFace() {
  static const wchar_t* face = nullptr;
  if (!face) {
    face = fontInstalled(L"Segoe UI Variable Display") ? L"Segoe UI Variable Display" : textFace();
  }
  return face;
}

HFONT makeFont(const wchar_t* face, int px, int weight) {
  return CreateFontW(-px, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                     CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
}

HBRUSH solid(COLORREF color) { return CreateSolidBrush(color); }

std::string normalizedPreference(std::string_view preference) {
  std::string value(preference);
  for (char& c : value) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  if (value == "light" || value == "dark") {
    return value;
  }
  return "system";
}

}  // namespace

bool appsUseLightTheme() {
  DWORD light = 1;
  DWORD size = sizeof(light);
  HKEY key = nullptr;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0,
                    KEY_READ, &key) == ERROR_SUCCESS) {
    RegQueryValueExW(key, L"AppsUseLightTheme", nullptr, nullptr, reinterpret_cast<BYTE*>(&light), &size);
    RegCloseKey(key);
  }
  return light != 0;
}

bool resolvedLightTheme(std::string_view preference) {
  const std::string value = normalizedPreference(preference);
  if (value == "light") {
    return true;
  }
  if (value == "dark") {
    return false;
  }
  return appsUseLightTheme();
}

bool immersiveColorSet(WPARAM wparam, LPARAM lparam) {
  if (wparam != 0 || lparam == 0) {
    return false;
  }
  return lstrcmpiW(reinterpret_cast<const wchar_t*>(lparam), L"ImmersiveColorSet") == 0;
}

void Theme::destroy() {
  auto dropBrush = [](HBRUSH& brush) {
    if (brush) {
      DeleteObject(brush);
      brush = nullptr;
    }
  };
  auto dropFont = [](HFONT& font) {
    if (font) {
      DeleteObject(font);
      font = nullptr;
    }
  };
  dropBrush(windowBrush);
  dropBrush(trackBrush);
  dropBrush(buttonBrush);
  dropBrush(buttonHotBrush);
  dropBrush(fieldBrush);
  if (linePen) {
    DeleteObject(linePen);
    linePen = nullptr;
  }
  dropFont(small);
  dropFont(body);
  dropFont(title);
  dropFont(hero);
  ready_ = false;
}

void Theme::setPreference(std::string_view preference) {
  const std::string value = normalizedPreference(preference);
  preference_ = value == "light" ? 1 : value == "dark" ? 2 : 0;
}

bool Theme::update(HWND hwnd) {
  const int nextDpi = hwnd ? dpiFor(hwnd) : 96;
  bool nextLight = appsUseLightTheme();
  if (preference_ == 1) {
    nextLight = true;
  } else if (preference_ == 2) {
    nextLight = false;
  }
  if (ready_ && nextDpi == dpi && nextLight == light) {
    return false;
  }
  destroy();
  dpi = nextDpi;
  light = nextLight;
  if (light) {
    window = RGB(246, 247, 249);
    text = RGB(28, 30, 34);
    muted = RGB(92, 98, 108);
    track = RGB(226, 229, 234);
    line = RGB(214, 218, 224);
    button = RGB(232, 234, 238);
    buttonHot = RGB(220, 224, 230);
    field = RGB(255, 255, 255);
  } else {
    window = RGB(28, 29, 33);
    text = RGB(236, 238, 241);
    muted = RGB(154, 160, 168);
    track = RGB(52, 55, 62);
    line = RGB(62, 66, 74);
    button = RGB(46, 49, 56);
    buttonHot = RGB(60, 64, 72);
    field = RGB(22, 23, 26);
  }
  windowBrush = solid(window);
  trackBrush = solid(track);
  buttonBrush = solid(button);
  buttonHotBrush = solid(buttonHot);
  fieldBrush = solid(field);
  linePen = CreatePen(PS_SOLID, 1, line);
  small = makeFont(textFace(), scale(12, dpi), FW_NORMAL);
  body = makeFont(textFace(), scale(14, dpi), FW_NORMAL);
  title = makeFont(textFace(), scale(15, dpi), FW_SEMIBOLD);
  hero = makeFont(displayFace(), scale(28, dpi), FW_SEMIBOLD);
  ready_ = true;
  return true;
}

COLORREF readableOn(COLORREF fg, COLORREF bg) {
  if (std::abs(luma(fg) - luma(bg)) >= 110) {
    return fg;
  }
  if (luma(bg) > 140) {
    return RGB(GetRValue(fg) * 42 / 100, GetGValue(fg) * 42 / 100, GetBValue(fg) * 42 / 100);
  }
  auto lift = [](int channel) { return 255 - (255 - channel) * 42 / 100; };
  return RGB(lift(GetRValue(fg)), lift(GetGValue(fg)), lift(GetBValue(fg)));
}

void roundWindow(HWND hwnd, int radius) {
  if (!hwnd || radius < 2) {
    return;
  }
  RECT rc{};
  GetWindowRect(hwnd, &rc);
  const int width = rc.right - rc.left;
  const int height = rc.bottom - rc.top;
  if (width < 4 || height < 4) {
    return;
  }
  // Windows 10 clips with a region. Windows 11 also honors the corner preference;
  // the call is ignored where the attribute does not exist.
  HRGN region = CreateRoundRectRgn(0, 0, width + 1, height + 1, radius, radius);
  if (region) {
    SetWindowRgn(hwnd, region, TRUE);
  }
  if (HMODULE dwm = GetModuleHandleW(L"dwmapi.dll")) {
    using SetAttr = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    if (auto set = loadProc<SetAttr>(dwm, "DwmSetWindowAttribute")) {
      const int round = 2;
      set(hwnd, 33, &round, sizeof(round));
    }
  } else if (HMODULE loaded = LoadLibraryW(L"dwmapi.dll")) {
    using SetAttr = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    if (auto set = loadProc<SetAttr>(loaded, "DwmSetWindowAttribute")) {
      const int round = 2;
      set(hwnd, 33, &round, sizeof(round));
    }
  }
}

void paintRoundRect(HDC dc, RECT rc, int radius, HBRUSH fill) {
  HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
  HGDIOBJ oldBrush = SelectObject(dc, fill);
  RoundRect(dc, rc.left, rc.top, rc.right + 1, rc.bottom + 1, radius, radius);
  SelectObject(dc, oldBrush);
  SelectObject(dc, oldPen);
}

void strokeRoundRect(HDC dc, RECT rc, int radius, HPEN pen) {
  HGDIOBJ oldPen = SelectObject(dc, pen);
  HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
  RoundRect(dc, rc.left, rc.top, rc.right, rc.bottom, radius, radius);
  SelectObject(dc, oldBrush);
  SelectObject(dc, oldPen);
}

}  // namespace cpu::win
