#include "base64.hpp"

namespace cpu {
namespace {

int decVal(char c) {
  if (c >= 'A' && c <= 'Z') {
    return c - 'A';
  }
  if (c >= 'a' && c <= 'z') {
    return c - 'a' + 26;
  }
  if (c >= '0' && c <= '9') {
    return c - '0' + 52;
  }
  if (c == '+' || c == '-') {
    return 62;
  }
  if (c == '/' || c == '_') {
    return 63;
  }
  return -1;
}

std::optional<std::vector<uint8_t>> decodeImpl(std::string_view in) {
  std::string filtered;
  filtered.reserve(in.size());
  for (char c : in) {
    if (c == '=' || decVal(c) >= 0) {
      filtered.push_back(c);
    } else if (c == ' ' || c == '\n' || c == '\r' || c == '\t') {
      continue;
    } else {
      return std::nullopt;
    }
  }
  while (filtered.size() % 4 != 0) {
    filtered.push_back('=');
  }
  std::vector<uint8_t> out;
  out.reserve(filtered.size() / 4 * 3);
  for (size_t i = 0; i < filtered.size(); i += 4) {
    const int a = filtered[i] == '=' ? -2 : decVal(filtered[i]);
    const int b = filtered[i + 1] == '=' ? -2 : decVal(filtered[i + 1]);
    const int c = filtered[i + 2] == '=' ? -2 : decVal(filtered[i + 2]);
    const int d = filtered[i + 3] == '=' ? -2 : decVal(filtered[i + 3]);
    if (a < 0 || b < 0) {
      return std::nullopt;
    }
    out.push_back(static_cast<uint8_t>((a << 2) | (b >> 4)));
    if (c == -2) {
      break;
    }
    out.push_back(static_cast<uint8_t>(((b & 0x0f) << 4) | (c >> 2)));
    if (d == -2) {
      break;
    }
    out.push_back(static_cast<uint8_t>(((c & 0x03) << 6) | d));
  }
  return out;
}

std::string encodeImpl(const uint8_t* data, size_t len, const char* alphabet, bool pad) {
  std::string out;
  out.reserve((len + 2) / 3 * 4);
  for (size_t i = 0; i < len; i += 3) {
    const uint32_t n = (static_cast<uint32_t>(data[i]) << 16) |
                       ((i + 1 < len ? data[i + 1] : 0) << 8) |
                       (i + 2 < len ? data[i + 2] : 0);
    out.push_back(alphabet[(n >> 18) & 63]);
    out.push_back(alphabet[(n >> 12) & 63]);
    if (i + 1 < len) {
      out.push_back(alphabet[(n >> 6) & 63]);
    } else if (pad) {
      out.push_back('=');
    }
    if (i + 2 < len) {
      out.push_back(alphabet[n & 63]);
    } else if (pad) {
      out.push_back('=');
    }
  }
  return out;
}

}  // namespace

std::optional<std::vector<uint8_t>> base64Decode(std::string_view in) { return decodeImpl(in); }

std::string base64Encode(const uint8_t* data, size_t len) {
  return encodeImpl(data, len, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/",
                    true);
}

std::optional<std::vector<uint8_t>> base64UrlDecode(std::string_view in) { return decodeImpl(in); }

std::string base64UrlEncode(const uint8_t* data, size_t len) {
  return encodeImpl(data, len, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_",
                    false);
}

}  // namespace cpu
