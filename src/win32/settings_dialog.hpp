#pragma once

#include "types.hpp"
#include "win_text.hpp"

#include <functional>

namespace cpu::win {

class SettingsDialog {
 public:
  using Saved = std::function<void(const cpu::Settings&)>;

  void create(HINSTANCE instance, HWND owner);
  void destroy();
  void show(const cpu::Settings& settings);
  void setSaved(Saved saved);

 private:
  static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  LRESULT handle(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  void populate();
  void onSave();

  HINSTANCE instance_ = nullptr;
  HWND hwnd_ = nullptr;
  HWND interval_ = nullptr;
  HWND warn_ = nullptr;
  HWND critical_ = nullptr;
  HWND autostart_ = nullptr;
  HWND textSize_ = nullptr;
  HWND colorNormal_ = nullptr;
  HWND colorWarn_ = nullptr;
  HWND colorCritical_ = nullptr;
  HFONT font_ = nullptr;
  cpu::Settings settings_;
  Saved saved_;
};

}  // namespace cpu::win
