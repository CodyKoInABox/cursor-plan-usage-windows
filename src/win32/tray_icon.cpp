#include "tray_icon.hpp"

#include "icon_renderer.hpp"
#include "log.hpp"
#include "settings.hpp"
#include "theme.hpp"

#include <shellapi.h>

#include <string>

namespace cpu::win {
namespace {

constexpr UINT kTrayMessage = WM_APP + 1;
constexpr UINT kRefresh = 1;
constexpr UINT kSettings = 2;
constexpr UINT kExit = 3;

// Fixed identities. Windows stores the overflow-versus-visible choice per GUID.
// Replacing either value makes the icon look new, and the user has to place it again.
constexpr GUID kCmGuid = {0x8f3c1a62, 0x7e4b, 0x4d95, {0xa1, 0xc6, 0x2b, 0x9e, 0x5f, 0x04, 0xd8, 0x73}};
constexpr GUID kOmGuid = {0x1a6e9c40, 0x3d58, 0x4b27, {0x8f, 0x14, 0x6c, 0x0a, 0x2e, 0x7b, 0x5d, 0x91}};

void copyWide(wchar_t* dest, size_t cap, const wchar_t* src) {
  if (cap == 0) {
    return;
  }
  size_t i = 0;
  for (; src[i] && i + 1 < cap; ++i) {
    dest[i] = src[i];
  }
  dest[i] = L'\0';
}

std::wstring digitsFor(const std::string& text, double pct) {
  if (text == "--") {
    return L"--";
  }
  return std::to_wstring(cpu::jsRound(pct));
}

bool defaultIconPalette(const cpu::Settings& settings) {
  const cpu::Settings defaults;
  return settings.colorNormal == defaults.colorNormal && settings.colorWarn == defaults.colorWarn &&
         settings.colorCritical == defaults.colorCritical;
}

int notificationSlot(int dpi) {
  int slot = GetSystemMetrics(SM_CXSMICON);
  if (HMODULE user = GetModuleHandleW(L"user32.dll")) {
    using Fn = int(WINAPI*)(int, UINT);
    if (auto fn = loadProc<Fn>(user, "GetSystemMetricsForDpi")) {
      const int scaled = fn(SM_CXSMICON, static_cast<UINT>(dpi > 0 ? dpi : 96));
      if (scaled > 0) {
        slot = scaled;
      }
    }
  }
  return slot > 0 ? slot : 16;
}

}  // namespace

void TrayIcon::create(HINSTANCE instance) {
  instance_ = instance;
  slots_[0].guid = kCmGuid;
  slots_[0].id = 1;
  slots_[0].label = L"CM";
  slots_[1].guid = kOmGuid;
  slots_[1].id = 2;
  slots_[1].label = L"OM";

  WNDCLASSW message{};
  message.lpfnWndProc = proc;
  message.hInstance = instance;
  message.lpszClassName = L"CursorPlanUsageMessage";
  RegisterClassW(&message);
  hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW, message.lpszClassName, L"Cursor Plan Usage", WS_POPUP, 0, 0, 0,
                          0, nullptr, nullptr, instance, this);
}

