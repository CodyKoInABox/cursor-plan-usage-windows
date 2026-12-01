#include "settings_dialog.hpp"

#include "settings.hpp"

#include <commctrl.h>
#include <windowsx.h>

#include <string>

namespace cpu::win {
namespace {

constexpr int kInterval = 5101;
constexpr int kWarn = 5102;
constexpr int kCritical = 5103;
constexpr int kColorNormal = 5106;
constexpr int kColorWarn = 5107;
constexpr int kColorCritical = 5108;
constexpr int kAutostart = 1;
constexpr int kSmall = 2;
constexpr int kMedium = 3;
constexpr int kLarge = 4;
constexpr int kSave = 5;
constexpr int kCancel = 6;
constexpr int kAdvanced = 7;
constexpr int kThemeSystem = 8;
constexpr int kThemeLight = 9;
constexpr int kThemeDark = 10;

void setText(HWND hwnd, const std::wstring& text) { SetWindowTextW(hwnd, text.c_str()); }

std::wstring getText(HWND hwnd) {
  const int n = GetWindowTextLengthW(hwnd);
  std::wstring text(static_cast<size_t>(n), L'\0');
  if (n > 0) {
    GetWindowTextW(hwnd, text.data(), n + 1);
  }
  return text;
}

void textIn(HDC dc, HFONT font, COLORREF color, const wchar_t* text, RECT rc, UINT extra) {
  HGDIOBJ old = SelectObject(dc, font);
  SetTextColor(dc, color);
  DrawTextW(dc, text, -1, &rc, extra | DT_NOPREFIX | DT_SINGLELINE | DT_VCENTER);
  SelectObject(dc, old);
}

HWND makeEdit(HWND parent, HINSTANCE instance, int id, DWORD style) {
  return CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | style, 0, 0, 10, 10, parent,
                         reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, nullptr);
}

}  // namespace

void SettingsDialog::create(HINSTANCE instance, HWND owner) {
  instance_ = instance;
  WNDCLASSW wc{};
  wc.lpfnWndProc = proc;
  wc.hInstance = instance;
  wc.lpszClassName = L"CursorPlanUsageSettings";
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  RegisterClassW(&wc);
  hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, wc.lpszClassName, L"Cursor Plan Usage Settings",
                          WS_POPUP | WS_CLIPCHILDREN, 0, 0, 0, 0, owner, nullptr, instance, this);
}

