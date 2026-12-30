#include "test_harness.hpp"

#include <exception>
#include <iostream>

int main() {
  int failed = 0;
  for (const auto& t : registry()) {
    try {
      t.fn();
      std::cout << "[PASS] " << t.name << "\n";
    } catch (const std::exception& e) {
      std::cout << "[FAIL] " << t.name << " : " << e.what() << "\n";
      ++failed;
    }
  }
  std::cout << (registry().size() - static_cast<size_t>(failed)) << "/" << registry().size()
            << " passed\n";
  return failed == 0 ? 0 : 1;
}
