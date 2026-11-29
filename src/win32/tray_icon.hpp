#pragma once

#include "present.hpp"
#include "types.hpp"
#include "win_text.hpp"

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
  // Rebuilds the icon only when the rendered text, level, colors, or size change.
  void update(const std::string& iconText, cpu::AlertLevel level, const std::string& tooltip,
              const cpu::Settings& settings);
  void showBalloon(const std::wstring& message);

 private:
  static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  static LRESULT CALLBACK labelProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  LRESULT handle(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  LRESULT handleLabel(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  void addIcon();
  void showMenu();
  void onLeftClick();
  void paintLabel();
  void positionLabel();
  COLORREF currentColor() const;

  HINSTANCE instance_ = nullptr;
  HWND hwnd_ = nullptr;
  HWND label_ = nullptr;
  HICON icon_ = nullptr;
  bool added_ = false;
  std::wstring iconText_;
  std::wstring tooltip_;
  cpu::AlertLevel level_ = cpu::AlertLevel::Normal;
  cpu::Settings settings_;
  std::wstring renderKey_;
  Action togglePopup_;
  Action refresh_;
  Action settingsAction_;
  Action exit_;
  std::function<bool(UINT, WPARAM, LPARAM)> hook_;
  HDC labelDc_ = nullptr;
  HBITMAP labelBmp_ = nullptr;
  HGDIOBJ labelStock_ = nullptr;
  void* labelBits_ = nullptr;
  int labelW_ = 0;
  int labelH_ = 0;
  int labelX_ = 0;
  int labelY_ = 0;
  bool labelPlaced_ = false;
  bool labelPixelsDirty_ = false;
  DWORD lastClick_ = 0;
};

}  // namespace cpu::win