void TrayIcon::destroy() {
  for (Slot& slot : slots_) {
    if (slot.added && hwnd_) {
      NOTIFYICONDATAW data{};
      fill(data, slot);
      data.uFlags = NIF_GUID;
      Shell_NotifyIconW(NIM_DELETE, &data);
      slot.added = false;
    }
    if (slot.icon) {
      DestroyIcon(slot.icon);
      slot.icon = nullptr;
    }
  }
  if (hwnd_) {
    DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
}

void TrayIcon::setActions(Action togglePopup, Action refresh, Action settings, Action exit) {
  togglePopup_ = std::move(togglePopup);
  refresh_ = std::move(refresh);
  settingsAction_ = std::move(settings);
  exit_ = std::move(exit);
}

void TrayIcon::setMessageHook(std::function<bool(UINT, WPARAM, LPARAM)> hook) { hook_ = std::move(hook); }

void TrayIcon::fill(NOTIFYICONDATAW& data, const Slot& slot) const {
  data.cbSize = sizeof(data);
  data.hWnd = hwnd_;
  data.uID = slot.id;
  data.guidItem = slot.guid;
  data.uCallbackMessage = kTrayMessage;
}

COLORREF TrayIcon::colorFor(cpu::AlertLevel level) const {
  const std::string* hex = &settings_.colorNormal;
  if (level == cpu::AlertLevel::Warn) {
    hex = &settings_.colorWarn;
  } else if (level == cpu::AlertLevel::Critical) {
    hex = &settings_.colorCritical;
  }
  int r = 232;
  int g = 238;
  int b = 247;
  cpu::parseHexColor(*hex, r, g, b);
  return RGB(r, g, b);
}

int TrayIcon::iconEdge() const {
  const int dpi = hwnd_ ? dpiFor(hwnd_) : 96;
  // Draw at the notification slot. A larger bitmap is scaled by Windows and the
  // pixel font goes soft. Small / medium / large only change the digits inside it.
  return notificationSlot(dpi);
}

void TrayIcon::publish(Slot& slot, bool iconChanged, const std::wstring& tip) {
  NOTIFYICONDATAW data{};
  fill(data, slot);
  const wchar_t* text = tip.empty() ? L"Cursor Plan Usage" : tip.c_str();
  copyWide(data.szTip, sizeof(data.szTip) / sizeof(data.szTip[0]), text);
  HICON shown = slot.icon ? slot.icon : LoadIconW(instance_, MAKEINTRESOURCEW(1));
  data.hIcon = shown;

  if (!slot.added) {
    data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_GUID | NIF_SHOWTIP;
    if (!Shell_NotifyIconW(NIM_ADD, &data)) {
      // A previous run can leave the GUID registered after a crash.
      Shell_NotifyIconW(NIM_DELETE, &data);
      if (!Shell_NotifyIconW(NIM_ADD, &data)) {
        cpu::logError(slot.id == 1 ? "could not add the CM tray icon" : "could not add the OM tray icon");
        return;
      }
    }
    data.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &data);
    slot.added = true;
    return;
  }

  data.uFlags = NIF_TIP | NIF_GUID | NIF_SHOWTIP;
  if (iconChanged) {
    data.uFlags |= NIF_ICON;
  }
  Shell_NotifyIconW(NIM_MODIFY, &data);
}

void TrayIcon::update(const cpu::PopupModel& model, const std::string& tooltip, const cpu::Settings& settings) {
  if (posting_) {
    return;
  }
  posting_ = true;
  model_ = model;
  settings_ = settings;
  hasModel_ = true;
  tooltipSource_ = tooltip;
  tooltip_ = clipTip(widen(tooltip));
  if (!hwnd_) {
    posting_ = false;
    return;
  }

  const std::wstring numbers[2] = {digitsFor(model.cmText, model.cmPct), digitsFor(model.omText, model.omPct)};
  const cpu::AlertLevel levels[2] = {
      model.cmText == "--" ? cpu::AlertLevel::Normal
                           : cpu::levelFor(model.cmPct, 0, std::nullopt, settings.warnThreshold,
                                           settings.criticalThreshold),
      model.omText == "--" ? cpu::AlertLevel::Normal
                           : cpu::levelFor(0, model.omPct, std::nullopt, settings.warnThreshold,
                                           settings.criticalThreshold),
  };
  const int edge = iconEdge();
  lastEdge_ = edge;
  const bool lightTheme = resolvedLightTheme(settings.theme);
  // Built-in colors pick a light tile in the light theme and a dark tile in the dark
  // theme, so the digits stay readable without a manual color. A custom palette keeps
  // the old tile choice, which follows the number color.
  const int tile = defaultIconPalette(settings) ? (lightTheme ? 1 : 0) : -1;
  const std::wstring colorKey = widen(settings.colorNormal) + L"|" + widen(settings.colorWarn) + L"|" +
                                widen(settings.colorCritical);
  for (int i = 0; i < 2; ++i) {
    Slot& slot = slots_[i];
    const std::wstring key = numbers[i] + L"|" + std::to_wstring(static_cast<int>(levels[i])) + L"|" + colorKey +
                             L"|" + widen(settings.textSize) + L"|" + std::to_wstring(edge) + L"|" +
                             std::to_wstring(tile);
    const bool visualChanged = key != slot.renderKey;
    if (visualChanged) {
      HICON next = renderMetricIcon(slot.label, numbers[i], colorFor(levels[i]), edge,
                                   cpu::iconGlyphBias(settings_.textSize), tile);
      if (next) {
        if (slot.icon) {
          DestroyIcon(slot.icon);
        }
        slot.icon = next;
        slot.renderKey = key;
      }
    }
    publish(slot, visualChanged && slot.icon != nullptr, tooltip_);
  }
  posting_ = false;
}

