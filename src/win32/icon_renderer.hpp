#pragma once

#include "win_text.hpp"

namespace cpu::win {

// Draws two lines of status text into a square tray icon. The caller owns the HICON
// and must DestroyIcon it. Returns nullptr on failure.
HICON renderStatusIcon(const std::wstring& line1, const std::wstring& line2, COLORREF color, int sizePx);

void splitStatusText(const std::wstring& text, std::wstring& line1, std::wstring& line2);

}  // namespace cpu::win
