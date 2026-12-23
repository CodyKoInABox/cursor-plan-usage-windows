#include "dpapi.hpp"

#include "error.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wincrypt.h>

namespace cpu::win {

std::vector<uint8_t> dpapiUnprotect(const uint8_t* data, size_t len) {
  DATA_BLOB in{};
  in.pbData = const_cast<BYTE*>(data);
  in.cbData = static_cast<DWORD>(len);
  DATA_BLOB out{};
  if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, 0, &out) || !out.pbData) {
    throw cpu::AppError(
        "safe-storage",
        "DPAPI unprotect failed (CryptUnprotectData). Sign in to Cursor (Grok Build) again so it refreshes the session token.");
  }
  std::vector<uint8_t> key(out.pbData, out.pbData + out.cbData);
  SecureZeroMemory(out.pbData, out.cbData);
  LocalFree(out.pbData);
  return key;
}

}  // namespace cpu::win
