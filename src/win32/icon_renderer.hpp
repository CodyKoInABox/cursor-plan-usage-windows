#pragma once

#include "win_text.hpp"

#include <cstdint>
#include <string>

namespace cpu::win {

// Draws one meter into a square 32-bit icon (premultiplied BGRA, top-down).
// `label` is a short tag such as "CM". `number` is the digits ("45", "100") or "--".
// `color` is the alert color for the digits. The caller owns the HICON and must
// DestroyIcon it. Returns nullptr on failure.
//
// The bitmap is a dark rounded tile (or a light tile when `color` is too dark to
// read on black). The tag and the number are a pixel font: GDI Segoe UI cannot
// keep both readable inside a 16 px notification slot. Nearest-neighbor scaling
// keeps the same shapes sharp at 16, 20, 24, and 32 px.
// `glyphBias` is -1, 0, or 1 (small, medium, large). It changes the digit size
// inside the bitmap. The bitmap itself should be the notification slot.
// `tile` is -1 to pick a light or dark tile from the number color, 0 for a dark
// tile, or 1 for a light tile. An explicit tile keeps the number readable on it.
HICON renderMetricIcon(const std::wstring& label, const std::wstring& number, COLORREF color, int sizePx,
                       int glyphBias = 0, int tile = -1);

// Same pixels as renderMetricIcon, written to `pixels` (sizePx * sizePx). Used to
// check the 16/20/24/32 artwork without going through an HICON.
bool renderMetricPixels(const std::wstring& label, const std::wstring& number, COLORREF color, int sizePx,
                        std::uint32_t* pixels, int glyphBias = 0, int tile = -1);

}  // namespace cpu::win
