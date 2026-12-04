#pragma once

#include "present.hpp"
#include "theme.hpp"
#include "types.hpp"

#include <functional>

namespace cpu::win {

class PopupWindow {
 public:
  using Action = std::function<void()>;

  void create(HINSTANCE instance, HWND owner);
  void destroy();
  void show(const cpu::PopupModel& model, const cpu::Settings& settings);
  void hide();
  bool visible() const;
  void setActions(Action refresh, Action settings, Action exit);
  // Switches between the full popup and the compact meter view.
  void setLiteToggle(Action toggle);
  // Called with the screen position after the user drops the popup.
  void setMoved(std::function<void(int x, int y)> moved);

 private:
  struct Layout {
    int width = 0;
    int height = 0;
    RECT refresh{};
    RECT settings{};
    RECT exit{};
    RECT lite{};
    RECT drag{};
  };

  static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  LRESULT handle(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  void relayout(bool keepOrigin);
  // width and frameHeight are client pixels. frameHeight 0 measures the content height.
  // A taller frame pins the buttons to the bottom and does not change the content height.
  Layout place(HDC dc, bool draw, int width, int frameHeight);
  Layout placeLite(HDC dc, bool draw, int width, int frameHeight);
  void ensureBuffer(int width, int height);
  int hitButton(POINT pt) const;
  void beginDrag(POINT client);
  void finishDrag();
  COLORREF meterColor(cpu::AlertLevel level) const;

  HINSTANCE instance_ = nullptr;
  HWND hwnd_ = nullptr;
  Theme theme_;
  Layout layout_{};
  cpu::PopupModel model_;
  cpu::Settings settings_;
  Action onRefresh_;
  Action onSettings_;
  Action onExit_;
  Action onLite_;
  std::function<void(int, int)> onMoved_;
  bool dragging_ = false;
  int grabX_ = 0;
  int grabY_ = 0;
  HDC bufferDc_ = nullptr;
  HBITMAP buffer_ = nullptr;
  HGDIOBJ bufferStock_ = nullptr;
  int bufferW_ = 0;
  int bufferH_ = 0;
  int hot_ = 0;
  bool tracking_ = false;
  bool applyingLayout_ = false;
  bool laidOut_ = false;
  bool userSized_ = false;
  int userW_ = 0;
  int userH_ = 0;
};

}  // namespace cpu::win
