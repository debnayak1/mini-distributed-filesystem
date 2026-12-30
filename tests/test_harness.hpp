#pragma once

#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

struct TestCase {
  std::string name;
  std::function<void()> fn;
};

inline std::vector<TestCase>& registry() {
  static std::vector<TestCase> tests;
  return tests;
}

struct TestRegistrar {
  TestRegistrar(const std::string& name, std::function<void()> fn) {
    registry().push_back({name, std::move(fn)});
  }
};

#define TEST(name)                                 \
  static void test_##name();                       \
  static TestRegistrar reg_##name(#name, test_##name); \
  static void test_##name()

#define CHECK(cond)                                                                 \
  do {                                                                              \
    if (!(cond)) {                                                                  \
      throw std::runtime_error(std::string("CHECK failed: ") + #cond + " at " +       \
                               __FILE__ + ":" + std::to_string(__LINE__));          \
    }                                                                               \
  } while (0)

#define CHECK_EQ(a, b)                                                              \
  do {                                                                              \
    auto _va = (a);                                                                 \
    auto _vb = (b);                                                                 \
    if (!(_va == _vb)) {                                                            \
      throw std::runtime_error(std::string("CHECK_EQ failed: ") + #a + " vs " #b +   \
                               " at " + __FILE__ + ":" + std::to_string(__LINE__)); \
    }                                                                               \
  } while (0)