void TrayIcon::showBalloon(const std::wstring& message) {
  if (!slots_[0].added) {
    return;
  }
  NOTIFYICONDATAW data{};
  fill(data, slots_[0]);
  data.uFlags = NIF_INFO | NIF_GUID;
  data.dwInfoFlags = NIIF_WARNING;
  copyWide(data.szInfoTitle, sizeof(data.szInfoTitle) / sizeof(data.szInfoTitle[0]), L"Cursor Plan Usage");
  copyWide(data.szInfo, sizeof(data.szInfo) / sizeof(data.szInfo[0]), message.c_str());
  Shell_NotifyIconW(NIM_MODIFY, &data);
}

void TrayIcon::onLeftClick() {
  const DWORD now = GetTickCount();
  if (now - lastClick_ < GetDoubleClickTime()) {
    return;
  }
  lastClick_ = now;
  if (togglePopup_) {
    togglePopup_();
  }
}

void TrayIcon::showMenu() {
  const DWORD now = GetTickCount();
  if (now - lastMenu_ < 400) {
    return;
  }
  lastMenu_ = now;
  HMENU menu = CreatePopupMenu();
  AppendMenuW(menu, MF_STRING, kRefresh, L"Refresh");
  AppendMenuW(menu, MF_STRING, kSettings, L"Settings");
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, MF_STRING, kExit, L"Exit");
  POINT pt{};
  GetCursorPos(&pt);
  SetForegroundWindow(hwnd_);
  TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd_, nullptr);
  PostMessageW(hwnd_, WM_NULL, 0, 0);
  DestroyMenu(menu);
}

LRESULT CALLBACK TrayIcon::proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  TrayIcon* self = nullptr;
  if (msg == WM_NCCREATE) {
    auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
    self = static_cast<TrayIcon*>(create->lpCreateParams);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    self->hwnd_ = hwnd;
  } else {
    self = reinterpret_cast<TrayIcon*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  }
  if (!self) {
    return DefWindowProcW(hwnd, msg, wparam, lparam);
  }
  return self->handle(hwnd, msg, wparam, lparam);
}

LRESULT TrayIcon::handle(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  switch (msg) {
    case kTrayMessage: {
      // NOTIFYICON_VERSION_4 packs the event in LOWORD(lParam). Older shells pass the
      // event as the whole lParam, and LOWORD of that is the same value.
      const UINT event = LOWORD(lparam);
      if (event == WM_LBUTTONUP || event == WM_LBUTTONDBLCLK || event == NIN_SELECT || event == NIN_KEYSELECT) {
        onLeftClick();
        return 0;
      }
      if (event == WM_RBUTTONUP || event == WM_CONTEXTMENU) {
        showMenu();
        return 0;
      }
      break;
    }
    case WM_COMMAND:
      switch (LOWORD(wparam)) {
        case kRefresh:
          if (refresh_) {
            refresh_();
          }
          return 0;
        case kSettings:
          if (settingsAction_) {
            settingsAction_();
          }
          return 0;
        case kExit:
          if (exit_) {
            exit_();
          }
          return 0;
        default:
          break;
      }
      break;
    case WM_DISPLAYCHANGE:
    case WM_DPICHANGED:
      if (hasModel_ && !posting_ && iconEdge() != lastEdge_) {
        update(model_, tooltipSource_, settings_);
      }
      return 0;
    case WM_SETTINGCHANGE:
      if (immersiveColorSet(wparam, lparam) && hasModel_ && !posting_) {
        update(model_, tooltipSource_, settings_);
      }
      return 0;
    default:
      break;
  }
  if (hook_ && hook_(msg, wparam, lparam)) {
    return 0;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

}  // namespace cpu::win
