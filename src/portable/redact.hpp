#pragma once

#include <string>
#include <string_view>

namespace cpu {

// Last line of defence for logs and error text. Replaces JWTs, user_…:: prefixes,
// email addresses, and cursor-safe-storage ciphertext.
std::string redactSecrets(std::string_view text);

}  // namespace cpu
