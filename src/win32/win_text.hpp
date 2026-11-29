#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstring>
#include <string>
#include <string_view>

namespace cpu::win {

inline std::wstring widen(std::string_view text) {
  if (text.empty()) {
    return {};
  }
  const int size = static_cast<int>(text.size());
  const int chars = MultiByteToWideChar(CP_UTF8, 0, text.data(), size, nullptr, 0);
  if (chars <= 0) {
    return {};
  }
  std::wstring out(static_cast<size_t>(chars), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), size, out.data(), chars);
  return out;
}

inline std::string narrow(std::wstring_view text) {
  if (text.empty()) {
    return {};
  }
  const int chars = static_cast<int>(text.size());
  const int bytes = WideCharToMultiByte(CP_UTF8, 0, text.data(), chars, nullptr, 0, nullptr, nullptr);
  if (bytes <= 0) {
    return {};
  }
  std::string out(static_cast<size_t>(bytes), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.data(), chars, out.data(), bytes, nullptr, nullptr);
  return out;
}

inline std::wstring trimWide(std::wstring text) {
  while (!text.empty() && iswspace(text.front())) {
    text.erase(text.begin());
  }
  while (!text.empty() && iswspace(text.back())) {
    text.pop_back();
  }
  return text;
}

template <class Fn>
inline Fn loadProc(HMODULE module, const char* name) {
  FARPROC proc = GetProcAddress(module, name);
  static_assert(sizeof(Fn) == sizeof(FARPROC), "function pointer size");
  Fn fn = nullptr;
  std::memcpy(&fn, &proc, sizeof(fn));
  return fn;
}

inline int dpiFor(HWND hwnd) {
  if (HMODULE user = GetModuleHandleW(L"user32.dll")) {
    using Fn = UINT(WINAPI*)(HWND);
    if (auto fn = loadProc<Fn>(user, "GetDpiForWindow")) {
      if (hwnd) {
        const UINT dpi = fn(hwnd);
        if (dpi >= 96) {
          return static_cast<int>(dpi);
        }
      }
    }
  }
  HDC dc = GetDC(hwnd);
  const int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
  if (dc) {
    ReleaseDC(hwnd, dc);
  }
  return dpi > 0 ? dpi : 96;
}

inline int scale(int px, int dpi) { return MulDiv(px, dpi, 96); }

inline std::wstring clipTip(std::wstring tip) {
  if (tip.size() > 127) {
    tip.resize(127);
  }
  return tip;
}

}  // namespace cpu::win
