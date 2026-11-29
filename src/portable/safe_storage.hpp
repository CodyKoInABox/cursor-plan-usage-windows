#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cpu {

inline constexpr const char* kSealedPrefix = "cursor-safe-storage:v1:";

inline constexpr const char* kKeychainLookupArgs[] = {
    "find-generic-password", "-s", "Cursor Safe Storage", "-w",
};

// Electron/Chromium libsecret entries, in lookup order.
inline const std::vector<std::vector<std::string>>& secretToolLookups() {
  static const std::vector<std::vector<std::string>> kLookups = {
      {"xdg:schema", "chrome_libsecret_os_crypt_password_v2", "application", "cursor"},
      {"service", "Cursor Safe Storage", "account", "Cursor"},
      {"service", "Cursor Safe Storage", "account", "cursor"},
  };
  return kLookups;
}

using DpapiFn = std::function<std::vector<uint8_t>(const uint8_t* data, size_t len)>;

struct UnsealOptions {
  std::string platform;
  std::string localStatePath;
  DpapiFn dpapiUnprotect;
  std::function<std::optional<std::string>()> keychainPassword;
  std::function<std::optional<std::string>()> secretServicePassword;
};

// Installed by the Windows build. Tests inject UnsealOptions::dpapiUnprotect instead.
using DpapiHook = std::vector<uint8_t> (*)(const uint8_t* data, size_t len);
void setDpapiHook(DpapiHook hook);

UnsealOptions defaultUnsealOptions(const std::string& stateDbPath, std::string platform = {});

bool isSealed(std::string_view value);
void resetSafeStorageCache();

// Plain values pass through. Throws AppError("safe-storage") on failure.
// The returned token is the only copy the caller should keep.
std::string unsealToken(std::string_view value, const UnsealOptions& options);

}  // namespace cpu
