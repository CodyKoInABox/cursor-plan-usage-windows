#pragma once

#include "present.hpp"
#include "types.hpp"
#include "win_text.hpp"

#include <shellapi.h>

#include <functional>
#include <string>

namespace cpu::win {

class TrayIcon {
 public:
  using Action = std::function<void()>;

  void create(HINSTANCE instance);
  void destroy();
  HWND hwnd() const { return hwnd_; }

  void setActions(Action togglePopup, Action refresh, Action settings, Action exit);
  // Return true when the hook handled the message. Used for the refresh timer and fetch completion.
  void setMessageHook(std::function<bool(UINT, WPARAM, LPARAM)> hook);
  // Two notification icons, CM then OM. Each one is registered with a fixed GUID so Windows
  // can remember it when the user drags it out of the overflow. The tooltip is the full
  // "CM x% · OM y%" line. Icons are rebuilt only when the digits, colors, or size change.
  void update(const cpu::PopupModel& model, const std::string& tooltip, const cpu::Settings& settings);
  void showBalloon(const std::wstring& message);

 private:
  struct Slot {
    GUID guid{};
    UINT id = 0;
    const wchar_t* label = L"";
    HICON icon = nullptr;
    bool added = false;
    std::wstring renderKey;
  };

  static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  LRESULT handle(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  void fill(NOTIFYICONDATAW& data, const Slot& slot) const;
  void publish(Slot& slot, bool iconChanged, const std::wstring& tip);
  void showMenu();
  void onLeftClick();
  int iconEdge() const;
  COLORREF colorFor(cpu::AlertLevel level) const;

  HINSTANCE instance_ = nullptr;
  HWND hwnd_ = nullptr;
  Slot slots_[2]{};
  std::wstring tooltip_;
  std::string tooltipSource_;
  cpu::Settings settings_;
  cpu::PopupModel model_;
  bool hasModel_ = false;
  bool posting_ = false;
  int lastEdge_ = 0;
  Action togglePopup_;
  Action refresh_;
  Action settingsAction_;
  Action exit_;
  std::function<bool(UINT, WPARAM, LPARAM)> hook_;
  DWORD lastClick_ = 0;
  DWORD lastMenu_ = 0;
};

}  // namespace cpu::win
