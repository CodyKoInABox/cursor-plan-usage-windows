#include "safe_storage.hpp"

#include "base64.hpp"
#include "crypto.hpp"
#include "error.hpp"
#include "paths.hpp"
#include "strings.hpp"

#include <cstring>
#include <fstream>
#include <mutex>
#include <sstream>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#endif
#include <nlohmann/json.hpp>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace cpu {
namespace {

struct KeyCache {
  std::optional<std::vector<uint8_t>> dpapiKey;
  std::optional<std::string> keychainPassword;
  std::optional<std::string> secretServicePassword;
};

KeyCache& cache() {
  static KeyCache c;
  return c;
}

std::mutex& cacheMu() {
  static std::mutex mu;
  return mu;
}

DpapiHook& hook() {
  static DpapiHook fn = nullptr;
  return fn;
}

bool hasVersionPrefix(const std::vector<uint8_t>& blob) {
  if (blob.size() < 3) {
    return false;
  }
  const std::string tag(reinterpret_cast<const char*>(blob.data()), 3);
  return tag == "v10" || tag == "v11" || tag == "v20";
}

std::vector<uint8_t> decodeSealedPayload(std::string_view payload) {
  auto once = base64Decode(payload);
  if (!once) {
    throw AppError("safe-storage", "decrypt failed: sealed payload is not base64");
  }
  if (hasVersionPrefix(*once)) {
    return *once;
  }
  const std::string inner(reinterpret_cast<const char*>(once->data()), once->size());
  auto twice = base64Decode(inner);
  if (twice && hasVersionPrefix(*twice)) {
    return *twice;
  }
  return *once;
}

void expectVersion(const std::string& version, const char* expected, const std::string& platform) {
  if (version != expected) {
    throw AppError("safe-storage", "Unsupported safeStorage blob version \"" + version + "\" on " +
                                       platform);
  }
}

std::string toToken(const std::vector<uint8_t>& plain) {
  std::string text(reinterpret_cast<const char*>(plain.data()), plain.size());
  for (unsigned char c : text) {
    if (c < 0x21 || c > 0x7e) {
      wipe(text);
      throw AppError("safe-storage", "decrypt failed: result is not a token (wrong key?)");
    }
  }
  return text;
}

std::vector<uint8_t> decryptGcm(const std::vector<uint8_t>& blob, const std::vector<uint8_t>& key) {
  if (blob.size() < 3 + 12 + 16) {
    throw AppError("safe-storage", "decrypt failed: ciphertext too short");
  }
  const uint8_t* nonce = blob.data() + 3;
  const size_t bodyLen = blob.size() - 3 - 12 - 16;
  const uint8_t* body = blob.data() + 15;
  const uint8_t* tag = blob.data() + blob.size() - 16;
  std::vector<uint8_t> plain;
  if (key.size() != 32 ||
      !aes256GcmDecrypt(key.data(), nonce, body, bodyLen, tag, plain)) {
    throw AppError("safe-storage",
                   "decrypt failed: GCM auth tag mismatch (wrong key or corrupted token)");
  }
  return plain;
}

std::vector<uint8_t> decryptCbc(const std::vector<uint8_t>& blob, const std::vector<uint8_t>& key) {
  if (key.size() != 16 || blob.size() < 3) {
    throw AppError("safe-storage", "decrypt failed: bad key or padding");
  }
  uint8_t iv[16];
  std::memset(iv, 0x20, sizeof(iv));
  std::vector<uint8_t> plain;
  if (!aes128CbcDecrypt(key.data(), iv, blob.data() + 3, blob.size() - 3, plain)) {
    throw AppError("safe-storage", "decrypt failed: bad key or padding");
  }
  return plain;
}

std::vector<uint8_t> deriveKey(std::string_view password, int rounds) {
  return pbkdf2HmacSha1(password, "saltysalt", rounds, 16);
}

std::string readFile(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    throw AppError("safe-storage", "Could not read Cursor Local State at " + path);
  }
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

std::vector<uint8_t> windowsKey(const UnsealOptions& options) {
  {
    std::lock_guard<std::mutex> lock(cacheMu());
    if (cache().dpapiKey) {
      return *cache().dpapiKey;
    }
  }
  const std::string text = readFile(options.localStatePath);
  const auto parsed = nlohmann::json::parse(text, nullptr, false);
  if (!parsed.is_object() || !parsed.contains("os_crypt") || !parsed["os_crypt"].is_object() ||
      !parsed["os_crypt"].contains("encrypted_key") ||
      !parsed["os_crypt"]["encrypted_key"].is_string()) {
    throw AppError("safe-storage", "Cursor Local State has no os_crypt.encrypted_key");
  }
  const auto wrapped = base64Decode(parsed["os_crypt"]["encrypted_key"].get<std::string>());
  if (!wrapped || wrapped->size() < 5 ||
      std::string(reinterpret_cast<const char*>(wrapped->data()), 5) != "DPAPI") {
    throw AppError("safe-storage", "os_crypt.encrypted_key is missing the DPAPI prefix");
  }
  std::vector<uint8_t> key;
  if (options.dpapiUnprotect) {
    key = options.dpapiUnprotect(wrapped->data() + 5, wrapped->size() - 5);
  } else if (hook()) {
    key = hook()(wrapped->data() + 5, wrapped->size() - 5);
  } else {
    throw AppError("safe-storage", "DPAPI unprotect is not available in this build");
  }
  if (key.size() != 32) {
    throw AppError("safe-storage", "DPAPI returned a key that is not 32 bytes");
  }
  std::lock_guard<std::mutex> lock(cacheMu());
  if (!cache().dpapiKey) {
    cache().dpapiKey = key;
  }
  return *cache().dpapiKey;
}

std::string macPassword(const UnsealOptions& options) {
  std::lock_guard<std::mutex> lock(cacheMu());
  if (cache().keychainPassword) {
    return *cache().keychainPassword;
  }
  std::optional<std::string> password;
  if (options.keychainPassword) {
    password = options.keychainPassword();
  }
  if (!password || password->empty()) {
    throw AppError("safe-storage", "Could not read \"Cursor Safe Storage\" from the macOS keychain");
  }
  cache().keychainPassword = *password;
  return *password;
}

std::string linuxPassword(const UnsealOptions& options) {
  std::lock_guard<std::mutex> lock(cacheMu());
  if (cache().secretServicePassword) {
    return *cache().secretServicePassword;
  }
  std::optional<std::string> password;
  if (options.secretServicePassword) {
    password = options.secretServicePassword();
  }
  cache().secretServicePassword = password && !password->empty() ? *password : std::string("peanuts");
  return *cache().secretServicePassword;
}

std::vector<uint8_t> decryptBlob(const std::vector<uint8_t>& blob, const std::string& version,
                                 const UnsealOptions& options) {
  if (options.platform == "win32") {
    expectVersion(version, "v10", options.platform);
    return decryptGcm(blob, windowsKey(options));
  }
  if (options.platform == "darwin") {
    expectVersion(version, "v10", options.platform);
    return decryptCbc(blob, deriveKey(macPassword(options), 1003));
  }
  if (options.platform == "linux") {
    if (version == "v10") {
      return decryptCbc(blob, deriveKey("peanuts", 1));
    }
    expectVersion(version, "v11", options.platform);
    return decryptCbc(blob, deriveKey(linuxPassword(options), 1));
  }
  throw AppError("safe-storage", "Cursor token decryption is not supported on " + options.platform);
}

}  // namespace