void SettingsDialog::destroy() {
  auto unhook = [](HWND edit) {
    if (edit) {
      RemoveWindowSubclass(edit, editProc, 1);
    }
  };
  unhook(interval_);
  unhook(warn_);
  unhook(critical_);
  unhook(colorNormal_);
  unhook(colorWarn_);
  unhook(colorCritical_);
  if (bufferDc_ && bufferStock_) {
    SelectObject(bufferDc_, bufferStock_);
  }
  if (buffer_) {
    DeleteObject(buffer_);
    buffer_ = nullptr;
  }
  if (bufferDc_) {
    DeleteDC(bufferDc_);
    bufferDc_ = nullptr;
  }
  theme_.destroy();
  if (hwnd_) {
    DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
}

void SettingsDialog::setSaved(Saved saved) { saved_ = std::move(saved); }

void SettingsDialog::ensureEdits() {
  if (interval_) {
    return;
  }
  interval_ = makeEdit(hwnd_, instance_, kInterval, ES_NUMBER);
  warn_ = makeEdit(hwnd_, instance_, kWarn, ES_NUMBER);
  critical_ = makeEdit(hwnd_, instance_, kCritical, ES_NUMBER);
  colorNormal_ = makeEdit(hwnd_, instance_, kColorNormal, 0);
  colorWarn_ = makeEdit(hwnd_, instance_, kColorWarn, 0);
  colorCritical_ = makeEdit(hwnd_, instance_, kColorCritical, 0);
  for (HWND edit : {interval_, warn_, critical_, colorNormal_, colorWarn_, colorCritical_}) {
    SetWindowSubclass(edit, editProc, 1, reinterpret_cast<DWORD_PTR>(this));
    SendMessageW(edit, EM_SETLIMITTEXT, edit == colorNormal_ || edit == colorWarn_ || edit == colorCritical_ ? 7 : 6,
                 0);
  }
}

void SettingsDialog::moveEdits() {
  auto move = [&](HWND edit, RECT field) {
    const int inset = scale(8, theme_.dpi);
    SetWindowPos(edit, nullptr, field.left + inset, field.top + scale(4, theme_.dpi),
                 (field.right - field.left) - inset * 2, (field.bottom - field.top) - scale(8, theme_.dpi),
                 SWP_NOZORDER);
    SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(theme_.body), TRUE);
  };
  move(interval_, layout_.interval);
  move(warn_, layout_.warn);
  move(critical_, layout_.critical);
  const int swatch = scale(28, theme_.dpi);
  auto moveColor = [&](HWND edit, RECT field) {
    if (!advanced_) {
      ShowWindow(edit, SW_HIDE);
      EnableWindow(edit, FALSE);
      return;
    }
    ShowWindow(edit, SW_SHOW);
    EnableWindow(edit, TRUE);
    RECT box = field;
    box.right -= swatch + scale(8, theme_.dpi);
    move(edit, box);
  };
  moveColor(colorNormal_, layout_.colorNormal);
  moveColor(colorWarn_, layout_.colorWarn);
  moveColor(colorCritical_, layout_.colorCritical);
}

void SettingsDialog::show(const cpu::Settings& settings) {
  if (!hwnd_) {
    return;
  }
  settings_ = settings;
  ensureEdits();
  populate();
  relayout(false);
  ShowWindow(hwnd_, SW_SHOW);
  SetForegroundWindow(hwnd_);
  SetFocus(interval_);
}

void SettingsDialog::populate() {
  setText(interval_, std::to_wstring(settings_.refreshIntervalSeconds));
  setText(warn_, std::to_wstring(settings_.warnThreshold));
  setText(critical_, std::to_wstring(settings_.criticalThreshold));
  autostart_ = settings_.startWithWindows;
  themeIndex_ = 0;
  if (settings_.theme == "light") {
    themeIndex_ = 1;
  } else if (settings_.theme == "dark") {
    themeIndex_ = 2;
  }
  const cpu::Settings defaults;
  advanced_ = settings_.colorNormal != defaults.colorNormal || settings_.colorWarn != defaults.colorWarn ||
              settings_.colorCritical != defaults.colorCritical;
  sizeIndex_ = 1;
  if (settings_.textSize == "small") {
    sizeIndex_ = 0;
  } else if (settings_.textSize == "large") {
    sizeIndex_ = 2;
  }
  setText(colorNormal_, widen(settings_.colorNormal));
  setText(colorWarn_, widen(settings_.colorWarn));
  setText(colorCritical_, widen(settings_.colorCritical));
}

void SettingsDialog::onSave() {
  cpu::Settings next = settings_;
  try {
    next.refreshIntervalSeconds = std::stoi(narrow(getText(interval_)));
    next.warnThreshold = std::stoi(narrow(getText(warn_)));
    next.criticalThreshold = std::stoi(narrow(getText(critical_)));
  } catch (...) {
    MessageBoxW(hwnd_, L"Enter whole numbers for the interval and the thresholds.", L"Cursor Plan Usage",
                MB_OK | MB_ICONINFORMATION);
    return;
  }
  next.startWithWindows = autostart_;
  next.theme = themeIndex_ == 1 ? "light" : themeIndex_ == 2 ? "dark" : "system";
  next.textSize = sizeIndex_ == 0 ? "small" : sizeIndex_ == 2 ? "large" : "medium";
  next.colorNormal = narrow(trimWide(getText(colorNormal_)));
  next.colorWarn = narrow(trimWide(getText(colorWarn_)));
  next.colorCritical = narrow(trimWide(getText(colorCritical_)));
  next.apiBaseUrl = settings_.apiBaseUrl;
  next = cpu::normalizeSettings(next);
  settings_ = next;
  if (saved_) {
    saved_(next);
  }
  ShowWindow(hwnd_, SW_HIDE);
}

