#pragma once

#include "safe_storage.hpp"
#include "types.hpp"

#include <optional>
#include <string>

namespace cpu {

struct StateDbRead {
  UnsealOptions unseal;
  // Copy the database (and WAL sidecars) before opening. Tests use this to
  // prove the fallback never writes the source file. The app uses it only when
  // an in-place read-only open fails.
  bool forceCopy = false;
};

// Reads cursorAuth/accessToken and cursorAuth/stripeMembershipType.
// The email column is intentionally not selected.
// Returns nullopt when the access-token row is missing.
// Throws AppError("token-read") or AppError("safe-storage").
// Never writes the source database. SQLite mmap is disabled.
std::optional<AuthMaterial> readAuthFromStateDb(const std::string& dbPath, const StateDbRead& read);

}  // namespace cpu