void setDpapiHook(DpapiHook fn) { hook() = fn; }

UnsealOptions defaultUnsealOptions(const std::string& stateDbPath, std::string platform) {
  if (platform.empty()) {
#if defined(_WIN32)
    platform = "win32";
#elif defined(__APPLE__)
    platform = "darwin";
#else
    platform = "linux";
#endif
  }
  UnsealOptions options;
  options.platform = std::move(platform);
  options.localStatePath = localStatePathFor(stateDbPath);
  return options;
}

bool isSealed(std::string_view value) { return value.rfind(kSealedPrefix, 0) == 0; }

void resetSafeStorageCache() {
  std::lock_guard<std::mutex> lock(cacheMu());
  cache() = {};
}

std::string unsealToken(std::string_view value, const UnsealOptions& options) {
  if (!isSealed(value)) {
    return std::string(value);
  }
  const auto blob = decodeSealedPayload(value.substr(std::char_traits<char>::length(kSealedPrefix)));
  if (blob.size() < 3) {
    throw AppError("safe-storage", "decrypt failed: ciphertext too short");
  }
  const std::string version(reinterpret_cast<const char*>(blob.data()), 3);
  if (version == "v20") {
    throw AppError(
        "safe-storage",
        "Cursor token uses app-bound encryption (v20), which this app cannot decrypt. Re-sign into Cursor (Grok Build).");
  }
  return toToken(decryptBlob(blob, version, options));
}

}  // namespace cpu