SettingsDialog::Layout SettingsDialog::place() {
  Layout hit;
  const int dpi = theme_.dpi;
  const int width = scale(440, dpi);
  const int pad = scale(22, dpi);
  const int labelH = scale(16, dpi);
  const int fieldH = scale(34, dpi);
  const int gap = scale(14, dpi);
  hit.width = width;
  int y = pad;
  y += scale(26, dpi);
  y += scale(36, dpi);
  hit.interval = RECT{pad, y + labelH, width - pad, y + labelH + fieldH};
  y += labelH + fieldH + gap;
  const int colGap = scale(12, dpi);
  const int colW = (width - pad * 2 - colGap) / 2;
  hit.warn = RECT{pad, y + labelH, pad + colW, y + labelH + fieldH};
  hit.critical = RECT{pad + colW + colGap, y + labelH, width - pad, y + labelH + fieldH};
  y += labelH + fieldH + gap;
  hit.autostart = RECT{pad, y, width - pad, y + scale(28, dpi)};
  y += scale(28, dpi) + gap;
  y += labelH;
  const int segGap = scale(8, dpi);
  const int segW = (width - pad * 2 - segGap * 2) / 3;
  const int segH = scale(34, dpi);
  hit.themeSystem = RECT{pad, y, pad + segW, y + segH};
  hit.themeLight = RECT{pad + segW + segGap, y, pad + segW * 2 + segGap, y + segH};
  hit.themeDark = RECT{pad + (segW + segGap) * 2, y, width - pad, y + segH};
  y += segH + gap;
  y += labelH;
  hit.small = RECT{pad, y, pad + segW, y + segH};
  hit.medium = RECT{pad + segW + segGap, y, pad + segW * 2 + segGap, y + segH};
  hit.large = RECT{pad + (segW + segGap) * 2, y, width - pad, y + segH};
  y += segH + gap;
  hit.advanced = RECT{pad, y, width - pad, y + segH};
  y += segH + gap;
  if (advanced_) {
    auto colorRow = [&](RECT& field) {
      field = RECT{pad, y + labelH, width - pad, y + labelH + fieldH};
      y += labelH + fieldH + scale(10, dpi);
    };
    colorRow(hit.colorNormal);
    colorRow(hit.colorWarn);
    colorRow(hit.colorCritical);
  }
  y += scale(8, dpi);
  const int buttonW = scale(110, dpi);
  const int buttonH = scale(34, dpi);
  hit.save = RECT{pad, y, pad + buttonW, y + buttonH};
  hit.cancel = RECT{pad + buttonW + scale(8, dpi), y, pad + buttonW * 2 + scale(8, dpi), y + buttonH};
  y += buttonH + pad;
  hit.height = y;
  return hit;
}

