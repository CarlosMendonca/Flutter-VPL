// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIDEO_PLAYER_LINUX_TEST_HARNESS_H_
#define VIDEO_PLAYER_LINUX_TEST_HARNESS_H_

#if defined(VIDEO_PLAYER_LINUX_USE_GTEST) && VIDEO_PLAYER_LINUX_USE_GTEST
#include <gtest/gtest.h>
#else

#include <cmath>
#include <cstring>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace video_player_linux_test {

struct TestCase {
  std::string suite;
  std::string name;
  std::function<void()> body;
};

inline std::vector<TestCase>& Registry() {
  static std::vector<TestCase> cases;
  return cases;
}

inline int& CurrentTestFailures() {
  static int failures = 0;
  return failures;
}

struct Registrar {
  Registrar(const char* suite, const char* name, std::function<void()> body) {
    Registry().push_back(TestCase{suite, name, std::move(body)});
  }
};

class Test {
 public:
  virtual ~Test() = default;
  virtual void SetUp() {}
  virtual void TearDown() {}
};

template <typename T>
std::string FormatVal(const T& v) {
  std::ostringstream oss;
  oss << v;
  return oss.str();
}

inline std::string FormatVal(std::nullptr_t) { return "nullptr"; }

struct AssertAbort {};

}  // namespace video_player_linux_test

#define TEST(suite, name)                                                     \
  static void VplTest_##suite##_##name();                                     \
  static ::video_player_linux_test::Registrar                                 \
      VplReg_##suite##_##name(#suite, #name, &VplTest_##suite##_##name);      \
  static void VplTest_##suite##_##name()

#define TEST_F(fixture, name)                                                 \
  class VplFixture_##fixture##_##name : public fixture {                      \
   public:                                                                    \
    void TestBody();                                                          \
  };                                                                          \
  static void VplRun_##fixture##_##name() {                                   \
    VplFixture_##fixture##_##name inst;                                       \
    inst.SetUp();                                                             \
    try {                                                                     \
      inst.TestBody();                                                        \
    } catch (const ::video_player_linux_test::AssertAbort&) {                 \
    }                                                                         \
    inst.TearDown();                                                          \
  }                                                                           \
  static ::video_player_linux_test::Registrar                                 \
      VplReg_##fixture##_##name(#fixture, #name, &VplRun_##fixture##_##name); \
  void VplFixture_##fixture##_##name::TestBody()

#define VPL_CHECK_BOOL(expr, expected, fatal)                                 \
  do {                                                                        \
    const bool vpl_val = static_cast<bool>(expr);                             \
    if (vpl_val != (expected)) {                                              \
      ++::video_player_linux_test::CurrentTestFailures();                     \
      std::cerr << __FILE__ << ":" << __LINE__ << ": Failure\n"               \
                << "  Expression: " #expr "\n"                                \
                << "  Expected: " << ((expected) ? "true" : "false") << "\n"  \
                << "  Actual:   " << (vpl_val ? "true" : "false") << "\n";    \
      if (fatal) {                                                            \
        throw ::video_player_linux_test::AssertAbort{};                       \
      }                                                                       \
    }                                                                         \
  } while (0)

#define VPL_CHECK_CMP(lhs, rhs, op, fatal)                                    \
  do {                                                                        \
    const auto& vpl_lhs = (lhs);                                              \
    const auto& vpl_rhs = (rhs);                                              \
    if (!(vpl_lhs op vpl_rhs)) {                                              \
      ++::video_player_linux_test::CurrentTestFailures();                     \
      std::cerr << __FILE__ << ":" << __LINE__ << ": Failure\n"               \
                << "  Expected: (" #lhs ") " #op " (" #rhs ")\n";             \
      if (fatal) {                                                            \
        throw ::video_player_linux_test::AssertAbort{};                       \
      }                                                                       \
    }                                                                         \
  } while (0)

#define EXPECT_TRUE(expr) VPL_CHECK_BOOL((expr), true, false)
#define EXPECT_FALSE(expr) VPL_CHECK_BOOL((expr), false, false)
#define ASSERT_TRUE(expr) VPL_CHECK_BOOL((expr), true, true)
#define ASSERT_FALSE(expr) VPL_CHECK_BOOL((expr), false, true)

#define EXPECT_EQ(lhs, rhs) VPL_CHECK_CMP((lhs), (rhs), ==, false)
#define EXPECT_NE(lhs, rhs) VPL_CHECK_CMP((lhs), (rhs), !=, false)
#define EXPECT_LT(lhs, rhs) VPL_CHECK_CMP((lhs), (rhs), <, false)
#define EXPECT_LE(lhs, rhs) VPL_CHECK_CMP((lhs), (rhs), <=, false)
#define EXPECT_GT(lhs, rhs) VPL_CHECK_CMP((lhs), (rhs), >, false)
#define EXPECT_GE(lhs, rhs) VPL_CHECK_CMP((lhs), (rhs), >=, false)

#define ASSERT_EQ(lhs, rhs) VPL_CHECK_CMP((lhs), (rhs), ==, true)
#define ASSERT_NE(lhs, rhs) VPL_CHECK_CMP((lhs), (rhs), !=, true)
#define ASSERT_LT(lhs, rhs) VPL_CHECK_CMP((lhs), (rhs), <, true)
#define ASSERT_LE(lhs, rhs) VPL_CHECK_CMP((lhs), (rhs), <=, true)
#define ASSERT_GT(lhs, rhs) VPL_CHECK_CMP((lhs), (rhs), >, true)
#define ASSERT_GE(lhs, rhs) VPL_CHECK_CMP((lhs), (rhs), >=, true)

#define EXPECT_STREQ(lhs, rhs)                                                \
  EXPECT_TRUE(std::strcmp((lhs), (rhs)) == 0)

#define EXPECT_DOUBLE_EQ(lhs, rhs)                                            \
  EXPECT_TRUE(std::fabs((lhs) - (rhs)) < 1e-9)

#define VPL_DEFINE_TEST_MAIN()                                                \
  int main() {                                                                \
    int passed = 0;                                                           \
    int failed = 0;                                                           \
    for (const auto& tc : ::video_player_linux_test::Registry()) {            \
      ::video_player_linux_test::CurrentTestFailures() = 0;                   \
      try {                                                                   \
        tc.body();                                                            \
      } catch (const ::video_player_linux_test::AssertAbort&) {               \
      } catch (const std::exception& e) {                                     \
        ++::video_player_linux_test::CurrentTestFailures();                   \
        std::cerr << "[EXCEPTION] " << tc.suite << "." << tc.name << ": "     \
                  << e.what() << "\n";                                        \
      }                                                                       \
      if (::video_player_linux_test::CurrentTestFailures() == 0) {            \
        ++passed;                                                             \
        std::cout << "[       OK ] " << tc.suite << "." << tc.name << "\n";   \
      } else {                                                                \
        ++failed;                                                             \
        std::cerr << "[  FAILED  ] " << tc.suite << "." << tc.name << "\n";   \
      }                                                                       \
    }                                                                         \
    std::cout << "[==========] " << (passed + failed) << " tests ran. "       \
              << passed << " passed, " << failed << " failed.\n";             \
    return failed == 0 ? 0 : 1;                                               \
  }

#endif  // VIDEO_PLAYER_LINUX_USE_GTEST

#endif  // VIDEO_PLAYER_LINUX_TEST_HARNESS_H_
