#pragma once

#include "theme.hpp"
#include "types.hpp"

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
  struct Layout {
    int width = 0;
    int height = 0;
    RECT interval{};
    RECT warn{};
    RECT critical{};
    RECT autostart{};
    RECT themeSystem{};
    RECT themeLight{};
    RECT themeDark{};
    RECT small{};
    RECT medium{};
    RECT large{};
    RECT advanced{};
    RECT colorNormal{};
    RECT colorWarn{};
    RECT colorCritical{};
    RECT save{};
    RECT cancel{};
  };

  static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  static LRESULT CALLBACK editProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR ref);
  LRESULT handle(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  void relayout(bool keepOrigin);
  Layout place();
  void ensureEdits();
  void moveEdits();
  void populate();
  void onSave();
  void ensureBuffer(int width, int height);
  int hit(POINT pt) const;
  void paint(HDC dc);

  HINSTANCE instance_ = nullptr;
  HWND hwnd_ = nullptr;
  HWND interval_ = nullptr;
  HWND warn_ = nullptr;
  HWND critical_ = nullptr;
  HWND colorNormal_ = nullptr;
  HWND colorWarn_ = nullptr;
  HWND colorCritical_ = nullptr;
  Theme theme_;
  Layout layout_{};
  cpu::Settings settings_;
  Saved saved_;
  bool autostart_ = false;
  int themeIndex_ = 0;
  bool advanced_ = false;
  int sizeIndex_ = 1;
  int hot_ = 0;
  bool tracking_ = false;
  HDC bufferDc_ = nullptr;
  HBITMAP buffer_ = nullptr;
  HGDIOBJ bufferStock_ = nullptr;
  int bufferW_ = 0;
  int bufferH_ = 0;
};

}  // namespace cpu::win
