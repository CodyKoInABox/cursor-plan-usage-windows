#include "popup_window.hpp"

#include "settings.hpp"

#include <algorithm>

namespace cpu::win {
namespace {

constexpr int kRefresh = 4101;
constexpr int kSettings = 4102;
constexpr int kExit = 4103;
constexpr UINT_PTR kTick = 1;

COLORREF colorFor(cpu::AlertLevel level, const cpu::Settings& settings) {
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

void drawBar(HDC dc, RECT bar, double pct, COLORREF fill) {
  HBRUSH track = CreateSolidBrush(RGB(55, 58, 64));
  FillRect(dc, &bar, track);
  DeleteObject(track);
  const int width = bar.right - bar.left;
  int fillW = static_cast<int>(width * std::clamp(pct, 0.0, 100.0) / 100.0);
  if (pct > 0 && fillW < 2) {
    fillW = 2;
  }
  RECT done = bar;
  done.right = done.left + fillW;
  HBRUSH brush = CreateSolidBrush(fill);
  FillRect(dc, &done, brush);
  DeleteObject(brush);
}

}  // namespace

void PopupWindow::create(HINSTANCE instance, HWND owner) {
  instance_ = instance;
  owner_ = owner;
  WNDCLASSW wc{};
  wc.lpfnWndProc = proc;
  wc.hInstance = instance;
  wc.lpszClassName = L"CursorPlanUsagePopup";
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  wc.hbrBackground = CreateSolidBrush(RGB(32, 33, 36));
  RegisterClassW(&wc);
  hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, wc.lpszClassName, L"Cursor Plan Usage",
                          WS_POPUP | WS_CAPTION | WS_SYSMENU, CW_USEDEFAULT, CW_USEDEFAULT, 420, 520,
                          owner, nullptr, instance, this);
}

void PopupWindow::destroy() {
  if (hwnd_) {
    DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
  if (font_) {
    DeleteObject(font_);
    font_ = nullptr;
  }
  if (titleFont_) {
    DeleteObject(titleFont_);
    titleFont_ = nullptr;
  }
}

void PopupWindow::setActions(Action refresh, Action settings, Action exit) {
  onRefresh_ = std::move(refresh);
  onSettings_ = std::move(settings);
  onExit_ = std::move(exit);
}

void PopupWindow::setPull(PullModel pull) { pull_ = std::move(pull); }

bool PopupWindow::visible() const { return hwnd_ && IsWindowVisible(hwnd_); }

void PopupWindow::hide() {
  if (!hwnd_) {
    return;
  }
  KillTimer(hwnd_, kTick);
  ShowWindow(hwnd_, SW_HIDE);
}

void PopupWindow::show(const cpu::PopupModel& model, const cpu::Settings& settings) {
  if (!hwnd_) {
    return;
  }
  model_ = model;
  settings_ = settings;
  if (!IsWindowVisible(hwnd_)) {
    layout();
    ShowWindow(hwnd_, SW_SHOWNA);
    SetTimer(hwnd_, kTick, 30000, nullptr);
  }
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void PopupWindow::layout() {
  dpi_ = dpiFor(hwnd_);
  const int width = scale(400, dpi_);
  const int height = scale(560, dpi_);
  RECT work{};
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
  POINT cursor{};
  GetCursorPos(&cursor);
  int originX = cursor.x - width / 2;
  int originY = cursor.y - height - scale(12, dpi_);
  if (originY < work.top) {
    originY = cursor.y + scale(16, dpi_);
  }
  if (originX < work.left) {
    originX = work.left;
  }
  if (originX + width > work.right) {
    originX = work.right - width;
  }
  SetWindowPos(hwnd_, HWND_TOPMOST, originX, originY, width, height, SWP_NOACTIVATE);

  if (font_) {
    DeleteObject(font_);
  }
  if (titleFont_) {
    DeleteObject(titleFont_);
  }
  font_ = CreateFontW(-scale(15, dpi_), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                      OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                      DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
  titleFont_ = CreateFontW(-scale(18, dpi_), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");

  RECT client{};
  GetClientRect(hwnd_, &client);
  const int buttonW = scale(96, dpi_);
  const int buttonH = scale(28, dpi_);
  const int gap = scale(8, dpi_);
  const int yb = client.bottom - buttonH - scale(14, dpi_);
  int x = scale(16, dpi_);
  auto place = [&](HWND& button, const wchar_t* label, int id) {
    if (!button) {
      button = CreateWindowExW(0, L"BUTTON", label, WS_CHILD | WS_VISIBLE | WS_TABSTOP, x, yb, buttonW,
                               buttonH, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                               instance_, nullptr);
    } else {
      SetWindowPos(button, nullptr, x, yb, buttonW, buttonH, SWP_NOZORDER);
    }
    SendMessageW(button, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    x += buttonW + gap;
  };
  place(refresh_, L"Refresh", kRefresh);
  place(settingsButton_, L"Settings", kSettings);
  place(exit_, L"Exit", kExit);
}

void PopupWindow::paint(HDC dc) {
  RECT client{};
  GetClientRect(hwnd_, &client);
  HBRUSH bg = CreateSolidBrush(RGB(32, 33, 36));
  FillRect(dc, &client, bg);
  DeleteObject(bg);
  SetBkMode(dc, TRANSPARENT);

  const int pad = scale(16, dpi_);
  int y = pad;
  auto textOut = [&](HFONT font, COLORREF color, const std::wstring& text, int height) {
    HGDIOBJ old = SelectObject(dc, font);
    SetTextColor(dc, color);
    RECT rc{pad, y, client.right - pad, y + height};
    DrawTextW(dc, text.c_str(), -1, &rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(dc, old);
    y += height;
  };

  textOut(titleFont_, RGB(232, 234, 237), widen(model_.title), scale(28, dpi_));
  y += scale(6, dpi_);

  auto meter = [&](const wchar_t* label, const std::string& value, double pct, cpu::AlertLevel level) {
    HGDIOBJ old = SelectObject(dc, font_);
    SetTextColor(dc, RGB(232, 234, 237));
    RECT row{pad, y, client.right - pad, y + scale(22, dpi_)};
    DrawTextW(dc, label, -1, &row, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    const std::wstring valueW = widen(value);
    DrawTextW(dc, valueW.c_str(), -1, &row, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, old);
    y += scale(22, dpi_);
    RECT bar{pad, y, client.right - pad, y + scale(8, dpi_)};
    drawBar(dc, bar, pct, colorFor(level, settings_));
    y += scale(16, dpi_);
  };

  const auto cmLevel = cpu::levelFor(model_.cmPct, 0, std::nullopt, settings_.warnThreshold,
                                     settings_.criticalThreshold);
  const auto omLevel = cpu::levelFor(0, model_.omPct, std::nullopt, settings_.warnThreshold,
                                     settings_.criticalThreshold);
  meter(L"Cursor Models", model_.cmText, model_.cmPct, cmLevel);
  meter(L"Other Models", model_.omText, model_.omPct, omLevel);

  textOut(font_, RGB(154, 160, 166), L"Billing cycle", scale(20, dpi_));
  if (model_.hasCycle) {
    RECT bar{pad, y, client.right - pad, y + scale(8, dpi_)};
    drawBar(dc, bar, model_.cyclePct, RGB(122, 162, 247));
    y += scale(14, dpi_);
  }
  std::wstring cycle = widen(model_.cycleEnd);
  if (!model_.countdown.empty()) {
    cycle += L"  ·  ";
    cycle += widen(model_.countdown);
  }
  if (model_.hasCycle) {
    cycle = std::to_wstring(cpu::jsRound(model_.cyclePct)) + L"%   " + cycle;
  }
  textOut(font_, RGB(232, 234, 237), cycle, scale(22, dpi_));
  y += scale(8, dpi_);

  textOut(font_, RGB(154, 160, 166), L"On-demand", scale(20, dpi_));
  textOut(font_, RGB(232, 234, 237), widen(model_.onDemandHeadline), scale(22, dpi_));
  if (model_.onDemandBar) {
    RECT bar{pad, y, client.right - pad, y + scale(8, dpi_)};
    drawBar(dc, bar, model_.onDemandPct,
            colorFor(cpu::levelFor(0, 0, model_.onDemandPct, settings_.warnThreshold,
                                   settings_.criticalThreshold),
                     settings_));
    y += scale(14, dpi_);
  }
  if (!model_.onDemandDetail.empty()) {
    textOut(font_, RGB(154, 160, 166), widen(model_.onDemandDetail), scale(20, dpi_));
  }
  y += scale(8, dpi_);

  std::wstring updated = L"Last updated  ";
  updated += model_.updated.empty() ? L"never" : widen(model_.updated);
  textOut(font_, RGB(154, 160, 166), updated, scale(20, dpi_));
  if (!model_.tokenWarning.empty()) {
    textOut(font_, RGB(230, 180, 34), widen(model_.tokenWarning), scale(36, dpi_));
  }
  if (!model_.error.empty()) {
    HGDIOBJ old = SelectObject(dc, font_);
    SetTextColor(dc, RGB(232, 93, 76));
    RECT rc{pad, y, client.right - pad, client.bottom - scale(52, dpi_)};
    DrawTextW(dc, widen(model_.error).c_str(), -1, &rc,
              DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, old);
  }
}

LRESULT CALLBACK PopupWindow::proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  PopupWindow* self = nullptr;
  if (msg == WM_NCCREATE) {
    auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
    self = static_cast<PopupWindow*>(create->lpCreateParams);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    self->hwnd_ = hwnd;
  } else {
    self = reinterpret_cast<PopupWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  }
  if (!self) {
    return DefWindowProcW(hwnd, msg, wparam, lparam);
  }
  return self->handle(hwnd, msg, wparam, lparam);
}

LRESULT PopupWindow::handle(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  switch (msg) {
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps{};
      HDC dc = BeginPaint(hwnd, &ps);
      paint(dc);
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_TIMER:
      if (wparam == kTick && pull_ && IsWindowVisible(hwnd)) {
        model_ = pull_();
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    case WM_COMMAND:
      switch (LOWORD(wparam)) {
        case kRefresh:
          if (onRefresh_) {
            onRefresh_();
          }
          return 0;
        case kSettings:
          if (onSettings_) {
            onSettings_();
          }
          return 0;
        case kExit:
          if (onExit_) {
            onExit_();
          }
          return 0;
        default:
          break;
      }
      break;
    case WM_KEYDOWN:
      if (wparam == VK_ESCAPE) {
        hide();
        return 0;
      }
      break;
    case WM_CLOSE:
      hide();
      return 0;
    case WM_DPICHANGED:
      layout();
      InvalidateRect(hwnd, nullptr, TRUE);
      return 0;
    default:
      break;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

}  // namespace cpu::win
