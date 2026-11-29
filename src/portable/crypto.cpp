#include "crypto.hpp"

#include <algorithm>
#include <cstring>

namespace cpu {
namespace {

uint8_t xtime(uint8_t x) { return static_cast<uint8_t>((x << 1) ^ ((x & 0x80) ? 0x1b : 0)); }

uint8_t gfMul(uint8_t a, uint8_t b) {
  uint8_t p = 0;
  for (int i = 0; i < 8; ++i) {
    if (b & 1) {
      p ^= a;
    }
    const uint8_t hi = a & 0x80;
    a = static_cast<uint8_t>(a << 1);
    if (hi) {
      a ^= 0x1b;
    }
    b = static_cast<uint8_t>(b >> 1);
  }
  return p;
}

uint8_t gfInv(uint8_t a) {
  if (a == 0) {
    return 0;
  }
  uint8_t result = 1;
  uint8_t base = a;
  int exp = 254;
  while (exp) {
    if (exp & 1) {
      result = gfMul(result, base);
    }
    base = gfMul(base, base);
    exp >>= 1;
  }
  return result;
}

uint8_t rotl8(uint8_t x, int n) {
  return static_cast<uint8_t>((x << n) | (x >> (8 - n)));
}

struct Tables {
  uint8_t sbox[256]{};
  uint8_t invSbox[256]{};
  Tables() {
    for (int i = 0; i < 256; ++i) {
      const uint8_t b = gfInv(static_cast<uint8_t>(i));
      const uint8_t s = static_cast<uint8_t>(b ^ rotl8(b, 1) ^ rotl8(b, 2) ^ rotl8(b, 3) ^
                                             rotl8(b, 4) ^ 0x63);
      sbox[i] = s;
      invSbox[s] = static_cast<uint8_t>(i);
    }
  }
};

const Tables& tables() {
  static const Tables t;
  return t;
}

void addRoundKey(uint8_t s[16], const uint8_t* key) {
  for (int i = 0; i < 16; ++i) {
    s[i] ^= key[i];
  }
}

void subBytes(uint8_t s[16]) {
  const auto& sb = tables().sbox;
  for (int i = 0; i < 16; ++i) {
    s[i] = sb[s[i]];
  }
}

void invSubBytes(uint8_t s[16]) {
  const auto& sb = tables().invSbox;
  for (int i = 0; i < 16; ++i) {
    s[i] = sb[s[i]];
  }
}

void shiftRows(uint8_t s[16]) {
  uint8_t t = s[1];
  s[1] = s[5];
  s[5] = s[9];
  s[9] = s[13];
  s[13] = t;
  t = s[2];
  s[2] = s[10];
  s[10] = t;
  t = s[6];
  s[6] = s[14];
  s[14] = t;
  t = s[15];
  s[15] = s[11];
  s[11] = s[7];
  s[7] = s[3];
  s[3] = t;
}

void invShiftRows(uint8_t s[16]) {
  uint8_t t = s[13];
  s[13] = s[9];
  s[9] = s[5];
  s[5] = s[1];
  s[1] = t;
  t = s[2];
  s[2] = s[10];
  s[10] = t;
  t = s[6];
  s[6] = s[14];
  s[14] = t;
  t = s[3];
  s[3] = s[7];
  s[7] = s[11];
  s[11] = s[15];
  s[15] = t;
}

void mixColumns(uint8_t s[16]) {
  for (int c = 0; c < 4; ++c) {
    uint8_t* col = s + 4 * c;
    const uint8_t a0 = col[0];
    const uint8_t a1 = col[1];
    const uint8_t a2 = col[2];
    const uint8_t a3 = col[3];
    col[0] = static_cast<uint8_t>(xtime(a0) ^ (xtime(a1) ^ a1) ^ a2 ^ a3);
    col[1] = static_cast<uint8_t>(a0 ^ xtime(a1) ^ (xtime(a2) ^ a2) ^ a3);
    col[2] = static_cast<uint8_t>(a0 ^ a1 ^ xtime(a2) ^ (xtime(a3) ^ a3));
    col[3] = static_cast<uint8_t>((xtime(a0) ^ a0) ^ a1 ^ a2 ^ xtime(a3));
  }
}

void invMixColumns(uint8_t s[16]) {
  for (int c = 0; c < 4; ++c) {
    uint8_t* col = s + 4 * c;
    const uint8_t a0 = col[0];
    const uint8_t a1 = col[1];
    const uint8_t a2 = col[2];
    const uint8_t a3 = col[3];
    col[0] = static_cast<uint8_t>(gfMul(a0, 14) ^ gfMul(a1, 11) ^ gfMul(a2, 13) ^ gfMul(a3, 9));
    col[1] = static_cast<uint8_t>(gfMul(a0, 9) ^ gfMul(a1, 14) ^ gfMul(a2, 11) ^ gfMul(a3, 13));
    col[2] = static_cast<uint8_t>(gfMul(a0, 13) ^ gfMul(a1, 9) ^ gfMul(a2, 14) ^ gfMul(a3, 11));
    col[3] = static_cast<uint8_t>(gfMul(a0, 11) ^ gfMul(a1, 13) ^ gfMul(a2, 9) ^ gfMul(a3, 14));
  }
}

int roundsFor(int keyBits) { return keyBits == 256 ? 14 : 10; }

void expandKey(const uint8_t* key, int keyBits, uint8_t* roundKeys) {
  const int nk = keyBits / 32;
  const int nr = roundsFor(keyBits);
  const int totalWords = 4 * (nr + 1);
  std::memcpy(roundKeys, key, static_cast<size_t>(nk * 4));
  int rcon = 1;
  uint8_t temp[4];
  for (int generated = nk; generated < totalWords; ++generated) {
    std::memcpy(temp, roundKeys + (generated - 1) * 4, 4);
    if (generated % nk == 0) {
      const uint8_t t = temp[0];
      temp[0] = static_cast<uint8_t>(tables().sbox[temp[1]] ^ rcon);
      temp[1] = tables().sbox[temp[2]];
      temp[2] = tables().sbox[temp[3]];
      temp[3] = tables().sbox[t];
      rcon = xtime(static_cast<uint8_t>(rcon));
    } else if (nk > 6 && generated % nk == 4) {
      for (int i = 0; i < 4; ++i) {
        temp[i] = tables().sbox[temp[i]];
      }
    }
    for (int i = 0; i < 4; ++i) {
      temp[i] ^= roundKeys[(generated - nk) * 4 + i];
    }
    std::memcpy(roundKeys + generated * 4, temp, 4);
  }
}

void encrypt(const uint8_t* roundKeys, int nr, const uint8_t in[16], uint8_t out[16]) {
  uint8_t s[16];
  std::memcpy(s, in, 16);
  addRoundKey(s, roundKeys);
  for (int round = 1; round < nr; ++round) {
    subBytes(s);
    shiftRows(s);
    mixColumns(s);
    addRoundKey(s, roundKeys + round * 16);
  }
  subBytes(s);
  shiftRows(s);
  addRoundKey(s, roundKeys + nr * 16);
  std::memcpy(out, s, 16);
}

void decrypt(const uint8_t* roundKeys, int nr, const uint8_t in[16], uint8_t out[16]) {
  uint8_t s[16];
  std::memcpy(s, in, 16);
  addRoundKey(s, roundKeys + nr * 16);
  for (int round = nr - 1; round >= 1; --round) {
    invShiftRows(s);
    invSubBytes(s);
    addRoundKey(s, roundKeys + round * 16);
    invMixColumns(s);
  }
  invShiftRows(s);
  invSubBytes(s);
  addRoundKey(s, roundKeys);
  std::memcpy(out, s, 16);
}

void xorBlock(uint8_t* a, const uint8_t* b) {
  for (int i = 0; i < 16; ++i) {
    a[i] ^= b[i];
  }
}

// GHASH multiplication in GF(2^128), R = 0xe1 || 0^120.
void ghashMul(uint8_t y[16], const uint8_t h[16]) {
  uint8_t z[16] = {};
  uint8_t v[16];
  std::memcpy(v, h, 16);
  for (int i = 0; i < 128; ++i) {
    if ((y[i / 8] >> (7 - (i % 8))) & 1) {
      xorBlock(z, v);
    }
    const int lsb = v[15] & 1;
    for (int j = 15; j > 0; --j) {
      v[j] = static_cast<uint8_t>((v[j] >> 1) | (v[j - 1] << 7));
    }
    v[0] = static_cast<uint8_t>(v[0] >> 1);
    if (lsb) {
      v[0] ^= 0xe1;
    }
  }
  std::memcpy(y, z, 16);
}

void ghashFeed(uint8_t y[16], const uint8_t h[16], const uint8_t* data, size_t len) {
  size_t i = 0;
  for (; i + 16 <= len; i += 16) {
    xorBlock(y, data + i);
    ghashMul(y, h);
  }
  if (i < len) {
    uint8_t block[16] = {};
    std::memcpy(block, data + i, len - i);
    xorBlock(y, block);
    ghashMul(y, h);
  }
}

void inc32(uint8_t counter[16]) {
  for (int i = 15; i >= 12; --i) {
    if (++counter[i] != 0) {
      break;
    }
  }
}

bool tagsEqual(const uint8_t* a, const uint8_t* b) {
  uint8_t diff = 0;
  for (int i = 0; i < 16; ++i) {
    diff |= static_cast<uint8_t>(a[i] ^ b[i]);
  }
  return diff == 0;
}

uint32_t rotl(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }

void sha1Block(uint32_t h[5], const uint8_t block[64]) {
  uint32_t w[80];
  for (int i = 0; i < 16; ++i) {
    w[i] = (static_cast<uint32_t>(block[i * 4]) << 24) |
           (static_cast<uint32_t>(block[i * 4 + 1]) << 16) |
           (static_cast<uint32_t>(block[i * 4 + 2]) << 8) |
           static_cast<uint32_t>(block[i * 4 + 3]);
  }
  for (int i = 16; i < 80; ++i) {
    w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
  }
  uint32_t a = h[0];
  uint32_t b = h[1];
  uint32_t c = h[2];
  uint32_t d = h[3];
  uint32_t e = h[4];
  for (int i = 0; i < 80; ++i) {
    uint32_t f;
    uint32_t k;
    if (i < 20) {
      f = (b & c) | ((~b) & d);
      k = 0x5A827999;
    } else if (i < 40) {
      f = b ^ c ^ d;
      k = 0x6ED9EBA1;
    } else if (i < 60) {
      f = (b & c) | (b & d) | (c & d);
      k = 0x8F1BBCDC;
    } else {
      f = b ^ c ^ d;
      k = 0xCA62C1D6;
    }
    const uint32_t temp = rotl(a, 5) + f + e + k + w[i];
    e = d;
    d = c;
    c = rotl(b, 30);
    b = a;
    a = temp;
  }
  h[0] += a;
  h[1] += b;
  h[2] += c;
  h[3] += d;
  h[4] += e;
}

void hmacSha1(const uint8_t* key, size_t keyLen, const uint8_t* msg, size_t msgLen, uint8_t out[20]) {
  uint8_t k[64] = {};
  if (keyLen > 64) {
    sha1(key, keyLen, k);
  } else {
    std::memcpy(k, key, keyLen);
  }
  uint8_t ipad[64];
  uint8_t opad[64];
  for (int i = 0; i < 64; ++i) {
    ipad[i] = static_cast<uint8_t>(k[i] ^ 0x36);
    opad[i] = static_cast<uint8_t>(k[i] ^ 0x5c);
  }
  std::vector<uint8_t> inner(64 + msgLen);
  std::memcpy(inner.data(), ipad, 64);
  if (msgLen) {
    std::memcpy(inner.data() + 64, msg, msgLen);
  }
  uint8_t innerHash[20];
  sha1(inner.data(), inner.size(), innerHash);
  uint8_t outer[84];
  std::memcpy(outer, opad, 64);
  std::memcpy(outer + 64, innerHash, 20);
  sha1(outer, 84, out);
  std::memset(k, 0, sizeof(k));
  std::memset(innerHash, 0, sizeof(innerHash));
}

}  // namespace

void sha1(const uint8_t* data, size_t len, uint8_t out[20]) {
  uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
  uint8_t block[64];
  size_t offset = 0;
  while (offset + 64 <= len) {
    sha1Block(h, data + offset);
    offset += 64;
  }
  const size_t rem = len - offset;
  std::memset(block, 0, 64);
  if (rem) {
    std::memcpy(block, data + offset, rem);
  }
  block[rem] = 0x80;
  if (rem >= 56) {
    sha1Block(h, block);
    std::memset(block, 0, 64);
  }
  const uint64_t bits = static_cast<uint64_t>(len) * 8;
  for (int i = 0; i < 8; ++i) {
    block[63 - i] = static_cast<uint8_t>(bits >> (8 * i));
  }
  sha1Block(h, block);
  for (int i = 0; i < 5; ++i) {
    out[i * 4] = static_cast<uint8_t>(h[i] >> 24);
    out[i * 4 + 1] = static_cast<uint8_t>(h[i] >> 16);
    out[i * 4 + 2] = static_cast<uint8_t>(h[i] >> 8);
    out[i * 4 + 3] = static_cast<uint8_t>(h[i]);
  }
}

void aesEncryptBlock(const uint8_t* key, int keyBits, const uint8_t in[16], uint8_t out[16]) {
  uint8_t roundKeys[15 * 16];
  const int nr = roundsFor(keyBits);
  expandKey(key, keyBits, roundKeys);
  encrypt(roundKeys, nr, in, out);
  std::memset(roundKeys, 0, sizeof(roundKeys));
}

bool aesDecryptBlock(const uint8_t* key, int keyBits, const uint8_t in[16], uint8_t out[16]) {
  if (keyBits != 128 && keyBits != 256) {
    return false;
  }
  uint8_t roundKeys[15 * 16];
  const int nr = roundsFor(keyBits);
  expandKey(key, keyBits, roundKeys);
  decrypt(roundKeys, nr, in, out);
  std::memset(roundKeys, 0, sizeof(roundKeys));
  return true;
}

bool aes256GcmDecrypt(const uint8_t key[32], const uint8_t nonce[12], const uint8_t* ciphertext,
                      size_t ciphertextLen, const uint8_t tag[16], std::vector<uint8_t>& plain) {
  uint8_t roundKeys[15 * 16];
  expandKey(key, 256, roundKeys);
  uint8_t h[16] = {};
  uint8_t hOut[16];
  encrypt(roundKeys, 14, h, hOut);

  uint8_t j0[16] = {};
  std::memcpy(j0, nonce, 12);
  j0[15] = 1;
  uint8_t j0Enc[16];
  encrypt(roundKeys, 14, j0, j0Enc);

  plain.assign(ciphertextLen, 0);
  uint8_t counter[16];
  std::memcpy(counter, j0, 16);
  inc32(counter);
  size_t offset = 0;
  while (offset < ciphertextLen) {
    uint8_t stream[16];
    encrypt(roundKeys, 14, counter, stream);
    inc32(counter);
    const size_t n = std::min<size_t>(16, ciphertextLen - offset);
    for (size_t i = 0; i < n; ++i) {
      plain[offset + i] = static_cast<uint8_t>(ciphertext[offset + i] ^ stream[i]);
    }
    offset += n;
  }

  uint8_t y[16] = {};
  ghashFeed(y, hOut, ciphertext, ciphertextLen);
  uint8_t lenBlock[16] = {};
  const uint64_t cbits = static_cast<uint64_t>(ciphertextLen) * 8;
  for (int i = 0; i < 8; ++i) {
    lenBlock[15 - i] = static_cast<uint8_t>(cbits >> (8 * i));
  }
  xorBlock(y, lenBlock);
  ghashMul(y, hOut);
  xorBlock(y, j0Enc);

  std::memset(roundKeys, 0, sizeof(roundKeys));
  std::memset(hOut, 0, sizeof(hOut));
  std::memset(j0Enc, 0, sizeof(j0Enc));
  if (!tagsEqual(y, tag)) {
    plain.clear();
    plain.shrink_to_fit();
    return false;
  }
  return true;
}

bool aes128CbcDecrypt(const uint8_t key[16], const uint8_t iv[16], const uint8_t* ciphertext,
                      size_t ciphertextLen, std::vector<uint8_t>& plain) {
  if (ciphertextLen == 0 || ciphertextLen % 16 != 0) {
    return false;
  }
  uint8_t roundKeys[11 * 16];
  expandKey(key, 128, roundKeys);
  plain.resize(ciphertextLen);
  uint8_t prev[16];
  std::memcpy(prev, iv, 16);
  for (size_t offset = 0; offset < ciphertextLen; offset += 16) {
    uint8_t dec[16];
    decrypt(roundKeys, 10, ciphertext + offset, dec);
    for (int i = 0; i < 16; ++i) {
      plain[offset + static_cast<size_t>(i)] = static_cast<uint8_t>(dec[i] ^ prev[i]);
    }
    std::memcpy(prev, ciphertext + offset, 16);
  }
  std::memset(roundKeys, 0, sizeof(roundKeys));
  const uint8_t pad = plain.back();
  if (pad == 0 || pad > 16) {
    plain.clear();
    return false;
  }
  for (size_t i = 0; i < pad; ++i) {
    if (plain[plain.size() - 1 - i] != pad) {
      plain.clear();
      return false;
    }
  }
  plain.resize(plain.size() - pad);
  return true;
}

std::vector<uint8_t> pbkdf2HmacSha1(std::string_view password, std::string_view salt, int rounds,
                                    size_t dkLen) {
  std::vector<uint8_t> out(dkLen);
  if (rounds < 1 || dkLen == 0) {
    return {};
  }
  uint32_t blockIndex = 1;
  size_t offset = 0;
  const auto* pass = reinterpret_cast<const uint8_t*>(password.data());
  const auto* saltBytes = reinterpret_cast<const uint8_t*>(salt.data());
  while (offset < dkLen) {
    std::vector<uint8_t> msg(salt.size() + 4);
    if (!salt.empty()) {
      std::memcpy(msg.data(), saltBytes, salt.size());
    }
    msg[salt.size()] = static_cast<uint8_t>(blockIndex >> 24);
    msg[salt.size() + 1] = static_cast<uint8_t>(blockIndex >> 16);
    msg[salt.size() + 2] = static_cast<uint8_t>(blockIndex >> 8);
    msg[salt.size() + 3] = static_cast<uint8_t>(blockIndex);
    uint8_t u[20];
    uint8_t t[20];
    hmacSha1(pass, password.size(), msg.data(), msg.size(), u);
    std::memcpy(t, u, 20);
    for (int i = 1; i < rounds; ++i) {
      hmacSha1(pass, password.size(), u, 20, u);
      for (int j = 0; j < 20; ++j) {
        t[j] ^= u[j];
      }
    }
    const size_t take = std::min(static_cast<size_t>(20), dkLen - offset);
    std::memcpy(out.data() + offset, t, take);
    offset += take;
    ++blockIndex;
    std::memset(u, 0, sizeof(u));
    std::memset(t, 0, sizeof(t));
  }
  return out;
}

}  // namespace cpu
