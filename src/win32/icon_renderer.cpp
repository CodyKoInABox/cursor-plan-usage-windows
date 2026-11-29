#include "icon_renderer.hpp"

#include <algorithm>

namespace cpu::win {

void splitStatusText(const std::wstring& text, std::wstring& line1, std::wstring& line2) {
  const auto dot = text.find(L'\u00B7');
  if (dot == std::wstring::npos) {
    line1 = trimWide(text);
    line2.clear();
    return;
  }
  line1 = trimWide(text.substr(0, dot));
  line2 = trimWide(text.substr(dot + 1));
}

HICON renderStatusIcon(const std::wstring& line1, const std::wstring& line2, COLORREF color, int sizePx) {
  if (sizePx < 16) {
    sizePx = 16;
  }
  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = sizePx;
  info.bmiHeader.biHeight = -sizePx;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;

  HDC screen = GetDC(nullptr);
  HDC mem = CreateCompatibleDC(screen);
  void* bits = nullptr;
  HBITMAP colorBmp = CreateDIBSection(mem, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (!colorBmp || !bits) {
    if (colorBmp) {
      DeleteObject(colorBmp);
    }
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return nullptr;
  }
  HGDIOBJ oldBmp = SelectObject(mem, colorBmp);
  RECT all{0, 0, sizePx, sizePx};
  HBRUSH bg = CreateSolidBrush(RGB(32, 33, 36));
  FillRect(mem, &all, bg);
  DeleteObject(bg);
  SetBkMode(mem, TRANSPARENT);
  SetTextColor(mem, color);
  const int fontPx = std::max(8, sizePx / 4);
  HFONT font = CreateFontW(-fontPx, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
  HGDIOBJ oldFont = SelectObject(mem, font);
  RECT top{0, 0, sizePx, sizePx / 2};
  RECT bottom{0, sizePx / 2, sizePx, sizePx};
  DrawTextW(mem, line1.c_str(), -1, &top, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
  if (!line2.empty()) {
    DrawTextW(mem, line2.c_str(), -1, &bottom,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
  }
  SelectObject(mem, oldFont);
  DeleteObject(font);
  SelectObject(mem, oldBmp);

  HBITMAP mask = CreateBitmap(sizePx, sizePx, 1, 1, nullptr);
  HDC maskDc = CreateCompatibleDC(screen);
  HGDIOBJ oldMask = SelectObject(maskDc, mask);
  RECT maskRect{0, 0, sizePx, sizePx};
  FillRect(maskDc, &maskRect, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
  SelectObject(maskDc, oldMask);
  DeleteDC(maskDc);
  ICONINFO icon{};
  icon.fIcon = TRUE;
  icon.hbmColor = colorBmp;
  icon.hbmMask = mask;
  HICON result = CreateIconIndirect(&icon);
  DeleteObject(colorBmp);
  DeleteObject(mask);
  DeleteDC(mem);
  ReleaseDC(nullptr, screen);
  return result;
}

}  // namespace cpu::win
