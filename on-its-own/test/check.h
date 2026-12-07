// check.h
// A deliberately tiny test harness: TEST(name) { CHECK(...); CHECK_EQ(a, b); }
#pragma once

#include <math.h>
#include <stdio.h>

#include <functional>
#include <sstream>
#include <string>
#include <vector>

namespace check {

struct Case {
  const char* name;
  std::function<void()> fn;
};

inline std::vector<Case>& cases() {
  static std::vector<Case> all;
  return all;
}

inline int& failures() {
  static int n = 0;
  return n;
}

struct Register {
  Register(const char* name, std::function<void()> fn) { cases().push_back({name, fn}); }
};

template <typename T>
std::string show(const T& v) {
  std::ostringstream s;
  s << v;
  return s.str();
}

inline void fail(const char* file, int line, const std::string& what) {
  failures()++;
  fprintf(stderr, "  %s:%d: %s\n", file, line, what.c_str());
}

}  // namespace check

#define TEST(name)                                                  \
  static void test_##name();                                        \
  static check::Register register_##name(#name, test_##name);       \
  static void test_##name()

#define CHECK(cond) \
  do {              \
    if (!(cond)) check::fail(__FILE__, __LINE__, "CHECK(" #cond ")"); \
  } while (0)

#define CHECK_EQ(a, b)                                                                                     \
  do {                                                                                                     \
    auto va_ = (a);                                                                                        \
    auto vb_ = (b);                                                                                        \
    if (!(va_ == vb_))                                                                                     \
      check::fail(__FILE__, __LINE__, "CHECK_EQ(" #a ", " #b "): " + check::show(va_) + " vs " + check::show(vb_)); \
  } while (0)

#define CHECK_NEAR(a, b, eps)                                                                                \
  do {                                                                                                       \
    double va_ = (a), vb_ = (b);                                                                             \
    if (fabs(va_ - vb_) > (eps))                                                                             \
      check::fail(__FILE__, __LINE__, "CHECK_NEAR(" #a ", " #b "): " + check::show(va_) + " vs " + check::show(vb_)); \
  } while (0)
