#include "icon_renderer.hpp"

#include "theme.hpp"

#include <algorithm>

namespace cpu::win {
namespace {

// Segoe UI drawn with GDI into a 16 px slot cannot keep both a two-letter tag and a
// two-digit number readable: the tag collapses into a smudge. These glyphs are a
// 5-wide pixel font, scaled with nearest-neighbor so 16, 20, 24, and 32 px stay sharp.

int clampSize(int sizePx) {
  if (sizePx < 16) {
    return 16;
  }
  if (sizePx > 256) {
    return 256;
  }
  return sizePx;
}

int channelLuma(COLORREF color) {
  return (GetRValue(color) * 299 + GetGValue(color) * 587 + GetBValue(color) * 114) / 1000;
}

bool inRoundRect(int x, int y, int size, int radius) {
  if (x < 0 || y < 0 || x >= size || y >= size) {
    return false;
  }
  const int r = radius;
  int dx = 0;
  int dy = 0;
  if (x < r && y < r) {
    dx = r - 1 - x;
    dy = r - 1 - y;
  } else if (x >= size - r && y < r) {
    dx = x - (size - r);
    dy = r - 1 - y;
  } else if (x < r && y >= size - r) {
    dx = r - 1 - x;
    dy = y - (size - r);
  } else if (x >= size - r && y >= size - r) {
    dx = x - (size - r);
    dy = y - (size - r);
  } else {
    return true;
  }
  return dx * dx + dy * dy <= (r - 1) * (r - 1);
}

void plot(std::uint32_t* bits, int size, int radius, int x, int y, COLORREF color) {
  if (!inRoundRect(x, y, size, radius)) {
    return;
  }
  bits[static_cast<size_t>(y) * static_cast<size_t>(size) + static_cast<size_t>(x)] =
      0xFF000000u | (static_cast<std::uint32_t>(GetRValue(color)) << 16) |
      (static_cast<std::uint32_t>(GetGValue(color)) << 8) | GetBValue(color);
}

struct Glyph {
  int w = 0;
  int h = 0;
  const char* const* rows = nullptr;
};

const char* k0[] = {".111.", "1...1", "1..11", "1.1.1", "11..1", "1...1", ".111."};
const char* k1[] = {"..1..", ".11..", "..1..", "..1..", "..1..", "..1..", ".111."};
const char* k2[] = {".111.", "1...1", "....1", "..11.", ".1...", "1....", "11111"};
const char* k3[] = {".111.", "1...1", "....1", "..11.", "....1", "1...1", ".111."};
const char* k4[] = {"...1.", "..11.", ".1.1.", "1..1.", "11111", "...1.", "...1."};
const char* k5[] = {"11111", "1....", "1....", "1111.", "....1", "1...1", ".111."};
const char* k6[] = {".111.", "1....", "1....", "1111.", "1...1", "1...1", ".111."};
const char* k7[] = {"11111", "....1", "...1.", "..1..", ".1...", ".1...", ".1..."};
const char* k8[] = {".111.", "1...1", "1...1", ".111.", "1...1", "1...1", ".111."};
const char* k9[] = {".111.", "1...1", "1...1", ".1111", "....1", "....1", ".111."};
const char* kDash[] = {".....", ".....", ".....", "11111", ".....", ".....", "....."};
const char* kC[] = {".111.", "1....", "1....", "1....", ".111."};
const char* kM[] = {"1...1", "11.11", "1.1.1", "1...1", "1...1"};
const char* kO[] = {".111.", "1...1", "1...1", "1...1", ".111."};

Glyph glyphFor(wchar_t ch) {
  const char* const* rows = nullptr;
  int h = 7;
  switch (ch) {
    case L'0':
      rows = k0;
      break;
    case L'1':
      rows = k1;
      break;
    case L'2':
      rows = k2;
      break;
    case L'3':
      rows = k3;
      break;
    case L'4':
      rows = k4;
      break;
    case L'5':
      rows = k5;
      break;
    case L'6':
      rows = k6;
      break;
    case L'7':
      rows = k7;
      break;
    case L'8':
      rows = k8;
      break;
    case L'9':
      rows = k9;
      break;
    case L'-':
      rows = kDash;
      break;
    case L'C':
    case L'c':
      rows = kC;
      h = 5;
      break;
    case L'M':
    case L'm':
      rows = kM;
      h = 5;
      break;
    case L'O':
    case L'o':
      rows = kO;
      h = 5;
      break;
    default:
      return {};
  }
  return Glyph{5, h, rows};
}

void blitGlyph(std::uint32_t* bits, int size, int radius, int dx, int dy, int cellW, int cellH, Glyph glyph,
               COLORREF color) {
  if (!glyph.rows || cellW < 1 || cellH < 1) {
    return;
  }
  for (int y = 0; y < cellH; ++y) {
    const int sy = y * glyph.h / cellH;
    const char* row = glyph.rows[sy];
    for (int x = 0; x < cellW; ++x) {
      const int sx = x * glyph.w / cellW;
      if (row[sx] == '1') {
        plot(bits, size, radius, dx + x, dy + y, color);
      }
    }
  }
}

void drawRun(std::uint32_t* bits, int size, int radius, const std::wstring& text, int y, int cellH, int gap,
             COLORREF color) {
  Glyph glyphs[4]{};
  int count = 0;
  for (wchar_t ch : text) {
    if (count >= 4) {
      break;
    }
    Glyph glyph = glyphFor(ch);
    if (!glyph.rows) {
      continue;
    }
    glyphs[count++] = glyph;
  }
  if (count == 0 || cellH < 1) {
    return;
  }
  const int inner = size - 2;
  int cellW = std::max(1, cellH * glyphs[0].w / glyphs[0].h);
  while (count * cellW + (count - 1) * gap > inner && cellW > 2) {
    --cellW;
  }
  const int rowW = count * cellW + (count - 1) * gap;
  int x = (size - rowW) / 2;
  for (int i = 0; i < count; ++i) {
    blitGlyph(bits, size, radius, x, y, cellW, cellH, glyphs[i], color);
    x += cellW + gap;
  }
}

void drawUnknown(std::uint32_t* bits, int size, int radius, int y, int bandH, COLORREF color) {
  const int thickness = std::max(1, bandH / 7);
  const int barW = std::max(4, size * 50 / 100);
  const int x0 = (size - barW) / 2;
  const int y0 = y + (bandH - thickness) / 2;
  for (int yy = 0; yy < thickness; ++yy) {
    for (int x = 0; x < barW; ++x) {
      plot(bits, size, radius, x0 + x, y0 + yy, color);
    }
  }
}

void drawMetric(std::uint32_t* bits, int size, const std::wstring& label, const std::wstring& number,
                COLORREF numberColor, int glyphBias, int tile) {
  bool lightTile = channelLuma(numberColor) < 70;
  if (tile == 0 || tile == 1) {
    lightTile = tile == 1;
    const COLORREF tileColor = lightTile ? RGB(244, 246, 248) : RGB(22, 24, 28);
    numberColor = readableOn(numberColor, tileColor);
  }
  const COLORREF background = lightTile ? RGB(244, 246, 248) : RGB(22, 24, 28);
  const COLORREF border = lightTile ? RGB(170, 176, 186) : RGB(68, 74, 84);
  const COLORREF labelColor = lightTile ? RGB(36, 40, 48) : RGB(236, 239, 244);
  const int radius = std::max(2, size / 5);
  const int gap = std::max(1, size / 16);
  if (glyphBias < -1) {
    glyphBias = -1;
  } else if (glyphBias > 1) {
    glyphBias = 1;
  }
  int labelH = size * (5 + glyphBias) / 16;
  int numberH = size * (7 + glyphBias) / 16;
  if (labelH < 4) {
    labelH = 4;
  }
  if (numberH < 6) {
    numberH = 6;
  }
  const int stack = labelH + gap + numberH;
  int top = (size - stack) / 2;
  if (top < 1) {
    top = 1;
  }

  for (int y = 0; y < size; ++y) {
    for (int x = 0; x < size; ++x) {
      std::uint32_t* pixel = bits + static_cast<size_t>(y) * static_cast<size_t>(size) + static_cast<size_t>(x);
      if (!inRoundRect(x, y, size, radius)) {
        *pixel = 0;
        continue;
      }
      const bool edge = !inRoundRect(x - 1, y, size, radius) || !inRoundRect(x + 1, y, size, radius) ||
                        !inRoundRect(x, y - 1, size, radius) || !inRoundRect(x, y + 1, size, radius);
      const COLORREF fill = edge ? border : background;
      *pixel = 0xFF000000u | (static_cast<std::uint32_t>(GetRValue(fill)) << 16) |
               (static_cast<std::uint32_t>(GetGValue(fill)) << 8) | GetBValue(fill);
    }
  }

  const std::wstring& tag = label.empty() ? std::wstring(L"CM") : label;
  drawRun(bits, size, radius, tag, top, labelH, gap, labelColor);
  const std::wstring& digits = number.empty() ? std::wstring(L"--") : number;
  if (digits == L"--") {
    drawUnknown(bits, size, radius, top + labelH + gap, numberH, numberColor);
  } else {
    drawRun(bits, size, radius, digits, top + labelH + gap, numberH, gap, numberColor);
  }
}

HBITMAP makeDib(HDC dc, int size, void** bits) {
  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = size;
  info.bmiHeader.biHeight = -size;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;
  return CreateDIBSection(dc, &info, DIB_RGB_COLORS, bits, nullptr, 0);
}

bool drawInto(int sizePx, const std::wstring& label, const std::wstring& number, COLORREF color, int glyphBias,
              int tile, HDC& screen, HDC& mem, HBITMAP& dib, void*& bits) {
  sizePx = clampSize(sizePx);
  screen = GetDC(nullptr);
  mem = CreateCompatibleDC(screen);
  bits = nullptr;
  dib = makeDib(mem, sizePx, &bits);
  if (!dib || !bits) {
    if (dib) {
      DeleteObject(dib);
      dib = nullptr;
    }
    DeleteDC(mem);
    mem = nullptr;
    ReleaseDC(nullptr, screen);
    screen = nullptr;
    return false;
  }
  drawMetric(static_cast<std::uint32_t*>(bits), sizePx, label, number, color, glyphBias, tile);
  return true;
}

}  // namespace

bool renderMetricPixels(const std::wstring& label, const std::wstring& number, COLORREF color, int sizePx,
                        std::uint32_t* pixels, int glyphBias, int tile) {
  if (!pixels) {
    return false;
  }
  sizePx = clampSize(sizePx);
  HDC screen = nullptr;
  HDC mem = nullptr;
  HBITMAP dib = nullptr;
  void* bits = nullptr;
  if (!drawInto(sizePx, label, number, color, glyphBias, tile, screen, mem, dib, bits)) {
    return false;
  }
  const size_t count = static_cast<size_t>(sizePx) * static_cast<size_t>(sizePx);
  std::copy(static_cast<std::uint32_t*>(bits), static_cast<std::uint32_t*>(bits) + count, pixels);
  DeleteObject(dib);
  DeleteDC(mem);
  ReleaseDC(nullptr, screen);
  return true;
}

HICON renderMetricIcon(const std::wstring& label, const std::wstring& number, COLORREF color, int sizePx,
                       int glyphBias, int tile) {
  sizePx = clampSize(sizePx);
  HDC screen = nullptr;
  HDC mem = nullptr;
  HBITMAP dib = nullptr;
  void* bits = nullptr;
  if (!drawInto(sizePx, label, number, color, glyphBias, tile, screen, mem, dib, bits)) {
    return nullptr;
  }
  HBITMAP mask = CreateBitmap(sizePx, sizePx, 1, 1, nullptr);
  HDC maskDc = CreateCompatibleDC(screen);
  HGDIOBJ oldMask = SelectObject(maskDc, mask);
  RECT maskRect{0, 0, sizePx, sizePx};
  FillRect(maskDc, &maskRect, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
  SelectObject(maskDc, oldMask);
  DeleteDC(maskDc);

  ICONINFO icon{};
  icon.fIcon = TRUE;
  icon.hbmColor = dib;
  icon.hbmMask = mask;
  HICON result = CreateIconIndirect(&icon);
  DeleteObject(dib);
  DeleteObject(mask);
  DeleteDC(mem);
  ReleaseDC(nullptr, screen);
  return result;
}

}  // namespace cpu::win
