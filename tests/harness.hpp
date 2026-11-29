#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

inline int g_failed = 0;
inline int g_passed = 0;

inline void expectAt(bool cond, const char* expr, const char* file, int line) {
  if (!cond) {
    std::cerr << "FAIL " << file << ":" << line << " " << expr << "\n";
    ++g_failed;
  } else {
    ++g_passed;
  }
}

#define EXPECT(cond) expectAt(static_cast<bool>(cond), #cond, __FILE__, __LINE__)

inline void expectEq(const std::string& got, const std::string& want, const char* file, int line) {
  if (got != want) {
    std::cerr << "FAIL " << file << ":" << line << "\n  got:  [" << got << "]\n  want: [" << want
              << "]\n";
    ++g_failed;
  } else {
    ++g_passed;
  }
}

#define EXPECT_EQ(got, want) expectEq((got), (want), __FILE__, __LINE__)

#define EXPECT_NEAR(got, want, eps) EXPECT(std::fabs(static_cast<double>(got) - static_cast<double>(want)) <= (eps))

inline void expectBytes(const uint8_t* got, const uint8_t* want, size_t n, const char* file, int line) {
  if (std::memcmp(got, want, n) != 0) {
    std::cerr << "FAIL " << file << ":" << line << " bytes\n  got  ";
    for (size_t i = 0; i < n; ++i) {
      std::fprintf(stderr, "%02x", got[i]);
    }
    std::cerr << "\n  want ";
    for (size_t i = 0; i < n; ++i) {
      std::fprintf(stderr, "%02x", want[i]);
    }
    std::cerr << "\n";
    ++g_failed;
  } else {
    ++g_passed;
  }
}

#define EXPECT_BYTES(got, want, n) expectBytes((got), (want), (n), __FILE__, __LINE__)