void SettingsDialog::relayout(bool keepOrigin) {
  const char* preference = themeIndex_ == 1 ? "light" : themeIndex_ == 2 ? "dark" : "system";
  theme_.setPreference(preference);
  theme_.update(hwnd_);
  layout_ = place();
  RECT current{};
  GetWindowRect(hwnd_, &current);
  int x = current.left;
  int y = current.top;
  if (!keepOrigin) {
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    x = work.left + (work.right - work.left - layout_.width) / 2;
    y = work.top + (work.bottom - work.top - layout_.height) / 2;
  }
  SetWindowPos(hwnd_, HWND_TOPMOST, x, y, layout_.width, layout_.height, 0);
  roundWindow(hwnd_, scale(14, theme_.dpi));
  moveEdits();
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsDialog::ensureBuffer(int width, int height) {
  if (width < 1 || height < 1) {
    return;
  }
  if (!bufferDc_) {
    bufferDc_ = CreateCompatibleDC(nullptr);
  }
  if (buffer_ && bufferW_ == width && bufferH_ == height) {
    return;
  }
  HDC screen = GetDC(hwnd_);
  HBITMAP next = CreateCompatibleBitmap(screen, width, height);
  ReleaseDC(hwnd_, screen);
  if (!next) {
    return;
  }
  if (buffer_) {
    SelectObject(bufferDc_, bufferStock_);
    DeleteObject(buffer_);
    bufferStock_ = nullptr;
  }
  bufferStock_ = SelectObject(bufferDc_, next);
  buffer_ = next;
  bufferW_ = width;
  bufferH_ = height;
}

int SettingsDialog::hit(POINT pt) const {
  if (PtInRect(&layout_.autostart, pt)) {
    return kAutostart;
  }
  if (PtInRect(&layout_.themeSystem, pt)) {
    return kThemeSystem;
  }
  if (PtInRect(&layout_.themeLight, pt)) {
    return kThemeLight;
  }
  if (PtInRect(&layout_.themeDark, pt)) {
    return kThemeDark;
  }
  if (PtInRect(&layout_.advanced, pt)) {
    return kAdvanced;
  }
  if (PtInRect(&layout_.small, pt)) {
    return kSmall;
  }
  if (PtInRect(&layout_.medium, pt)) {
    return kMedium;
  }
  if (PtInRect(&layout_.large, pt)) {
    return kLarge;
  }
  if (PtInRect(&layout_.save, pt)) {
    return kSave;
  }
  if (PtInRect(&layout_.cancel, pt)) {
    return kCancel;
  }
  return 0;
}

void SettingsDialog::paint(HDC dc) {
  const int dpi = theme_.dpi;
  const int pad = scale(22, dpi);
  RECT all{0, 0, layout_.width, layout_.height};
  FillRect(dc, &all, theme_.windowBrush);
  SetBkMode(dc, TRANSPARENT);
  int y = pad;
  RECT title{pad, y, layout_.width - pad, y + scale(24, dpi)};
  textIn(dc, theme_.title, theme_.text, L"Settings", title, DT_LEFT);
  y += scale(26, dpi);
  RECT note{pad, y, layout_.width - pad, y + scale(34, dpi)};
  HGDIOBJ old = SelectObject(dc, theme_.small);
  SetTextColor(dc, theme_.muted);
  DrawTextW(dc, L"Stored in settings.ini. A token is never written here.", -1, &note,
            DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
  SelectObject(dc, old);

  auto label = [&](const wchar_t* text, RECT field) {
    RECT rc{field.left, field.top - scale(16, dpi), field.right, field.top};
    textIn(dc, theme_.small, theme_.muted, text, rc, DT_LEFT);
  };
  auto field = [&](RECT rc) {
    paintRoundRect(dc, rc, scale(8, dpi), theme_.fieldBrush);
    strokeRoundRect(dc, rc, scale(8, dpi), theme_.linePen);
  };
  label(L"Refresh interval (seconds, minimum 30)", layout_.interval);
  field(layout_.interval);
  label(L"Warn at percent", layout_.warn);
  label(L"Critical at percent", layout_.critical);
  field(layout_.warn);
  field(layout_.critical);

  RECT box{layout_.autostart.left, layout_.autostart.top + scale(4, dpi),
           layout_.autostart.left + scale(18, dpi), layout_.autostart.top + scale(22, dpi)};
  paintRoundRect(dc, box, scale(4, dpi), autostart_ ? theme_.buttonHotBrush : theme_.fieldBrush);
  strokeRoundRect(dc, box, scale(4, dpi), theme_.linePen);
  if (autostart_) {
    textIn(dc, theme_.body, theme_.text, L"\u2713", box, DT_CENTER);
  }
  RECT autoLabel = layout_.autostart;
  autoLabel.left = box.right + scale(8, dpi);
  textIn(dc, theme_.body, theme_.text, L"Start with Windows", autoLabel, DT_LEFT);

  auto segment = [&](RECT rc, const wchar_t* text, bool on, int id) {
    paintRoundRect(dc, rc, scale(8, dpi), on || hot_ == id ? theme_.buttonHotBrush : theme_.buttonBrush);
    if (on) {
      strokeRoundRect(dc, rc, scale(8, dpi), theme_.linePen);
    }
    textIn(dc, theme_.body, theme_.text, text, rc, DT_CENTER);
  };
  RECT themeLabel{pad, layout_.themeSystem.top - scale(16, dpi), layout_.width - pad, layout_.themeSystem.top};
  textIn(dc, theme_.small, theme_.muted, L"Theme", themeLabel, DT_LEFT);
  segment(layout_.themeSystem, L"System", themeIndex_ == 0, kThemeSystem);
  segment(layout_.themeLight, L"Light", themeIndex_ == 1, kThemeLight);
  segment(layout_.themeDark, L"Dark", themeIndex_ == 2, kThemeDark);

  RECT sizeLabel{pad, layout_.small.top - scale(16, dpi), layout_.width - pad, layout_.small.top};
  textIn(dc, theme_.small, theme_.muted, L"Icon size", sizeLabel, DT_LEFT);
  segment(layout_.small, L"Small", sizeIndex_ == 0, kSmall);
  segment(layout_.medium, L"Medium", sizeIndex_ == 1, kMedium);
  segment(layout_.large, L"Large", sizeIndex_ == 2, kLarge);

  segment(layout_.advanced, advanced_ ? L"Hide color overrides" : L"Advanced colors", false, kAdvanced);

  if (advanced_) {
    auto colorField = [&](const wchar_t* caption, RECT rc, HWND edit) {
      label(caption, rc);
      field(rc);
      RECT swatch = rc;
      swatch.left = rc.right - scale(26, dpi);
      swatch.right = rc.right - scale(6, dpi);
      swatch.top += scale(6, dpi);
      swatch.bottom -= scale(6, dpi);
      int r = 128;
      int g = 128;
      int b = 128;
      cpu::parseHexColor(narrow(trimWide(getText(edit))), r, g, b);
      HBRUSH sw = CreateSolidBrush(RGB(r, g, b));
      paintRoundRect(dc, swatch, scale(4, dpi), sw);
      DeleteObject(sw);
      strokeRoundRect(dc, swatch, scale(4, dpi), theme_.linePen);
    };
    colorField(L"Normal color (RRGGBB)", layout_.colorNormal, colorNormal_);
    colorField(L"Warn color (RRGGBB)", layout_.colorWarn, colorWarn_);
    colorField(L"Critical color (RRGGBB)", layout_.colorCritical, colorCritical_);
  }

  auto button = [&](RECT rc, const wchar_t* text, int id) {
    paintRoundRect(dc, rc, scale(8, dpi), hot_ == id ? theme_.buttonHotBrush : theme_.buttonBrush);
    textIn(dc, theme_.body, theme_.text, text, rc, DT_CENTER);
  };
  button(layout_.save, L"Save", kSave);
  button(layout_.cancel, L"Cancel", kCancel);
  RECT frame{0, 0, layout_.width, layout_.height};
  strokeRoundRect(dc, frame, scale(14, dpi), theme_.linePen);
}

LRESULT CALLBACK SettingsDialog::editProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR ref) {
  auto* self = reinterpret_cast<SettingsDialog*>(ref);
  if (msg == WM_KEYDOWN && wparam == VK_RETURN) {
    self->onSave();
    return 0;
  }
  if (msg == WM_KEYDOWN && wparam == VK_ESCAPE) {
    ShowWindow(self->hwnd_, SW_HIDE);
    return 0;
  }
  if (msg == WM_CHAR && (wparam == VK_RETURN || wparam == VK_ESCAPE)) {
    return 0;
  }
  return DefSubclassProc(hwnd, msg, wparam, lparam);
}

LRESULT CALLBACK SettingsDialog::proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  SettingsDialog* self = nullptr;
  if (msg == WM_NCCREATE) {
    auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
    self = static_cast<SettingsDialog*>(create->lpCreateParams);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    self->hwnd_ = hwnd;
  } else {
    self = reinterpret_cast<SettingsDialog*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  }
  if (!self) {
    return DefWindowProcW(hwnd, msg, wparam, lparam);
  }
  return self->handle(hwnd, msg, wparam, lparam);
}

