#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cpu {

std::optional<std::vector<uint8_t>> base64Decode(std::string_view in);
std::string base64Encode(const uint8_t* data, size_t len);

std::optional<std::vector<uint8_t>> base64UrlDecode(std::string_view in);
std::string base64UrlEncode(const uint8_t* data, size_t len);

}  // namespace cpu
