#include "state_db.hpp"

#include "error.hpp"
#include "jwt.hpp"
#include "redact.hpp"
#include "strings.hpp"

#include <sqlite3.h>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <random>
#include <system_error>
#include <vector>

#if !defined(_WIN32)
#include <unistd.h>
#endif

namespace cpu {
namespace {

namespace fs = std::filesystem;

struct SqliteDb {
  sqlite3* db = nullptr;
  ~SqliteDb() {
    if (db) {
      sqlite3_close(db);
    }
  }
  SqliteDb() = default;
  SqliteDb(const SqliteDb&) = delete;
  SqliteDb& operator=(const SqliteDb&) = delete;
};

struct TempDir {
  fs::path path;
  ~TempDir() {
    std::error_code ec;
    if (!path.empty()) {
      fs::remove_all(path, ec);
    }
  }
};

fs::path makeTempDir() {
#if defined(_WIN32)
  const auto base = fs::temp_directory_path();
  std::mt19937 rng{std::random_device{}()};
  for (int i = 0; i < 20; ++i) {
    const auto dir = base / ("cpu-" + std::to_string(rng()));
    if (fs::create_directory(dir)) {
      return dir;
    }
  }
  throw AppError("token-read", "Could not read Cursor session from local DB: temp directory failed");
#else
  auto tmpl = (fs::temp_directory_path() / "cpu-XXXXXX").string();
  std::vector<char> buf(tmpl.begin(), tmpl.end());
  buf.push_back('\0');
  if (!mkdtemp(buf.data())) {
    throw AppError("token-read", "Could not read Cursor session from local DB: temp directory failed");
  }
  return fs::path(buf.data());
#endif
}

void applyReadPragmas(sqlite3* db) {
  sqlite3_exec(db, "PRAGMA query_only=ON;", nullptr, nullptr, nullptr);
  sqlite3_exec(db, "PRAGMA mmap_size=0;", nullptr, nullptr, nullptr);
  sqlite3_exec(db, "PRAGMA cache_size=-256;", nullptr, nullptr, nullptr);
  sqlite3_exec(db, "PRAGMA temp_store=MEMORY;", nullptr, nullptr, nullptr);
  sqlite3_busy_timeout(db, 200);
}

bool openReadOnly(const fs::path& path, SqliteDb& out, std::string& error) {
  const int flags = SQLITE_OPEN_READONLY;
  const int rc = sqlite3_open_v2(path.string().c_str(), &out.db, flags, nullptr);
  if (rc != SQLITE_OK) {
    error = out.db ? sqlite3_errmsg(out.db) : "unable to open database file";
    if (out.db) {
      sqlite3_close(out.db);
      out.db = nullptr;
    }
    return false;
  }
  applyReadPragmas(out.db);
  return true;
}

bool shouldCopy(int /*unused*/, const std::string& error) {
  return error.find("unable to open") != std::string::npos ||
         error.find("locked") != std::string::npos || error.find("busy") != std::string::npos ||
         error.find("readonly") != std::string::npos;
}

fs::path copyDatabase(const fs::path& source) {
  TempDir dir;
  dir.path = makeTempDir();
  const fs::path dest = dir.path / source.filename();
  fs::copy_file(source, dest, fs::copy_options::overwrite_existing);
  for (const char* ext : {"-wal", "-shm"}) {
    const fs::path side = fs::path(source.string() + ext);
    if (fs::exists(side)) {
      fs::copy_file(side, fs::path(dest.string() + ext), fs::copy_options::overwrite_existing);
    }
  }
  // Hand the directory to the caller by clearing path so the destructor does not delete it.
  fs::path kept = dir.path;
  dir.path.clear();
  return kept;
}

struct AuthFields {
  std::optional<std::string> token;
  std::optional<std::string> membership;
};

// One prepared statement for both keys. The unique index still does the lookup;
// the refresh no longer prepares and steps the same query twice.
AuthFields readAuthFields(sqlite3* db) {
  sqlite3_stmt* stmt = nullptr;
  const char* sql = "SELECT key, value FROM ItemTable WHERE key = ?1 OR key = ?2";
  if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
    throw AppError("token-read", std::string("Could not read Cursor session from local DB: ") +
                                     sqlite3_errmsg(db));
  }
  struct Stmt {
    sqlite3_stmt* s;
    ~Stmt() {
      if (s) {
        sqlite3_finalize(s);
      }
    }
  } guard{stmt};
  const char* tokenKey = "cursorAuth/accessToken";
  const char* memberKey = "cursorAuth/stripeMembershipType";
  sqlite3_bind_text(stmt, 1, tokenKey, -1, SQLITE_STATIC);
  sqlite3_bind_text(stmt, 2, memberKey, -1, SQLITE_STATIC);
  AuthFields fields;
  for (;;) {
    const int rc = sqlite3_step(stmt);
    if (rc == SQLITE_DONE) {
      return fields;
    }
    if (rc != SQLITE_ROW) {
      throw AppError("token-read", std::string("Could not read Cursor session from local DB: ") +
                                       sqlite3_errmsg(db));
    }
    const auto* key = sqlite3_column_text(stmt, 0);
    const auto* text = sqlite3_column_text(stmt, 1);
    if (!key || !text) {
      continue;
    }
    const int n = sqlite3_column_bytes(stmt, 1);
    if (n < 0) {
      continue;
    }
    std::string value(reinterpret_cast<const char*>(text), static_cast<size_t>(n));
    if (std::strcmp(reinterpret_cast<const char*>(key), tokenKey) == 0) {
      fields.token = std::move(value);
    } else if (std::strcmp(reinterpret_cast<const char*>(key), memberKey) == 0) {
      fields.membership = std::move(value);
    }
  }
}

}  // namespace

