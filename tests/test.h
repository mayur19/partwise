// Minimal test registry: TEST(name) { CHECK(...); }
#pragma once

#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace pwtest {

struct Case {
  const char* name;
  std::function<void()> fn;
};

inline std::vector<Case>& registry() {
  static std::vector<Case> r;
  return r;
}

inline int& failures() {
  static int n = 0;
  return n;
}

struct Register {
  Register(const char* name, std::function<void()> fn) { registry().push_back({name, std::move(fn)}); }
};

}  // namespace pwtest

#define PW_CAT2(a, b) a##b
#define PW_CAT(a, b) PW_CAT2(a, b)
#define TEST(name)                                                         \
  static void name();                                                      \
  static pwtest::Register PW_CAT(reg_, name)(#name, name);                 \
  static void name()

#define CHECK(cond)                                                                  \
  do {                                                                               \
    if (!(cond)) {                                                                   \
      std::printf("    %s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);        \
      ++pwtest::failures();                                                          \
    }                                                                                \
  } while (0)

#define CHECK_EQ(a, b)                                                               \
  do {                                                                               \
    auto _a = (a);                                                                   \
    auto _b = (b);                                                                   \
    if (!(_a == _b)) {                                                               \
      std::printf("    %s:%d: CHECK_EQ failed: %s vs %s\n", __FILE__, __LINE__, #a, #b); \
      ++pwtest::failures();                                                          \
    }                                                                                \
  } while (0)

#define CHECK_THROWS(expr, want)                                                     \
  do {                                                                               \
    bool _thrown = false;                                                            \
    try {                                                                            \
      expr;                                                                          \
    } catch (const pw::Error& _e) {                                                  \
      _thrown = _e.code() == (want);                                                 \
    }                                                                                \
    if (!_thrown) {                                                                  \
      std::printf("    %s:%d: expected %s from %s\n", __FILE__, __LINE__, want, #expr); \
      ++pwtest::failures();                                                          \
    }                                                                                \
  } while (0)
