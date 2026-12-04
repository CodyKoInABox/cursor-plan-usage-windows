#include "popup_window.hpp"

#include "popup_geom.hpp"
#include "settings.hpp"

#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <string>

namespace cpu::win {
namespace {

constexpr int kRefresh = 1;
constexpr int kSettings = 2;
constexpr int kExit = 3;
constexpr int kLite = 4;

void textLine(HDC dc, HFONT font, COLORREF color, const std::wstring& text, RECT rc, UINT format) {
  HGDIOBJ old = SelectObject(dc, font);
  SetTextColor(dc, color);
  DrawTextW(dc, text.c_str(), -1, &rc, format | DT_NOPREFIX | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
  SelectObject(dc, old);
}

int wrappedHeight(HDC dc, HFONT font, const std::wstring& text, int width) {
  if (text.empty() || width < 1) {
    return 0;
  }
  RECT rc{0, 0, width, 0};
  HGDIOBJ old = SelectObject(dc, font);
  DrawTextW(dc, text.c_str(), -1, &rc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
  SelectObject(dc, old);
  return rc.bottom - rc.top;
}

void wrappedText(HDC dc, HFONT font, COLORREF color, const std::wstring& text, RECT rc) {
  HGDIOBJ old = SelectObject(dc, font);
  SetTextColor(dc, color);
  DrawTextW(dc, text.c_str(), -1, &rc, DT_WORDBREAK | DT_NOPREFIX);
  SelectObject(dc, old);
}

bool intersectsAnyMonitor(int x, int y, int width, int height) {
  struct Search {
    int x;
    int y;
    int width;
    int height;
    bool hit;
  } search{x, y, width, height, false};
  EnumDisplayMonitors(
      nullptr, nullptr,
      [](HMONITOR, HDC, LPRECT rect, LPARAM param) -> BOOL {
        auto* found = reinterpret_cast<Search*>(param);
        const cpu::ScreenRect screen{rect->left, rect->top, rect->right, rect->bottom};
        if (cpu::popupIntersects(found->x, found->y, found->width, found->height, screen)) {
          found->hit = true;
          return FALSE;
        }
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&search));
  return search.hit;
}

void snapToWorkArea(int& x, int& y, int width, int height, int threshold) {
  POINT center{x + width / 2, y + height / 2};
  HMONITOR monitor = MonitorFromPoint(center, MONITOR_DEFAULTTONEAREST);
  MONITORINFO info{};
  info.cbSize = sizeof(info);
  if (!monitor || !GetMonitorInfoW(monitor, &info)) {
    return;
  }
  const cpu::ScreenRect work{info.rcWork.left, info.rcWork.top, info.rcWork.right, info.rcWork.bottom};
  cpu::snapPopup(x, y, width, height, work, threshold);
}

void placeAboveTray(int& x, int& y, int width, int height, int margin) {
  APPBARDATA bar{};
  bar.cbSize = sizeof(bar);
  RECT work{};
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
  x = work.right - width - margin;
  y = work.bottom - height - margin;
  if (!SHAppBarMessage(ABM_GETTASKBARPOS, &bar)) {
    return;
  }
  if (bar.uEdge == ABE_TOP) {
    x = bar.rc.right - width - margin;
    y = bar.rc.bottom + margin;
  } else if (bar.uEdge == ABE_LEFT) {
    x = bar.rc.right + margin;
    y = bar.rc.bottom - height - margin;
  } else if (bar.uEdge == ABE_RIGHT) {
    x = bar.rc.left - width - margin;
    y = bar.rc.bottom - height - margin;
  } else {
    x = bar.rc.right - width - margin;
    y = bar.rc.top - height - margin;
  }
  HMONITOR monitor = MonitorFromRect(&bar.rc, MONITOR_DEFAULTTONEAREST);
  MONITORINFO info{};
  info.cbSize = sizeof(info);
  if (!monitor || !GetMonitorInfoW(monitor, &info)) {
    return;
  }
  const RECT& area = info.rcWork;
  if (x < area.left) {
    x = area.left;
  }
  if (y < area.top) {
    y = area.top;
  }
  if (x + width > area.right) {
    x = area.right - width;
  }
  if (y + height > area.bottom) {
    y = area.bottom - height;
  }
}

}  // namespace

void PopupWindow::create(HINSTANCE instance, HWND owner) {
  instance_ = instance;
  WNDCLASSW wc{};
  wc.lpfnWndProc = proc;
  wc.hInstance = instance;
  wc.lpszClassName = L"CursorPlanUsagePopup";
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  RegisterClassW(&wc);
  hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, wc.lpszClassName, L"Cursor Plan Usage", WS_POPUP,
                          0, 0, 0, 0, owner, nullptr, instance, this);
}

void PopupWindow::destroy() {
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

void PopupWindow::setActions(Action refresh, Action settings, Action exit) {
  onRefresh_ = std::move(refresh);
  onSettings_ = std::move(settings);
  onExit_ = std::move(exit);
}

void PopupWindow::setLiteToggle(Action toggle) { onLite_ = std::move(toggle); }

void PopupWindow::setMoved(std::function<void(int, int)> moved) { onMoved_ = std::move(moved); }

bool PopupWindow::visible() const { return hwnd_ && IsWindowVisible(hwnd_); }

void PopupWindow::hide() {
  if (hwnd_) {
    ShowWindow(hwnd_, SW_HIDE);
  }
}

void PopupWindow::show(const cpu::PopupModel& model, const cpu::Settings& settings) {
  if (!hwnd_) {
    return;
  }
  model_ = model;
  settings_ = settings;
  const bool keep = IsWindowVisible(hwnd_) == TRUE;
  relayout(keep);
  if (!keep) {
    ShowWindow(hwnd_, SW_SHOWNA);
  }
  InvalidateRect(hwnd_, nullptr, FALSE);
}

COLORREF PopupWindow::meterColor(cpu::AlertLevel level) const {
  const cpu::Settings defaults;
  const std::string* hex = &defaults.colorNormal;
  if (level == cpu::AlertLevel::Warn) {
    hex = &defaults.colorWarn;
  } else if (level == cpu::AlertLevel::Critical) {
    hex = &defaults.colorCritical;
  }
  int r = 232;
  int g = 238;
  int b = 247;
  cpu::parseHexColor(*hex, r, g, b);
  return readableOn(RGB(r, g, b), theme_.window);
}

void PopupWindow::ensureBuffer(int width, int height) {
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

void PopupWindow::beginDrag(POINT) {
  POINT cursor{};
  GetCursorPos(&cursor);
  RECT window{};
  GetWindowRect(hwnd_, &window);
  grabX_ = cursor.x - window.left;
  grabY_ = cursor.y - window.top;
  dragging_ = true;
  SetCapture(hwnd_);
}

void PopupWindow::finishDrag() {
  if (!dragging_) {
    return;
  }
  dragging_ = false;
  if (GetCapture() == hwnd_) {
    ReleaseCapture();
  }
  RECT window{};
  GetWindowRect(hwnd_, &window);
  int x = window.left;
  int y = window.top;
  const int width = window.right - window.left;
  const int height = window.bottom - window.top;
  snapToWorkArea(x, y, width, height, scale(16, theme_.dpi));
  if (x != window.left || y != window.top) {
    SetWindowPos(hwnd_, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE);
  }
  settings_.hasPopupPosition = true;
  settings_.popupX = x;
  settings_.popupY = y;
  if (onMoved_) {
    onMoved_(x, y);
  }
}

int PopupWindow::hitButton(POINT pt) const {
  if (PtInRect(&layout_.lite, pt)) {
    return kLite;
  }
  if (PtInRect(&layout_.refresh, pt)) {
    return kRefresh;
  }
  if (PtInRect(&layout_.settings, pt)) {
    return kSettings;
  }
  if (PtInRect(&layout_.exit, pt)) {
    return kExit;
  }
  return 0;
}

void PopupWindow::relayout(bool keepOrigin) {
  theme_.setPreference(settings_.theme);
  theme_.update(hwnd_);
  HDC dc = GetDC(hwnd_);
  layout_ = place(dc, false);
  ReleaseDC(hwnd_, dc);

  RECT current{};
  GetWindowRect(hwnd_, &current);
  int originX = current.left;
  int originY = current.top;
  if (!keepOrigin) {
    const bool savedOnScreen =
        settings_.hasPopupPosition &&
        intersectsAnyMonitor(settings_.popupX, settings_.popupY, layout_.width, layout_.height);
    if (savedOnScreen) {
      originX = settings_.popupX;
      originY = settings_.popupY;
    } else if (settings_.hasPopupPosition) {
      placeAboveTray(originX, originY, layout_.width, layout_.height, scale(8, theme_.dpi));
    } else {
      RECT work{};
      SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
      POINT cursor{};
      GetCursorPos(&cursor);
      originX = cursor.x - layout_.width / 2;
      originY = cursor.y - layout_.height - scale(12, theme_.dpi);
      if (originY < work.top) {
        originY = cursor.y + scale(16, theme_.dpi);
      }
      if (originX < work.left) {
        originX = work.left;
      }
      if (originX + layout_.width > work.right) {
        originX = work.right - layout_.width;
      }
      if (originY + layout_.height > work.bottom) {
        originY = work.bottom - layout_.height;
      }
    }
  }
  SetWindowPos(hwnd_, HWND_TOPMOST, originX, originY, layout_.width, layout_.height, SWP_NOACTIVATE);
  roundWindow(hwnd_, scale(14, theme_.dpi));
}

PopupWindow::Layout PopupWindow::placeLite(HDC dc, bool draw) {
  Layout hit;
  const int dpi = theme_.dpi;
  const int width = scale(400, dpi);
  const int pad = scale(20, dpi);
  hit.width = width;
  if (draw) {
    SetBkMode(dc, TRANSPARENT);
  }

  int y = pad;
  const int toggleH = scale(28, dpi);
  const int toggleW = scale(72, dpi);
  hit.lite = RECT{width - pad - toggleW, y, width - pad, y + toggleH};
  hit.drag = RECT{0, 0, hit.lite.left, y + toggleH};
  if (draw) {
    const bool hot = hot_ == kLite;
    paintRoundRect(dc, hit.lite, scale(8, dpi), hot ? theme_.buttonHotBrush : theme_.buttonBrush);
    textLine(dc, theme_.body, theme_.text, L"Full", hit.lite, DT_CENTER);
  }
  y += toggleH + scale(18, dpi);

  const int colGap = scale(16, dpi);
  const int colW = (width - pad * 2 - colGap) / 2;
  auto meter = [&](int x, const wchar_t* label, const std::wstring& value, double pct, cpu::AlertLevel level) {
    const COLORREF color = meterColor(level);
    if (!draw) {
      return;
    }
    RECT labelRc{x, y, x + colW, y + scale(16, dpi)};
    textLine(dc, theme_.small, theme_.muted, label, labelRc, DT_LEFT);
    RECT valueRc{x, y + scale(16, dpi), x + colW, y + scale(50, dpi)};
    textLine(dc, theme_.hero, color, value, valueRc, DT_LEFT);
    RECT bar{x, y + scale(54, dpi), x + colW, y + scale(60, dpi)};
    const int radius = scale(6, dpi);
    paintRoundRect(dc, bar, radius, theme_.trackBrush);
    const int span = bar.right - bar.left;
    int fillW = static_cast<int>(span * std::clamp(pct, 0.0, 100.0) / 100.0);
    if (pct > 0 && fillW < scale(3, dpi)) {
      fillW = scale(3, dpi);
    }
    if (fillW > 0) {
      RECT done = bar;
      done.right = done.left + fillW;
      HBRUSH fill = CreateSolidBrush(color);
      paintRoundRect(dc, done, radius, fill);
      DeleteObject(fill);
    }
  };
  const auto cmLevel = cpu::levelFor(model_.cmPct, 0, std::nullopt, settings_.warnThreshold, settings_.criticalThreshold);
  const auto omLevel = cpu::levelFor(0, model_.omPct, std::nullopt, settings_.warnThreshold, settings_.criticalThreshold);
  meter(pad, L"Cursor Models", widen(model_.cmText), model_.cmText == "--" ? 0 : model_.cmPct, cmLevel);
  meter(pad + colW + colGap, L"Other Models", widen(model_.omText), model_.omText == "--" ? 0 : model_.omPct, omLevel);
  y += scale(64, dpi);
  if (!model_.cmForecast.empty() || !model_.omForecast.empty()) {
    auto pace = [&](int x, const std::string& text) {
      if (!draw || text.empty()) {
        return;
      }
      RECT rc{x, y, x + colW, y + scale(34, dpi)};
      HGDIOBJ old = SelectObject(dc, theme_.small);
      SetTextColor(dc, theme_.muted);
      DrawTextW(dc, widen(text).c_str(), -1, &rc, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
      SelectObject(dc, old);
    };
    pace(pad, model_.cmForecast);
    pace(pad + colW + colGap, model_.omForecast);
    y += scale(38, dpi);
  } else {
    y += scale(8, dpi);
  }
  y += pad;
  if (draw) {
    RECT frame{0, 0, width, y};
    strokeRoundRect(dc, frame, scale(14, dpi), theme_.linePen);
  }
  hit.height = y;
  return hit;
}

PopupWindow::Layout PopupWindow::place(HDC dc, bool draw) {
  if (settings_.liteMode) {
    return placeLite(dc, draw);
  }
  Layout hit;
  const int dpi = theme_.dpi;
  const int width = scale(400, dpi);
  const int pad = scale(20, dpi);
  hit.width = width;
  if (draw) {
    SetBkMode(dc, TRANSPARENT);
  }

  int y = pad;
  std::wstring headline = widen(model_.title);
  std::wstring eyebrow = L"Cursor Plan Usage";
  const auto dash = headline.find(L" \u2014 ");
  if (dash != std::wstring::npos) {
    eyebrow = headline.substr(0, dash);
    headline = headline.substr(dash + 3);
  }
  const int toggleW = scale(64, dpi);
  const int toggleH = scale(22, dpi);
  hit.lite = RECT{width - pad - toggleW, y, width - pad, y + toggleH};
  if (draw) {
    RECT rc{pad, y, hit.lite.left - scale(8, dpi), y + toggleH};
    textLine(dc, theme_.small, theme_.muted, eyebrow, rc, DT_LEFT);
    const bool hot = hot_ == kLite;
    paintRoundRect(dc, hit.lite, scale(8, dpi), hot ? theme_.buttonHotBrush : theme_.buttonBrush);
    textLine(dc, theme_.small, theme_.text, L"Lite", hit.lite, DT_CENTER);
  }
  y += scale(26, dpi);
  if (draw) {
    RECT rc{pad, y, width - pad, y + scale(22, dpi)};
    textLine(dc, theme_.title, theme_.text, headline, rc, DT_LEFT);
  }
  y += scale(28, dpi);
  hit.drag = RECT{0, 0, width, y};

  const int colGap = scale(16, dpi);
  const int colW = (width - pad * 2 - colGap) / 2;
  auto meter = [&](int x, const wchar_t* label, const std::wstring& value, double pct, cpu::AlertLevel level) {
    const COLORREF color = meterColor(level);
    if (draw) {
      RECT labelRc{x, y, x + colW, y + scale(16, dpi)};
      textLine(dc, theme_.small, theme_.muted, label, labelRc, DT_LEFT);
      RECT valueRc{x, y + scale(16, dpi), x + colW, y + scale(50, dpi)};
      textLine(dc, theme_.hero, color, value, valueRc, DT_LEFT);
      RECT bar{x, y + scale(54, dpi), x + colW, y + scale(60, dpi)};
      const int radius = scale(6, dpi);
      paintRoundRect(dc, bar, radius, theme_.trackBrush);
      const int span = bar.right - bar.left;
      int fillW = static_cast<int>(span * std::clamp(pct, 0.0, 100.0) / 100.0);
      if (pct > 0 && fillW < scale(3, dpi)) {
        fillW = scale(3, dpi);
      }
      if (fillW > 0) {
        RECT done = bar;
        done.right = done.left + fillW;
        HBRUSH fill = CreateSolidBrush(color);
        paintRoundRect(dc, done, radius, fill);
        DeleteObject(fill);
      }
    }
  };
  const auto cmLevel = cpu::levelFor(model_.cmPct, 0, std::nullopt, settings_.warnThreshold, settings_.criticalThreshold);
  const auto omLevel = cpu::levelFor(0, model_.omPct, std::nullopt, settings_.warnThreshold, settings_.criticalThreshold);
  meter(pad, L"Cursor Models", widen(model_.cmText), model_.cmText == "--" ? 0 : model_.cmPct, cmLevel);
  meter(pad + colW + colGap, L"Other Models", widen(model_.omText), model_.omText == "--" ? 0 : model_.omPct, omLevel);
  y += scale(64, dpi);
  if (!model_.cmForecast.empty() || !model_.omForecast.empty()) {
    auto pace = [&](int x, const std::string& text) {
      if (!draw || text.empty()) {
        return;
      }
      RECT rc{x, y, x + colW, y + scale(34, dpi)};
      HGDIOBJ old = SelectObject(dc, theme_.small);
      SetTextColor(dc, theme_.muted);
      DrawTextW(dc, widen(text).c_str(), -1, &rc, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
      SelectObject(dc, old);
    };
    pace(pad, model_.cmForecast);
    pace(pad + colW + colGap, model_.omForecast);
    y += scale(38, dpi);
  } else {
    y += scale(8, dpi);
  }

  auto sectionLabel = [&](const wchar_t* label, const std::wstring& value) {
    if (!draw) {
      return;
    }
    RECT rc{pad, y, width - pad, y + scale(18, dpi)};
    textLine(dc, theme_.small, theme_.muted, label, rc, DT_LEFT);
    if (!value.empty()) {
      textLine(dc, theme_.body, theme_.text, value, rc, DT_RIGHT);
    }
  };

  std::wstring cycleValue;
  if (model_.hasCycle) {
    cycleValue = std::to_wstring(cpu::jsRound(model_.cyclePct)) + L"%";
  }
  sectionLabel(L"Billing cycle", cycleValue);
  y += scale(20, dpi);
  if (model_.hasCycle) {
    if (draw) {
      RECT bar{pad, y, width - pad, y + scale(6, dpi)};
      const int radius = scale(6, dpi);
      paintRoundRect(dc, bar, radius, theme_.trackBrush);
      const int span = bar.right - bar.left;
      int fillW = static_cast<int>(span * std::clamp(model_.cyclePct, 0.0, 100.0) / 100.0);
      if (model_.cyclePct > 0 && fillW < 2) {
        fillW = 2;
      }
      if (fillW > 0) {
        RECT done = bar;
        done.right = done.left + fillW;
        HBRUSH fill = CreateSolidBrush(readableOn(RGB(90, 132, 214), theme_.window));
        paintRoundRect(dc, done, radius, fill);
        DeleteObject(fill);
      }
    }
    y += scale(12, dpi);
  }
  std::wstring cycle = widen(model_.cycleEnd);
  if (!model_.countdown.empty()) {
    if (!cycle.empty()) {
      cycle += L"  ·  ";
    }
    cycle += widen(model_.countdown);
  }
  if (draw) {
    RECT rc{pad, y, width - pad, y + scale(20, dpi)};
    textLine(dc, theme_.body, theme_.text, cycle, rc, DT_LEFT);
  }
  y += scale(28, dpi);

  sectionLabel(L"On-demand", L"");
  y += scale(18, dpi);
  if (draw) {
    RECT rc{pad, y, width - pad, y + scale(22, dpi)};
    textLine(dc, theme_.title, theme_.text, widen(model_.onDemandHeadline), rc, DT_LEFT);
  }
  y += scale(24, dpi);
  if (!model_.onDemandDetail.empty()) {
    if (draw) {
      RECT rc{pad, y, width - pad, y + scale(18, dpi)};
      textLine(dc, theme_.small, theme_.muted, widen(model_.onDemandDetail), rc, DT_LEFT);
    }
    y += scale(20, dpi);
  }
  if (model_.onDemandBar) {
    const auto odLevel = cpu::levelFor(0, 0, model_.onDemandPct, settings_.warnThreshold, settings_.criticalThreshold);
    if (draw) {
      RECT bar{pad, y, width - pad, y + scale(6, dpi)};
      const int radius = scale(6, dpi);
      paintRoundRect(dc, bar, radius, theme_.trackBrush);
      const COLORREF color = meterColor(odLevel);
      const int span = bar.right - bar.left;
      int fillW = static_cast<int>(span * std::clamp(model_.onDemandPct, 0.0, 100.0) / 100.0);
      if (model_.onDemandPct > 0 && fillW < 2) {
        fillW = 2;
      }
      if (fillW > 0) {
        RECT done = bar;
        done.right = done.left + fillW;
        HBRUSH fill = CreateSolidBrush(color);
        paintRoundRect(dc, done, radius, fill);
        DeleteObject(fill);
      }
    }
    y += scale(14, dpi);
  }
  if (!model_.onDemandForecast.empty()) {
    if (draw) {
      RECT rc{pad, y, width - pad, y + scale(18, dpi)};
      textLine(dc, theme_.small, theme_.muted, widen(model_.onDemandForecast), rc, DT_LEFT);
    }
    y += scale(20, dpi);
  }
  y += scale(6, dpi);

  std::wstring updated = L"Updated  ";
  updated += model_.updated.empty() ? L"never" : widen(model_.updated);
  if (draw) {
    RECT rc{pad, y, width - pad, y + scale(18, dpi)};
    textLine(dc, theme_.small, theme_.muted, updated, rc, DT_LEFT);
  }
  y += scale(22, dpi);

  const int textW = width - pad * 2;
  if (!model_.tokenWarning.empty()) {
    const int h = std::max(scale(18, dpi), wrappedHeight(dc, theme_.body, widen(model_.tokenWarning), textW));
    if (draw) {
      RECT rc{pad, y, width - pad, y + h};
      wrappedText(dc, theme_.body, readableOn(RGB(176, 122, 16), theme_.window), widen(model_.tokenWarning), rc);
    }
    y += h + scale(8, dpi);
  }
  if (!model_.error.empty()) {
    const int h = std::max(scale(18, dpi), wrappedHeight(dc, theme_.body, widen(model_.error), textW));
    if (draw) {
      RECT rc{pad, y, width - pad, y + h};
      wrappedText(dc, theme_.body, readableOn(RGB(196, 62, 48), theme_.window), widen(model_.error), rc);
    }
    y += h + scale(8, dpi);
  }

  y += scale(8, dpi);
  const int buttonH = scale(34, dpi);
  const int buttonGap = scale(8, dpi);
  const int buttonW = (width - pad * 2 - buttonGap * 2) / 3;
  hit.refresh = RECT{pad, y, pad + buttonW, y + buttonH};
  hit.settings = RECT{pad + buttonW + buttonGap, y, pad + buttonW * 2 + buttonGap, y + buttonH};
  hit.exit = RECT{pad + (buttonW + buttonGap) * 2, y, pad + buttonW * 3 + buttonGap * 2, y + buttonH};
  if (draw) {
    auto button = [&](const RECT& rc, const wchar_t* label, int id) {
      const bool hot = hot_ == id;
      paintRoundRect(dc, rc, scale(8, dpi), hot ? theme_.buttonHotBrush : theme_.buttonBrush);
      textLine(dc, theme_.body, theme_.text, label, rc, DT_CENTER);
    };
    button(hit.refresh, L"Refresh", kRefresh);
    button(hit.settings, L"Settings", kSettings);
    button(hit.exit, L"Exit", kExit);
    RECT frame{0, 0, width, y + buttonH + pad};
    strokeRoundRect(dc, frame, scale(14, dpi), theme_.linePen);
  }
  y += buttonH + pad;
  hit.height = y;
  return hit;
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
      RECT client{};
      GetClientRect(hwnd, &client);
      const int width = client.right - client.left;
      const int height = client.bottom - client.top;
      ensureBuffer(width, height);
      if (bufferDc_ && buffer_) {
        RECT all{0, 0, width, height};
        FillRect(bufferDc_, &all, theme_.windowBrush);
        layout_ = place(bufferDc_, true);
        BitBlt(dc, 0, 0, width, height, bufferDc_, 0, 0, SRCCOPY);
      }
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_SETCURSOR:
      if (LOWORD(lparam) == HTCLIENT && !dragging_) {
        POINT cursor{};
        GetCursorPos(&cursor);
        ScreenToClient(hwnd, &cursor);
        if (hitButton(cursor) == 0 && PtInRect(&layout_.drag, cursor)) {
          SetCursor(LoadCursor(nullptr, IDC_SIZEALL));
          return TRUE;
        }
      }
      break;
    case WM_MOUSEMOVE: {
      if (dragging_) {
        POINT cursor{};
        GetCursorPos(&cursor);
        SetWindowPos(hwnd, HWND_TOPMOST, cursor.x - grabX_, cursor.y - grabY_, 0, 0,
                     SWP_NOSIZE | SWP_NOACTIVATE);
        return 0;
      }
      POINT pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
      const int hot = hitButton(pt);
      if (hot != hot_) {
        hot_ = hot;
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
    case WM_LBUTTONDOWN: {
      POINT pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
      if (hitButton(pt) == 0 && PtInRect(&layout_.drag, pt)) {
        beginDrag(pt);
      }
      return 0;
    }
    case WM_LBUTTONUP: {
      if (dragging_) {
        finishDrag();
        return 0;
      }
      POINT pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
      switch (hitButton(pt)) {
        case kRefresh:
          if (onRefresh_) {
            onRefresh_();
          }
          break;
        case kSettings:
          if (onSettings_) {
            onSettings_();
          }
          break;
        case kExit:
          if (onExit_) {
            onExit_();
          }
          break;
        case kLite:
          if (onLite_) {
            onLite_();
          }
          break;
        default:
          break;
      }
      return 0;
    }
    case WM_KEYDOWN:
      if (wparam == VK_ESCAPE) {
        hide();
        return 0;
      }
      break;
    case WM_CAPTURECHANGED:
      if (dragging_) {
        finishDrag();
      }
      return 0;
    case WM_CLOSE:
      hide();
      return 0;
    case WM_DPICHANGED:
      if (IsWindowVisible(hwnd)) {
        relayout(true);
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    case WM_SETTINGCHANGE:
      if (immersiveColorSet(wparam, lparam) && IsWindowVisible(hwnd)) {
        relayout(true);
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    default:
      break;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

}  // namespace cpu::win
