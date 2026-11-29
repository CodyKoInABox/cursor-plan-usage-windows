#pragma once

namespace cpu::win {

// HKCU Run key. No administrator rights. The value is the quoted executable path.
bool setStartWithWindows(bool enabled);

}  // namespace cpu::win
