#pragma once

#include "present.hpp"
#include "types.hpp"
#include "win_text.hpp"

#include <functional>

namespace cpu::win {

class PopupWindow {
 public:
  using PullModel = std::function<cpu::PopupModel()>;
  using Action = std::function<void()>;

  void create(HINSTANCE instance, HWND owner);
  void destroy();
  void show(const cpu::PopupModel& model, const cpu::Settings& settings);
  void hide();
  bool visible() const;
  void setActions(Action refresh, Action settings, Action exit);
  void setPull(PullModel pull);

 private:
  static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  LRESULT handle(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  void layout();
  void paint(HDC dc);

  HINSTANCE instance_ = nullptr;
  HWND hwnd_ = nullptr;
  HWND owner_ = nullptr;
  HWND refresh_ = nullptr;
  HWND settingsButton_ = nullptr;
  HWND exit_ = nullptr;
  HFONT font_ = nullptr;
  HFONT titleFont_ = nullptr;
  cpu::PopupModel model_;
  cpu::Settings settings_;
  Action onRefresh_;
  Action onSettings_;
  Action onExit_;
  PullModel pull_;
  int dpi_ = 96;
};

}  // namespace cpu::win