std::optional<AuthMaterial> readAuthFromStateDb(const std::string& dbPath, const StateDbRead& read) {
  const fs::path source(dbPath);
  std::error_code ec;
  if (!fs::is_regular_file(source, ec)) {
    throw AppError("token-missing",
                   "No Cursor state database was found. Sign in to Cursor (Grok Build) on this account.");
  }

  TempDir cleanup;
  fs::path openPath = source;
  auto copyOrThrow = [&]() {
    try {
      cleanup.path = copyDatabase(source);
    } catch (const fs::filesystem_error& ex) {
      throw AppError("token-read", "Could not read Cursor session from local DB: " +
                                       redactSecrets(ex.what()));
    }
    openPath = cleanup.path / source.filename();
  };
  if (read.forceCopy) {
    copyOrThrow();
  }

  SqliteDb db;
  std::string error;
  if (!openReadOnly(openPath, db, error)) {
    if (!read.forceCopy && shouldCopy(0, error)) {
      error.clear();
      copyOrThrow();
      if (!openReadOnly(openPath, db, error)) {
        throw AppError("token-read", "Could not read Cursor session from local DB: " +
                                         redactSecrets(error));
      }
    } else {
      throw AppError("token-read",
                     "Could not read Cursor session from local DB: " + redactSecrets(error));
    }
  }

  auto fields = readAuthFields(db.db);
  if (!fields.token || fields.token->empty()) {
    return std::nullopt;
  }
  const bool sealed = isSealed(*fields.token);
  std::string token = unsealToken(*fields.token, read.unseal);
  wipe(*fields.token);
  token = normalizeSessionToken(token);
  if (token.empty()) {
    return std::nullopt;
  }
  AuthMaterial auth;
  auth.accessToken = std::move(token);
  auth.sealed = sealed;
  auth.expiresAtMs = jwtExpiresAtMs(auth.accessToken);
  if (fields.membership && !fields.membership->empty()) {
    auth.membershipType = std::move(*fields.membership);
  }
  return auth;
}

}  // namespace cpu
