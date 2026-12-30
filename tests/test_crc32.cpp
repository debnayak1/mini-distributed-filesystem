#include "test_harness.hpp"

#include "mdfs/common/crc32.hpp"

#include <string>

TEST(crc32_known_vectors) {
  CHECK_EQ(mdfs::crc32("", 0), 0u);
  std::string s = "123456789";
  CHECK_EQ(mdfs::crc32(s.data(), s.size()), 0xCBF43926u);
}

TEST(crc32_detects_change) {
  std::string a = "hello world";
  std::string b = "hello worle";
  CHECK(mdfs::crc32(a.data(), a.size()) != mdfs::crc32(b.data(), b.size()));
}
