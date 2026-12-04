#pragma once

#include <algorithm>
#include <cstdlib>

namespace cpu {

struct ScreenRect {
  int left = 0;
  int top = 0;
  int right = 0;
  int bottom = 0;
};

// True when the popup rectangle meets the screen at all. A saved position that
// misses every monitor should be discarded.
inline bool popupIntersects(int x, int y, int width, int height, const ScreenRect& screen) {
  if (width < 1 || height < 1 || screen.right <= screen.left || screen.bottom <= screen.top) {
    return false;
  }
  const int left = std::max(x, screen.left);
  const int top = std::max(y, screen.top);
  const int right = std::min(x + width, screen.right);
  const int bottom = std::min(y + height, screen.bottom);
  return right > left && bottom > top;
}

// Pulls an edge to the screen edge when the popup is dropped within `threshold` pixels.
// A corner snap happens when both axes qualify.
// Keeps a resized popup at least as wide as the layout minimum and at least as
// tall as the content measured at that width, so a shorter window cannot clip a line.
inline void clampPopupSize(int& width, int& height, int minWidth, int contentHeight) {
  if (width < minWidth) {
    width = minWidth;
  }
  if (height < contentHeight) {
    height = contentHeight;
  }
}

inline void snapPopup(int& x, int& y, int width, int height, const ScreenRect& screen, int threshold) {
  if (threshold < 0 || width < 1 || height < 1) {
    return;
  }
  if (std::abs(x - screen.left) <= threshold) {
    x = screen.left;
  } else if (std::abs(x + width - screen.right) <= threshold) {
    x = screen.right - width;
  }
  if (std::abs(y - screen.top) <= threshold) {
    y = screen.top;
  } else if (std::abs(y + height - screen.bottom) <= threshold) {
    y = screen.bottom - height;
  }
}

}  // namespace cpu