LRESULT SettingsDialog::handle(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  switch (msg) {
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps{};
      HDC dc = BeginPaint(hwnd, &ps);
      RECT client{};
      GetClientRect(hwnd, &client);
      const int width = client.right - client.left;
      const int height = client.bottom - client.top;
      ensureBuffer(width, height);
      if (bufferDc_ && buffer_) {
        paint(bufferDc_);
        BitBlt(dc, 0, 0, width, height, bufferDc_, 0, 0, SRCCOPY);
      }
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_CTLCOLOREDIT: {
      HDC child = reinterpret_cast<HDC>(wparam);
      SetTextColor(child, theme_.text);
      SetBkColor(child, theme_.field);
      return reinterpret_cast<LRESULT>(theme_.fieldBrush);
    }
    case WM_MOUSEMOVE: {
      POINT pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
      const int next = hit(pt);
      if (next != hot_) {
        hot_ = next;
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      if (!tracking_) {
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&track);
        tracking_ = true;
      }
      return 0;
    }
    case WM_MOUSELEAVE:
      tracking_ = false;
      if (hot_ != 0) {
        hot_ = 0;
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    case WM_LBUTTONUP: {
      POINT pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
      switch (hit(pt)) {
        case kAutostart:
          autostart_ = !autostart_;
          InvalidateRect(hwnd, nullptr, FALSE);
          break;
        case kThemeSystem:
          themeIndex_ = 0;
          relayout(true);
          break;
        case kThemeLight:
          themeIndex_ = 1;
          relayout(true);
          break;
        case kThemeDark:
          themeIndex_ = 2;
          relayout(true);
          break;
        case kAdvanced: {
          advanced_ = !advanced_;
          if (!advanced_) {
            const HWND focus = GetFocus();
            if (focus == colorNormal_ || focus == colorWarn_ || focus == colorCritical_) {
              SetFocus(interval_);
            }
          }
          relayout(true);
          break;
        }
        case kSmall:
          sizeIndex_ = 0;
          InvalidateRect(hwnd, nullptr, FALSE);
          break;
        case kMedium:
          sizeIndex_ = 1;
          InvalidateRect(hwnd, nullptr, FALSE);
          break;
        case kLarge:
          sizeIndex_ = 2;
          InvalidateRect(hwnd, nullptr, FALSE);
          break;
        case kSave:
          onSave();
          break;
        case kCancel:
          ShowWindow(hwnd, SW_HIDE);
          break;
        default:
          break;
      }
      return 0;
    }
    case WM_KEYDOWN:
      if (wparam == VK_ESCAPE) {
        ShowWindow(hwnd, SW_HIDE);
        return 0;
      }
      break;
    case WM_CLOSE:
      ShowWindow(hwnd, SW_HIDE);
      return 0;
    case WM_DPICHANGED:
      if (IsWindowVisible(hwnd)) {
        relayout(true);
      }
      return 0;
    case WM_SETTINGCHANGE:
      if (immersiveColorSet(wparam, lparam) && IsWindowVisible(hwnd)) {
        relayout(true);
      }
      return 0;
    default:
      break;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

}  // namespace cpu::win
