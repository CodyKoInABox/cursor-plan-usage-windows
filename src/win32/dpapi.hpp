#pragma once

#include <cstdint>
#include <vector>

namespace cpu::win {

std::vector<uint8_t> dpapiUnprotect(const uint8_t* data, size_t len);

}  // namespace cpu::win
