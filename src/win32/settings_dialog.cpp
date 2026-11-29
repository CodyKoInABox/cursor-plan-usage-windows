#include "settings_dialog.hpp"

#include "settings.hpp"

#include <string>

namespace cpu::win {
namespace {

constexpr int kInterval = 5101;
constexpr int kWarn = 5102;
constexpr int kCritical = 5103;
constexpr int kAutostart = 5104;
constexpr int kTextSize = 5105;
constexpr int kColorNormal = 5106;
constexpr int kColorWarn = 5107;
constexpr int kColorCritical = 5108;

HWND labeledEdit(HWND parent, HINSTANCE instance, const wchar_t* label, int id, int x, int y, int w,
                 int h, DWORD extra = 0) {
  CreateWindowExW(0, L"STATIC", label, WS_CHILD | WS_VISIBLE, x, y, w, h, parent, nullptr, instance,
                  nullptr);
  return CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | extra, x,
                         y + h, w, h + 4, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                         instance, nullptr);
}

void setText(HWND hwnd, const std::wstring& text) { SetWindowTextW(hwnd, text.c_str()); }

std::wstring getText(HWND hwnd) {
  const int n = GetWindowTextLengthW(hwnd);
  std::wstring text(static_cast<size_t>(n), L'\0');
  if (n > 0) {
    GetWindowTextW(hwnd, text.data(), n + 1);
  }
  return text;
}

}  // namespace

void SettingsDialog::create(HINSTANCE instance, HWND owner) {
  instance_ = instance;
  WNDCLASSW wc{};
  wc.lpfnWndProc = proc;
  wc.hInstance = instance;
  wc.lpszClassName = L"CursorPlanUsageSettings";
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
  RegisterClassW(&wc);
  hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"Cursor Plan Usage Settings",
                          WS_POPUP | WS_CAPTION | WS_SYSMENU, CW_USEDEFAULT, CW_USEDEFAULT, 440, 520,
                          owner, nullptr, instance, this);
}

void SettingsDialog::destroy() {
  if (hwnd_) {
    DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
  if (font_) {
    DeleteObject(font_);
    font_ = nullptr;
  }
}

void SettingsDialog::setSaved(Saved saved) { saved_ = std::move(saved); }

void SettingsDialog::show(const cpu::Settings& settings) {
  settings_ = settings;
  if (!hwnd_) {
    return;
  }
  if (!font_) {
    font_ = CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                        CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
  }
  if (!interval_) {
    const int x = 20;
    const int w = 380;
    int y = 16;
    interval_ = labeledEdit(hwnd_, instance_, L"Refresh interval (seconds, minimum 30)", kInterval, x, y, w,
                            18, ES_NUMBER);
    y += 52;
    warn_ = labeledEdit(hwnd_, instance_, L"Warn at percent", kWarn, x, y, 180, 18, ES_NUMBER);
    critical_ = labeledEdit(hwnd_, instance_, L"Critical at percent", kCritical, x + 200, y, 180, 18, ES_NUMBER);
    y += 52;
    autostart_ = CreateWindowExW(0, L"BUTTON", L"Start with Windows",
                                 WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, x, y, w, 24, hwnd_,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAutostart)), instance_,
                                 nullptr);
    y += 36;
    CreateWindowExW(0, L"STATIC", L"Icon text size", WS_CHILD | WS_VISIBLE, x, y, w, 18, hwnd_, nullptr,
                    instance_, nullptr);
    textSize_ = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, x, y + 18, 180,
                                200, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kTextSize)),
                                instance_, nullptr);
    SendMessageW(textSize_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Small"));
    SendMessageW(textSize_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Medium"));
    SendMessageW(textSize_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Large"));
    y += 56;
    colorNormal_ = labeledEdit(hwnd_, instance_, L"Normal color (RRGGBB)", kColorNormal, x, y, w, 18);
    y += 52;
    colorWarn_ = labeledEdit(hwnd_, instance_, L"Warn color (RRGGBB)", kColorWarn, x, y, w, 18);
    y += 52;
    colorCritical_ =
        labeledEdit(hwnd_, instance_, L"Critical color (RRGGBB)", kColorCritical, x, y, w, 18);
    y += 56;
    HWND save = CreateWindowExW(0, L"BUTTON", L"Save", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, x, y, 90,
                                28, hwnd_, reinterpret_cast<HMENU>(IDOK), instance_, nullptr);
    HWND cancel = CreateWindowExW(0, L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE, x + 100, y, 90, 28, hwnd_,
                                  reinterpret_cast<HMENU>(IDCANCEL), instance_, nullptr);
    for (HWND child = GetWindow(hwnd_, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
      SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    }
    (void)save;
    (void)cancel;
  }
  populate();
  RECT work{};
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
  RECT rc{};
  GetWindowRect(hwnd_, &rc);
  const int width = rc.right - rc.left;
  const int height = rc.bottom - rc.top;
  SetWindowPos(hwnd_, HWND_TOPMOST, work.left + (work.right - work.left - width) / 2,
               work.top + (work.bottom - work.top - height) / 2, 0, 0, SWP_NOSIZE | SWP_SHOWWINDOW);
  SetForegroundWindow(hwnd_);
}

void SettingsDialog::populate() {
  setText(interval_, std::to_wstring(settings_.refreshIntervalSeconds));
  setText(warn_, std::to_wstring(settings_.warnThreshold));
  setText(critical_, std::to_wstring(settings_.criticalThreshold));
  SendMessageW(autostart_, BM_SETCHECK, settings_.startWithWindows ? BST_CHECKED : BST_UNCHECKED, 0);
  int index = 1;
  if (settings_.textSize == "small") {
    index = 0;
  } else if (settings_.textSize == "large") {
    index = 2;
  }
  SendMessageW(textSize_, CB_SETCURSEL, index, 0);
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
  next.startWithWindows = SendMessageW(autostart_, BM_GETCHECK, 0, 0) == BST_CHECKED;
  const int size = static_cast<int>(SendMessageW(textSize_, CB_GETCURSEL, 0, 0));
  next.textSize = size == 0 ? "small" : size == 2 ? "large" : "medium";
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
    case WM_COMMAND:
      switch (LOWORD(wparam)) {
        case IDOK:
          onSave();
          return 0;
        case IDCANCEL:
          ShowWindow(hwnd, SW_HIDE);
          return 0;
        default:
          break;
      }
      break;
    case WM_CLOSE:
      ShowWindow(hwnd, SW_HIDE);
      return 0;
    default:
      break;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

}  // namespace cpu::win
