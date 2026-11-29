#include "tray_icon.hpp"

#include "icon_renderer.hpp"
#include "settings.hpp"

#include <shellapi.h>

#include <algorithm>
#include <cstdint>

namespace cpu::win {
namespace {

constexpr UINT kTrayMessage = WM_APP + 1;
constexpr UINT kRefresh = 1;
constexpr UINT kSettings = 2;
constexpr UINT kExit = 3;
constexpr UINT_PTR kLayoutTimer = 2;

COLORREF levelColor(cpu::AlertLevel level, const cpu::Settings& settings) {
  const std::string* hex = &settings.colorNormal;
  if (level == cpu::AlertLevel::Warn) {
    hex = &settings.colorWarn;
  } else if (level == cpu::AlertLevel::Critical) {
    hex = &settings.colorCritical;
  }
  int r = 232;
  int g = 238;
  int b = 247;
  cpu::parseHexColor(*hex, r, g, b);
  return RGB(r, g, b);
}

}  // namespace

void TrayIcon::create(HINSTANCE instance) {
  instance_ = instance;
  WNDCLASSW message{};
  message.lpfnWndProc = proc;
  message.hInstance = instance;
  message.lpszClassName = L"CursorPlanUsageMessage";
  RegisterClassW(&message);
  hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW, message.lpszClassName, L"Cursor Plan Usage", WS_POPUP, 0, 0, 0,
                          0, nullptr, nullptr, instance, this);

  WNDCLASSW label{};
  label.lpfnWndProc = labelProc;
  label.hInstance = instance;
  label.lpszClassName = L"CursorPlanUsageLabel";
  label.hCursor = LoadCursor(nullptr, IDC_ARROW);
  RegisterClassW(&label);
  label_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
                           label.lpszClassName, L"", WS_POPUP, 0, 0, 10, 10, hwnd_, nullptr, instance, this);
  SetTimer(hwnd_, kLayoutTimer, 5000, nullptr);
  addIcon();
}

