#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cpu {

void aesEncryptBlock(const uint8_t* key, int keyBits, const uint8_t in[16], uint8_t out[16]);
bool aesDecryptBlock(const uint8_t* key, int keyBits, const uint8_t in[16], uint8_t out[16]);

// AES-256-GCM, 12-byte nonce, 16-byte tag. Empty AAD. Returns false on tag mismatch.
bool aes256GcmDecrypt(const uint8_t key[32], const uint8_t nonce[12], const uint8_t* ciphertext,
                      size_t ciphertextLen, const uint8_t tag[16], std::vector<uint8_t>& plain);

// AES-128-CBC with PKCS#7 padding. Returns false on bad padding or length.
bool aes128CbcDecrypt(const uint8_t key[16], const uint8_t iv[16], const uint8_t* ciphertext,
                      size_t ciphertextLen, std::vector<uint8_t>& plain);

void sha1(const uint8_t* data, size_t len, uint8_t out[20]);

std::vector<uint8_t> pbkdf2HmacSha1(std::string_view password, std::string_view salt, int rounds,
                                    size_t dkLen);

}  // namespace cpu