void TrayIcon::destroy() {
  if (hwnd_) {
    KillTimer(hwnd_, kLayoutTimer);
  }
  if (added_ && hwnd_) {
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = hwnd_;
    data.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &data);
    added_ = false;
  }
  if (icon_) {
    DestroyIcon(icon_);
    icon_ = nullptr;
  }
  if (labelDc_ && labelStock_) {
    SelectObject(labelDc_, labelStock_);
  }
  if (labelBmp_) {
    DeleteObject(labelBmp_);
    labelBmp_ = nullptr;
  }
  if (labelDc_) {
    DeleteDC(labelDc_);
    labelDc_ = nullptr;
  }
  if (label_) {
    DestroyWindow(label_);
    label_ = nullptr;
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

static void copyWide(wchar_t* dest, size_t cap, const wchar_t* src) {
  if (cap == 0) {
    return;
  }
  size_t i = 0;
  for (; src[i] && i + 1 < cap; ++i) {
    dest[i] = src[i];
  }
  dest[i] = L'\0';
}

COLORREF TrayIcon::currentColor() const { return levelColor(level_, settings_); }

void TrayIcon::addIcon() {
  NOTIFYICONDATAW data{};
  data.cbSize = sizeof(data);
  data.hWnd = hwnd_;
  data.uID = 1;
  data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
  data.uCallbackMessage = kTrayMessage;
  data.hIcon = icon_ ? icon_ : LoadIconW(instance_, MAKEINTRESOURCEW(1));
  copyWide(data.szTip, sizeof(data.szTip) / sizeof(data.szTip[0]), L"Cursor Plan Usage");
  added_ = Shell_NotifyIconW(NIM_ADD, &data) == TRUE;
}

void TrayIcon::update(const std::string& iconText, cpu::AlertLevel level, const std::string& tooltip,
                      const cpu::Settings& settings) {
  const std::wstring wide = widen(iconText);
  const std::wstring tip = clipTip(widen(tooltip));
  const std::wstring key = wide + L"|" + std::to_wstring(static_cast<int>(level)) + L"|" +
                           widen(settings.colorNormal) + widen(settings.colorWarn) +
                           widen(settings.colorCritical) + L"|" + widen(settings.textSize);
  const bool visualChanged = key != renderKey_;
  iconText_ = wide;
  level_ = level;
  settings_ = settings;
  tooltip_ = tip;
  if (visualChanged) {
    renderKey_ = key;
    std::wstring line1;
    std::wstring line2;
    splitStatusText(wide, line1, line2);
    const int size = std::max(GetSystemMetrics(SM_CXSMICON), 32);
    HICON next = renderStatusIcon(line1, line2, currentColor(), size);
    if (next) {
      if (icon_) {
        DestroyIcon(icon_);
      }
      icon_ = next;
    }
    paintLabel();
  }
  if (!added_) {
    addIcon();
  }
  NOTIFYICONDATAW data{};
  data.cbSize = sizeof(data);
  data.hWnd = hwnd_;
  data.uID = 1;
  data.uFlags = NIF_ICON | NIF_TIP;
  data.hIcon = icon_ ? icon_ : LoadIconW(instance_, MAKEINTRESOURCEW(1));
  copyWide(data.szTip, sizeof(data.szTip) / sizeof(data.szTip[0]),
           tip.empty() ? L"Cursor Plan Usage" : tip.c_str());
  if (added_) {
    Shell_NotifyIconW(NIM_MODIFY, &data);
  }
  positionLabel();
}

void TrayIcon::showBalloon(const std::wstring& message) {
  if (!added_) {
    return;
  }
  NOTIFYICONDATAW data{};
  data.cbSize = sizeof(data);
  data.hWnd = hwnd_;
  data.uID = 1;
  data.uFlags = NIF_INFO;
  data.dwInfoFlags = NIIF_WARNING;
  copyWide(data.szInfoTitle, sizeof(data.szInfoTitle) / sizeof(data.szInfoTitle[0]), L"Cursor Plan Usage");
  copyWide(data.szInfo, sizeof(data.szInfo) / sizeof(data.szInfo[0]), message.c_str());
  Shell_NotifyIconW(NIM_MODIFY, &data);
}

void TrayIcon::paintLabel() {
  if (!label_) {
    return;
  }
  const int dpi = dpiFor(label_);
  const int fontPx = scale(cpu::textSizePx(settings_.textSize), dpi);
  HDC screen = GetDC(nullptr);
  if (!labelDc_) {
    labelDc_ = CreateCompatibleDC(screen);
  }
  HFONT font = CreateFontW(-fontPx, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
  HGDIOBJ oldFont = SelectObject(labelDc_, font);
  SIZE size{};
  const std::wstring& text = iconText_.empty() ? std::wstring(L"CM --  ·  OM --") : iconText_;
  GetTextExtentPoint32W(labelDc_, text.c_str(), static_cast<int>(text.size()), &size);
  const int padX = std::max(6, fontPx / 2);
  const int w = size.cx + padX * 2;
  const int h = size.cy + std::max(4, fontPx / 3);
  HBITMAP placeholder = CreateCompatibleBitmap(screen, 1, 1);
  if (labelBmp_) {
    SelectObject(labelDc_, placeholder);
    DeleteObject(labelBmp_);
    labelBmp_ = nullptr;
  }
  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = w;
  info.bmiHeader.biHeight = -h;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;
  labelBmp_ = CreateDIBSection(labelDc_, &info, DIB_RGB_COLORS, &labelBits_, nullptr, 0);
  if (!labelBmp_) {
    if (labelStock_) {
      SelectObject(labelDc_, labelStock_);
    }
    SelectObject(labelDc_, oldFont);
    DeleteObject(font);
    DeleteObject(placeholder);
    ReleaseDC(nullptr, screen);
    return;
  }
  const HGDIOBJ previous = SelectObject(labelDc_, labelBmp_);
  if (!labelStock_ && previous != placeholder) {
    labelStock_ = previous;
  }
  RECT rc{0, 0, w, h};
  HBRUSH black = CreateSolidBrush(RGB(0, 0, 0));
  FillRect(labelDc_, &rc, black);
  DeleteObject(black);
  SetBkMode(labelDc_, TRANSPARENT);
  SetTextColor(labelDc_, currentColor());
  DrawTextW(labelDc_, text.c_str(), -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
  if (labelBits_) {
    const COLORREF color = currentColor();
    const int peak = std::max(std::max<int>(GetRValue(color), GetGValue(color)),
                              std::max<int>(GetBValue(color), 1));
    auto* pixels = static_cast<uint32_t*>(labelBits_);
    const int count = w * h;
    for (int i = 0; i < count; ++i) {
      const uint32_t pixel = pixels[i];
      const int b = pixel & 0xff;
      const int g = (pixel >> 8) & 0xff;
      const int r = (pixel >> 16) & 0xff;
      const int maxChannel = std::max({r, g, b});
      const int coverage = std::min(255, maxChannel * 255 / peak);
      const int rr = GetRValue(color) * coverage / 255;
      const int gg = GetGValue(color) * coverage / 255;
      const int bb = GetBValue(color) * coverage / 255;
      pixels[i] = (static_cast<uint32_t>(coverage) << 24) | (static_cast<uint32_t>(rr) << 16) |
                  (static_cast<uint32_t>(gg) << 8) | static_cast<uint32_t>(bb);
    }
  }
  labelW_ = w;
  labelH_ = h;
  labelPixelsDirty_ = true;
  SelectObject(labelDc_, oldFont);
  DeleteObject(font);
  // labelBmp_ is selected, so the scratch bitmap is not.
  DeleteObject(placeholder);
  (void)previous;
  ReleaseDC(nullptr, screen);
  positionLabel();
}

void TrayIcon::positionLabel() {
  if (!label_ || labelW_ <= 0) {
    return;
  }
  HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
  if (!tray || !labelDc_ || !labelBmp_) {
    ShowWindow(label_, SW_HIDE);
    labelPlaced_ = false;
    return;
  }
  APPBARDATA bar{};
  bar.cbSize = sizeof(bar);
  const UINT state = static_cast<UINT>(SHAppBarMessage(ABM_GETSTATE, &bar));
  if (state & ABS_AUTOHIDE) {
    ShowWindow(label_, SW_HIDE);
    labelPlaced_ = false;
    return;
  }
  RECT task{};
  GetWindowRect(tray, &task);
  HWND notify = FindWindowExW(tray, nullptr, L"TrayNotifyWnd", nullptr);
  RECT anchor = task;
  if (!notify || !GetWindowRect(notify, &anchor)) {
    anchor = task;
  }
  const bool vertical = (task.right - task.left) < (task.bottom - task.top);
  int x = 0;
  int y = 0;
  if (!vertical) {
    x = anchor.left - labelW_ - 6;
    y = anchor.top + ((anchor.bottom - anchor.top) - labelH_) / 2;
    if (x < task.left) {
      x = task.left + 4;
    }
  } else {
    x = anchor.left + ((anchor.right - anchor.left) - labelW_) / 2;
    y = anchor.top - labelH_ - 4;
    if (y < task.top) {
      y = task.top + 4;
    }
  }
  if (!labelPixelsDirty_ && labelPlaced_ && labelX_ == x && labelY_ == y && IsWindowVisible(label_)) {
    return;
  }
  POINT origin{x, y};
  SIZE size{labelW_, labelH_};
  POINT src{0, 0};
  BLENDFUNCTION blend{};
  blend.BlendOp = AC_SRC_OVER;
  blend.SourceConstantAlpha = 255;
  blend.AlphaFormat = AC_SRC_ALPHA;
  HGDIOBJ old = SelectObject(labelDc_, labelBmp_);
  UpdateLayeredWindow(label_, nullptr, &origin, &size, labelDc_, &src, 0, &blend, ULW_ALPHA);
  SelectObject(labelDc_, old);
  labelX_ = x;
  labelY_ = y;
  labelPlaced_ = true;
  labelPixelsDirty_ = false;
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

LRESULT CALLBACK TrayIcon::labelProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  TrayIcon* self = nullptr;
  if (msg == WM_NCCREATE) {
    auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
    self = static_cast<TrayIcon*>(create->lpCreateParams);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  } else {
    self = reinterpret_cast<TrayIcon*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  }
  if (!self) {
    return DefWindowProcW(hwnd, msg, wparam, lparam);
  }
  return self->handleLabel(hwnd, msg, wparam, lparam);
}

LRESULT TrayIcon::handle(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  switch (msg) {
    case kTrayMessage:
      if (lparam == WM_LBUTTONUP || lparam == WM_LBUTTONDBLCLK) {
        onLeftClick();
        return 0;
      }
      if (lparam == WM_RBUTTONUP) {
        showMenu();
        return 0;
      }
      break;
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
    case WM_TIMER:
      if (wparam == kLayoutTimer) {
        positionLabel();
        return 0;
      }
      break;
    case WM_DISPLAYCHANGE:
    case WM_SETTINGCHANGE:
    case WM_DPICHANGED:
      positionLabel();
      return 0;
    default:
      break;
  }
  if (hook_ && hook_(msg, wparam, lparam)) {
    return 0;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT TrayIcon::handleLabel(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  (void)hwnd;
  switch (msg) {
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
      onLeftClick();
      return 0;
    case WM_RBUTTONUP:
      showMenu();
      return 0;
    default:
      break;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

}  // namespace cpu::win
